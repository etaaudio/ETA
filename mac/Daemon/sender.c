/* Design item 40: the sender thread (Technical Plan -> Pacing, Timeline).
 * SPDX-License-Identifier: MIT
 *
 * Each 500 us: read the plug-in's timeline, take the frames due from the shm
 * ring, convert them to the wire format, split them over exactly
 * packets_per_cycle packets and send. No locks, no allocation. */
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
    uint32_t seq;
} st;

static uint8_t phys_buf[ETA_MAX_PACKET * 2], pkt[ETA_MAX_PACKET];

void sender_cycle(uint64_t now)
{
    eta_shm *shm = W.shm;
    atomic_fetch_add_explicit(&shm->daemon_heartbeat, 1, memory_order_relaxed);
    stream_params p = stream_read();
    if (!p.live) return;
    if (p.epoch != st.epoch) {   /* a new stream: positions start over */
        st.epoch = p.epoch;
        st.started = false;
        st.seq = 0;
        st.wire_pos = 0;
    }
    eta_anchor_val a = eta_anchor_read(&shm->anchor);
    if (!a.host) return;   /* no timeline yet (eta play publishes one when the stream starts) */
    int64_t target = eta_target_pos(&a, now, p.rate, &shm->timebase);
    if (target < 0) target = 0;
    if (!st.started) {   /* design: at stream open, read_pos = target_pos, stream_base = read_pos */
        st.read_pos = (uint64_t)target;
        atomic_store_explicit(&shm->stream_base, st.read_pos, memory_order_relaxed);
        atomic_store_explicit(&W.sent_wire_pos, 0, memory_order_relaxed);
        atomic_store_explicit(&W.started_epoch, p.epoch, memory_order_release);
        st.started = true;
        st.last_send = now;
    }
    uint32_t rf = shm->ring_frames;
    if (!rf || (uint64_t)rf * p.bpf_phys > ETA_SHM_RING_BYTES) return;   /* read from shared memory: bound it */
    int64_t due = target - (int64_t)st.read_pos;
    if (due < 0) due = 0;
    uint64_t wp = atomic_load_explicit(&shm->write_pos, memory_order_acquire);
    /* Overrun: frames older than the ring holds behind the writer are gone. Skip to the
     * timeline; the wire position jumps too, so the receiver plays silence (design: Timeline). */
    int64_t ahead = (int64_t)(wp - (uint64_t)target);
    if (wp < (uint64_t)target) ahead = 0;
    if (due > (int64_t)rf - ahead - (int64_t)p.ppc * p.cap_frames) {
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
    uint32_t n[255];
    eta_split((uint32_t)(due > UINT32_MAX ? UINT32_MAX : due), p.ppc, p.cap_frames, n);
    for (uint32_t i = 0; i < p.ppc; i++) {
        uint32_t f = n[i];
        for (uint32_t done = 0; done < f;) {   /* copy out of the ring, across its wrap */
            uint32_t at = (uint32_t)((st.read_pos + done) % rf), k = rf - at < f - done ? rf - at : f - done;
            memcpy(phys_buf + (size_t)done * p.bpf_phys, shm->ring + (size_t)at * p.bpf_phys, (size_t)k * p.bpf_phys);
            done += k;
        }
        if (f) eta_convert(phys_of(p.phys), p.wire, phys_buf, pkt + ETA_AUDIO_HDR, f);
        eta_audio_hdr h = { p.gen, (uint16_t)f, st.seq++, i == 0 ? ETA_F_CYCLE_START : 0, st.wire_pos };
        eta_audio_hdr_write(pkt, &h);
        W.send(p.peer, pkt, ETA_AUDIO_HDR + (size_t)f * p.bpf_wire);
        st.read_pos += f;
        st.wire_pos += f;
    }
    atomic_fetch_add_explicit(&W.packets, p.ppc, memory_order_relaxed);
    if (!tb.denom) mach_timebase_info(&tb);
    eta_histo_add(&W.send_h, (uint32_t)((now - st.last_send) * tb.numer / tb.denom / 1000));
    st.last_send = now;
    atomic_store_explicit(&shm->read_pos, st.read_pos, memory_order_release);
    atomic_store_explicit(&W.sent_wire_pos, st.wire_pos, memory_order_release);
}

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
        if (deadline > early) mach_wait_until(deadline - early);
        while (mach_absolute_time() < deadline) {}
        uint64_t now = mach_absolute_time();
        if (now - deadline >= cycle) {   /* woke a cycle late or more: skip, never burst */
            atomic_fetch_add_explicit(&W.late_cycles, 1, memory_order_relaxed);
            deadline += (now - deadline) / cycle * cycle;
        }
        sender_cycle(now);
        deadline += cycle;
    }
    return NULL;
}

void sender_start(void)
{
    pthread_t t;
    pthread_create(&t, NULL, thread_main, NULL);
    pthread_detach(t);
}
