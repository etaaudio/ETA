/* Design item 40: the sender thread (Technical Plan -> Pacing, Timeline).
 * SPDX-License-Identifier: MIT
 *
 * Each 500 us: read the plug-in's timeline, take the frames due from the shm
 * ring, convert them to the wire format, split them over exactly
 * packets_per_cycle packets and send. No locks, no allocation.
 * Revision 1.9, a group (SPEC 11.4): the same frames go to every member in the
 * stream, each split over its own packets, at its own positions (wire - base). */
#include "etad.h"
#include "eta_timeline.h"
#include "eta_tuning.h"
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

etad_t W;

static mach_timebase_info_data_t tb;
uint64_t etad_ns_to_ticks(uint64_t ns)
{
    if (!tb.denom) mach_timebase_info(&tb);
    return ns * tb.denom / tb.numer;
}
uint64_t etad_now_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }   /* same clock as mach_absolute_time */

void stream_publish(const stream_params *p)
{
    uint32_t s = atomic_load_explicit(&W.sp_seq, memory_order_relaxed);
    atomic_store_explicit(&W.sp_seq, s + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    W.sp = *p;
    atomic_store_explicit(&W.sp_seq, s + 2, memory_order_release);
}

static stream_params stream_read(void)
{
    stream_params p;
    uint32_t s1, s2;
    do {
        s1 = atomic_load_explicit(&W.sp_seq, memory_order_acquire);
        memcpy(&p, &W.sp, sizeof p);   /* ponytail: plain copy under the sequence check; retried if torn */
        atomic_thread_fence(memory_order_acquire);
        s2 = atomic_load_explicit(&W.sp_seq, memory_order_relaxed);
    } while ((s1 & 1) || s1 != s2);
    return p;
}

static struct {
    uint32_t epoch;
    bool started;
    uint64_t read_pos, wire_pos, last_send;
    uint32_t lead;                            /* the part of p.lead already in wire_pos */
    uint32_t cycles;                          /* turns the members' send order (SPEC 11.4) */
    bool in[ETAD_MAX_MEMBERS];                /* revision 1.9: each member's own stream */
    uint16_t gen[ETAD_MAX_MEMBERS];
    uint32_t seq[ETAD_MAX_MEMBERS];
    uint64_t base[ETAD_MAX_MEMBERS];
} st;

/* One cycle at most (255 packets), read and converted once for every member */
static uint8_t phys_buf[255 * ETA_MAX_PACKET * 2], wire_buf[255 * ETA_MAX_PACKET], pkt[ETA_MAX_PACKET];

void fade_frame(uint32_t phys, uint8_t *out, const uint8_t *in, uint32_t num, uint32_t den)
{
    int w = phys == ETA_SHM_PHYS_S16 ? 2 : phys == ETA_SHM_PHYS_S24_3 ? 3 : 4, shift = phys == ETA_SHM_PHYS_S16 ? 16 : phys == ETA_SHM_PHYS_S32 ? 0 : 8;
    for (int i = 0; i < 2; i++, in += w, out += w) {
        uint32_t u = 0;
        memcpy(&u, in, (size_t)w);
        if (phys == ETA_SHM_PHYS_F32) {
            float f;
            memcpy(&f, &u, 4);
            f = f * (float)num / (float)den;
            memcpy(&u, &f, 4);
        } else u = (uint32_t)((int32_t)((int64_t)(int32_t)(u << shift) * num / den) >> shift);
        memcpy(out, &u, (size_t)w);
    }
}

/* DoP: every sample's top byte is 0x05 in one frame, 0xFA in the next. Scaled, it would be noise. */
static bool is_dop(uint32_t phys, const uint8_t *a, const uint8_t *b)
{
    if (phys != ETA_SHM_PHYS_S24_3 && phys != ETA_SHM_PHYS_S24_4 && phys != ETA_SHM_PHYS_S32) return false;
    int w = phys == ETA_SHM_PHYS_S24_3 ? 3 : 4, t = phys == ETA_SHM_PHYS_S32 ? 3 : 2;
    return (a[t] == 0x05 || a[t] == 0xFA) && a[t] == a[t + w] && b[t] == b[t + w] && (a[t] ^ b[t]) == 0xFF;
}

/* IO stopped a moment ago: the frames the app wrote that aren't sent yet, then its last one fading to zero (an app
 * that stops dead leaves a step: a click), then silence. All-zero is silence in every PCM format the plug-in writes. */
static void held_frames(const eta_shm *shm, const stream_params *p, uint32_t rf, uint32_t n)
{
    uint64_t wp = atomic_load_explicit(&shm->write_pos, memory_order_acquire);
    uint32_t bpf = p->bpf_phys, fade = p->rate * FADE_MS / 1000;
    const uint8_t *last = shm->ring + (size_t)((wp - 1) % rf) * bpf, *before = shm->ring + (size_t)((wp - 2) % rf) * bpf;
    if (wp < 2 || p->phys > ETA_SHM_PHYS_F32 || is_dop(p->phys, last, before)) fade = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t pos = st.read_pos + i;
        uint8_t *o = phys_buf + (size_t)i * bpf;
        if (pos < wp) memcpy(o, shm->ring + (size_t)(pos % rf) * bpf, bpf);
        else if (pos - wp < fade) fade_frame(p->phys, o, last, fade - 1 - (uint32_t)(pos - wp), fade);
        else memset(o, 0, bpf);
    }
}

static eta_shape shape;   /* dither and crossfeed */

void sender_cycle(uint64_t now)
{
    eta_shm *shm = W.shm;
    atomic_fetch_add_explicit(&shm->daemon_heartbeat, 1, memory_order_relaxed);
    stream_params p = stream_read();
    if (!p.live) return;
    if (p.epoch != st.epoch) {   /* a new stream: positions start over */
        st.epoch = p.epoch;
        st.started = false;
        shape.begun = false;
        st.wire_pos = 0;
        st.lead = 0;
        for (int i = 0; i < ETAD_MAX_MEMBERS; i++) {
            st.in[i] = false;
            atomic_store_explicit(&W.joined[i], 0, memory_order_relaxed);
        }
    }
    eta_anchor_val a = eta_anchor_read(&shm->anchor);
    if (!a.host) return;   /* no timeline yet (eta play publishes one when the stream starts) */
    int64_t target = eta_target_pos(&a, now, p.rate, &shm->timebase);
    if (target < 0) target = 0;
    if (!st.started) {   /* design: at stream open, read_pos = target_pos, stream_base = read_pos */
        /* ETA Player's timeline starts a moment before this cycle: from its first frame, so nothing is cut off a song. A stream
         * opened anew in the song (a dropout, another buffer) goes on at the timeline: from 0 it would send the start again, in a rush. */
        bool begins = atomic_load_explicit(&shm->source_override, memory_order_relaxed) && !atomic_load_explicit(&shm->read_pos, memory_order_acquire);
        st.read_pos = begins ? 0 : (uint64_t)target;
        atomic_store_explicit(&shm->stream_base, st.read_pos, memory_order_relaxed);
        atomic_store_explicit(&W.sent_wire_pos, 0, memory_order_relaxed);
        atomic_store_explicit(&W.started_epoch, p.epoch, memory_order_release);
        st.started = true;
        st.last_send = now;
    }
    uint32_t rf = shm->ring_frames;
    if (!rf || (uint64_t)rf * p.bpf_phys > ETA_SHM_RING_BYTES) return;   /* read from shared memory: bound it */
    /* Revision 1.9 (SPEC 11.4): the members in the stream; [0] is the first receiver. Alone, it is the stream. */
    member_params m[ETAD_MAX_MEMBERS];
    int nm = 1 + (p.n_more < ETAD_MAX_MEMBERS ? p.n_more : ETAD_MAX_MEMBERS - 1);
    m[0] = (member_params){ !p.out0, -1, p.gen, { 0 }, p.ppc, p.cap_frames };
    memcpy(m[0].peer, p.peer, 6);
    for (int i = 1; i < nm; i++) m[i] = p.more[i - 1];
    /* one that never opened has no packet count; splitting over 0 packets wrote past n[] below and crashed etad (0.5.3) */
    for (int i = 0; i < nm; i++) m[i].live = m[i].live && m[i].ppc >= 1 && m[i].ppc <= 255 && m[i].cap_frames;
    uint64_t cap = 0;   /* what every member can carry this cycle */
    for (int i = 0; i < nm; i++)
        if (m[i].live && (!cap || (uint64_t)m[i].ppc * m[i].cap_frames < cap)) cap = (uint64_t)m[i].ppc * m[i].cap_frames;
    if (!cap) return;
    int64_t due = target - (int64_t)st.read_pos;
    if (due < 0) due = 0;
    if (p.hold) {   /* at the timeline's pace: keeps the stream and its positions */
        if ((uint64_t)due > cap) due = (int64_t)cap;
        held_frames(shm, &p, rf, (uint32_t)due);
        goto convert;
    }
    uint64_t wp = atomic_load_explicit(&shm->write_pos, memory_order_acquire);
    /* Overrun: frames older than the ring holds behind the writer are gone. Skip to the
     * timeline; the wire position jumps too, so the receiver plays silence (design: Timeline). */
    int64_t ahead = (int64_t)(wp - (uint64_t)target);
    if (wp < (uint64_t)target) ahead = 0;
    if (due > (int64_t)rf - ahead - (int64_t)cap) {
        st.wire_pos += (uint64_t)due;
        st.read_pos = (uint64_t)target;
        atomic_fetch_add_explicit(&W.gaps, 1, memory_order_relaxed);
        due = 0;
    }
    /* Underrun: the writer is behind the timeline. Send what exists; positions don't skip. */
    uint64_t avail = wp > st.read_pos ? wp - st.read_pos : 0;
    if ((uint64_t)due > avail) {
        due = (int64_t)avail;
        atomic_fetch_add_explicit(&W.underruns, 1, memory_order_relaxed);
    }
    if ((uint64_t)due > cap) due = (int64_t)cap;
    for (uint32_t done = 0; done < (uint32_t)due;) {   /* copy out of the ring, across its wrap */
        uint32_t f = (uint32_t)due, at = (uint32_t)((st.read_pos + done) % rf), k = rf - at < f - done ? rf - at : f - done;
        memcpy(phys_buf + (size_t)done * p.bpf_phys, shm->ring + (size_t)at * p.bpf_phys, (size_t)k * p.bpf_phys);
        done += k;
    }
convert:;
    uint32_t f = (uint32_t)due;
    shape_now(&shape);
    if (f) eta_shape_run(&shape, phys_of(p.phys), p.wire, p.rate, phys_buf, wire_buf, f);
    /* A member new to the stream starts at wire position 0 here (SPEC 11.4: base) */
    uint32_t n[ETAD_MAX_MEMBERS][255], off[ETAD_MAX_MEMBERS] = { 0 }, most = 0, sent = 0;
    for (int i = 0; i < nm; i++) {
        if (!m[i].live) { st.in[i] = false; continue; }
        if (!st.in[i] || st.gen[i] != m[i].gen) {
            st.in[i] = true;
            st.gen[i] = m[i].gen;
            st.seq[i] = 0;
            st.base[i] = st.wire_pos;
            atomic_store_explicit(&W.base[i], st.base[i], memory_order_relaxed);
            atomic_store_explicit(&W.joined[i], m[i].gen + 1u, memory_order_release);
        }
        eta_split(f, m[i].ppc, m[i].cap_frames, n[i]);
        if (m[i].ppc > most) most = m[i].ppc;
    }
    /* SPEC 11.8: the receivers play the positions skipped as silence, and hold that much more from here on. After the
     * joins above, so a stream can begin with it. */
    if (p.lead > st.lead) { st.wire_pos += p.lead - st.lead; st.lead = p.lead; }
    /* Members take turns going first and their packets interleave, so no member's
     * cycle-start packet is always later than another's (SPEC 11.4) */
    for (uint32_t k = 0; k < most; k++)
        for (int j = 0; j < nm; j++) {
            int i = (int)((st.cycles + (uint32_t)j) % (uint32_t)nm);
            if (!m[i].live || k >= m[i].ppc) continue;
            uint32_t fr = n[i][k];
            memcpy(pkt + ETA_AUDIO_HDR, wire_buf + (size_t)off[i] * p.bpf_wire, (size_t)fr * p.bpf_wire);
            eta_audio_hdr h = { m[i].gen, (uint16_t)fr, st.seq[i]++, k == 0 ? ETA_F_CYCLE_START : 0, st.wire_pos - st.base[i] + off[i] };
            eta_audio_hdr_write(pkt, &h);
            size_t len = ETA_AUDIO_HDR + (size_t)fr * p.bpf_wire;
            if (i == 0) W.send(m[i].peer, pkt, len);
            else if (W.send_on) W.send_on(m[i].ifi, m[i].peer, pkt, len);
            off[i] += fr;
            sent++;
        }
    st.cycles++;
    st.read_pos += f;
    st.wire_pos += f;
    atomic_fetch_add_explicit(&W.packets, sent, memory_order_relaxed);
    if (!tb.denom) mach_timebase_info(&tb);
    eta_histo_add(&W.send_h, (uint32_t)((now - st.last_send) * tb.numer / tb.denom / 1000));
    st.last_send = now;
    atomic_store_explicit(&shm->read_pos, st.read_pos, memory_order_release);
    atomic_store_explicit(&W.sent_ns, now * tb.numer / tb.denom, memory_order_relaxed);
    atomic_store_explicit(&W.sent_wire_pos, st.wire_pos, memory_order_release);
}

_Atomic int sender_pace = SENDER_NORMAL;   /* control.c's `sender` mode: how the thread paces with no stream */

static void *thread_main(void *arg)
{
    (void)arg;
    pthread_setname_np("etad sender");
    thread_time_constraint_policy_data_t pol = {   /* design: Pacing, step 1 */
        .period = (uint32_t)etad_ns_to_ticks(ETA_CYCLE_NS),
        .computation = (uint32_t)etad_ns_to_ticks(100000),
        .constraint = (uint32_t)etad_ns_to_ticks(400000),
        .preemptible = 1,
    };
    if (thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&pol,
                          THREAD_TIME_CONSTRAINT_POLICY_COUNT) != KERN_SUCCESS)
        fprintf(stderr, "etad: warning: no time-constraint policy for the sender thread\n");
    /* ponytail: no audio work interval yet (design step 2); M0(c) decides if it's needed. */
    uint64_t cycle = etad_ns_to_ticks(ETA_CYCLE_NS), early = etad_ns_to_ticks(ETA_SEND_EARLY_WAKE_NS);
    uint32_t cycle_us = ETA_CYCLE_US;
    uint64_t deadline = mach_absolute_time();
    bool idle = false;   /* no stream to pace: sleep to the deadline, no early wake and spin */
    for (;;) {
        uint32_t want = stream_read().cycle_us;   /* SPEC 1.6: the stream's cycle (500 between streams) */
        if (!eta_cycle_ok(want)) want = ETA_CYCLE_US;
        if (want != cycle_us) {   /* a new period for the scheduler too */
            cycle_us = want;
            cycle = etad_ns_to_ticks((uint64_t)cycle_us * 1000);
            pol.period = (uint32_t)cycle;
            pol.constraint = (uint32_t)(cycle * 4 / 5);
            thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&pol, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        }
        if (idle) mach_wait_until(deadline);
        else {
            if (deadline > early) mach_wait_until(deadline - early);
            while (mach_absolute_time() < deadline) {}
        }
        uint64_t now = mach_absolute_time();
        if (!idle && now - deadline >= cycle) {   /* woke a cycle late or more: skip, never burst */
            atomic_fetch_add_explicit(&W.late_cycles, 1, memory_order_relaxed);
            deadline += (now - deadline) / cycle * cycle;
        }
        sender_cycle(now);
        /* No stream to pace: normal sleeps 20 ms (new sound waits at most that), standby 100 ms (nothing to start;
         * the plug-in calls the heartbeat stale after 200 ms). Priority paces every cycle. */
        int pace = atomic_load(&sender_pace);
        idle = pace != SENDER_PRIORITY && !stream_read().live;
        deadline = idle ? now + etad_ns_to_ticks(pace == SENDER_STANDBY ? 100000000 : 20000000) : deadline + cycle;
    }
    return NULL;
}

void sender_start(void)
{
    pthread_t t;
    pthread_create(&t, NULL, thread_main, NULL);
    pthread_detach(t);
}
