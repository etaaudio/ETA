/* etad sender + caps mapping, without root, launchd or a plug-in. macOS only.
 * SPDX-License-Identifier: MIT
 * Build and run: make -C mac test-etad, or:
 *   clang -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -Icommon -Imac/Shared -Imac/Daemon \
 *     tests/test_etad_sender.c mac/Daemon/sender.c mac/Daemon/caps.c common/eta_proto.c common/eta_timeline.c \
 *     common/eta_format.c common/eta_histo.c -o $TMPDIR/test_etad_sender
 *
 * A fake plug-in writes the ring and publishes a lap timeline (timebase 1:1, so
 * host ticks are ns); sender_cycle runs on a fake clock; a fake transport checks
 * every packet: sequence, position, cycle flag, and the converted samples. */
#include "etad.h"
#include "eta_timeline.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE  48000
#define RF    12000            /* 250 ms ring at 48 kHz */
#define T0    1000000000ull
#define CYC   500000ull

static eta_shm *shm;
static eta_lap lap, nxt;
static uint64_t wpos;          /* plug-in write position */

/* Sample the plug-in writes at Mac position s (16-bit stereo). */
static int16_t L(uint64_t s) { return (int16_t)(s * 7u + 3u); }
static int16_t R(uint64_t s) { return (int16_t)~(s * 13u); }

static void plugin_write_to(uint64_t upto)
{
    for (; wpos < upto; wpos++) {
        uint8_t *p = shm->ring + (wpos % RF) * 4;
        int16_t l = L(wpos), r = R(wpos);
        memcpy(p, &l, 2);
        memcpy(p + 2, &r, 2);
    }
    atomic_store(&shm->write_pos, wpos);
}

static void plugin_tick(uint64_t now)
{
    while (now >= nxt.host) {
        lap = nxt;
        eta_lap_next(&nxt, 0);
        eta_anchor_publish(&shm->anchor, &lap, 0);
    }
}

static int64_t target_at(uint64_t now)
{
    eta_anchor_val a = eta_anchor_read(&shm->anchor);
    return eta_target_pos(&a, now, RATE, &shm->timebase);
}

/* ---- fake transport ---- */
static uint32_t silent;
static struct {
    uint32_t next_seq, packets, in_cycle;
    uint64_t next_pos, frames, cycles;
    bool have;
    int fails;
} tx;

static int fake_send(const uint8_t dst[6], const void *buf, size_t len)
{
    (void)dst;
    eta_audio_hdr h;
    assert(eta_audio_hdr_read(buf, len, &h) == 0);
    assert(len == ETA_AUDIO_HDR + (size_t)h.frames * 8);   /* S32_LE on the wire */
    if (tx.have) {
        if (h.seq != tx.next_seq) tx.fails++;
        if (h.pos != tx.next_pos) tx.fails++;
    }
    if (h.flags & ETA_F_CYCLE_START) tx.cycles++;
    tx.have = true;
    tx.next_seq = h.seq + 1;
    tx.next_pos = h.pos + h.frames;
    tx.frames += h.frames;
    tx.packets++;
    /* wire pos -> Mac pos via stream_base; S16 << 16 must arrive unchanged in S32_LE */
    uint64_t base = atomic_load(&shm->stream_base);
    const uint8_t *s = (const uint8_t *)buf + ETA_AUDIO_HDR;
    for (uint32_t i = 0; i < h.frames; i++) {
        int32_t l, r;
        memcpy(&l, s + i * 8, 4);
        memcpy(&r, s + i * 8 + 4, 4);
        uint64_t mac = base + h.pos + i;
        if (!l && !r) { silent++; continue; }   /* a held stream's silence */
        if (mac >= wpos) { silent++; continue; }   /* its fade: pause_test */
        if (l != (int32_t)((uint32_t)(uint16_t)L(mac) << 16) || r != (int32_t)((uint32_t)(uint16_t)R(mac) << 16)) {
            if (tx.fails++ < 3) printf("FAIL sample at mac pos %llu\n", (unsigned long long)mac);
        }
    }
    return 0;
}

static stream_params params(uint32_t epoch)
{
    uint32_t payload = 1500 - ETA_AUDIO_HDR;
    return (stream_params){ .live = true, .epoch = epoch, .gen = 7, .peer = { 1, 2, 3, 4, 5, 6 }, .rate = RATE,
                            .phys = ETA_SHM_PHYS_S16, .wire = ETA_FMT_S32_LE, .bpf_phys = 4, .bpf_wire = 8,
                            .ppc = eta_packets_per_cycle(RATE, 8, (uint16_t)payload, ETA_CYCLE_US), .cap_frames = payload / 8 };
}

/* Run cycles from cycle a to b; the plug-in stays `ahead` frames past the timeline unless paused. */
static void run(uint64_t a, uint64_t b, int64_t ahead, bool writer, bool sender)
{
    for (uint64_t i = a; i < b; i++) {
        uint64_t now = T0 + i * CYC;
        plugin_tick(now);
        if (writer) plugin_write_to((uint64_t)(target_at(now) + ahead));
        if (sender) sender_cycle(now);
    }
}

static void stream_test(void)
{
    shm->phys = ETA_SHM_PHYS_S16;
    shm->rate = RATE;
    shm->bytes_per_frame = 4;
    shm->ring_frames = RF;
    shm->timebase = (eta_timebase){ 1, 1 };
    eta_lap_init(&lap, T0, RF, RATE, shm->timebase);
    nxt = lap;
    eta_lap_next(&nxt, 0);
    eta_anchor_publish(&shm->anchor, &lap, 0);
    W.send = fake_send;
    stream_params p = params(1);
    stream_publish(&p);

    /* 2 s steady: every frame due is sent, in order, converted exactly */
    run(0, 4000, 480, true, true);
    assert(tx.fails == 0);
    assert(tx.packets == 4000 * p.ppc && tx.cycles == 4000);
    int64_t lag = target_at(T0 + 3999 * CYC) - (int64_t)atomic_load(&shm->read_pos);
    assert(lag >= 0 && lag <= 24);   /* sends what is due each cycle, at most one cycle behind */
    assert(atomic_load(&W.gaps) == 0 && atomic_load(&W.underruns) == 0);
    printf("ok   steady stream: %llu frames, %u packets, contiguous, S16 -> S32_LE exact\n",
           (unsigned long long)tx.frames, tx.packets);

    /* writer stalls 20 ms (it was 10 ms ahead): underruns counted, positions don't skip, data still exact */
    run(4000, 4040, 0, false, true);
    run(4040, 6000, 480, true, true);
    assert(atomic_load(&W.underruns) > 0 && atomic_load(&W.gaps) == 0 && tx.fails == 0);
    printf("ok   writer stall: %llu underrun cycles, no position skip\n", (unsigned long long)atomic_load(&W.underruns));

    /* sender stalls 300 ms (> 250 ms ring): one gap, wire position jumps, then exact again */
    uint64_t before = atomic_load(&W.sent_wire_pos);
    run(6000, 6600, 480, true, false);
    tx.have = false;                   /* the jump is expected: re-anchor the checker */
    run(6600, 8000, 480, true, true);
    assert(atomic_load(&W.gaps) == 1 && tx.fails == 0);
    assert(atomic_load(&W.sent_wire_pos) > before + 14000);
    printf("ok   sender stall: overrun skipped once, wire position jumped, data exact after\n");

    /* held (the plug-in's IO stopped a moment ago): silence on the timeline, positions run on,
     * no gap and no underrun counted; then the ring again where the writer picks up */
    uint64_t gaps = atomic_load(&W.gaps), under = atomic_load(&W.underruns), wire = atomic_load(&W.sent_wire_pos);
    p.hold = true;
    stream_publish(&p);
    silent = 0;
    run(8000, 8400, 480, false, true);   /* 200 ms, writer stopped */
    assert(silent > 9000 && atomic_load(&W.sent_wire_pos) - wire > 9500);
    assert(atomic_load(&W.gaps) == gaps && atomic_load(&W.underruns) == under && tx.fails == 0);
    p.hold = false;
    stream_publish(&p);
    run(8400, 8600, 480, true, true);   /* the writer starts again at the timeline */
    assert(atomic_load(&W.gaps) == gaps && tx.fails == 0);
    printf("ok   held stream: %u silent frames, positions continuous, then audio again\n", silent);

    /* new stream epoch: positions start over at 0 */
    p = params(2);
    stream_publish(&p);
    tx.have = false;
    tx.next_seq = 0;
    run(8600, 8610, 480, true, true);
    assert(tx.next_seq == 10 * p.ppc && tx.fails == 0);
    printf("ok   new stream: sequence and wire position restart\n");

    /* shared memory is input: a ring length past ring[] sends nothing instead of reading past it */
    shm->ring_frames = 0xffffffffu;
    uint32_t sent = tx.packets;
    run(8610, 8620, 480, false, true);
    assert(tx.packets == sent);
    shm->ring_frames = RF;
    printf("ok   bad ring length: ignored, no read past the ring\n");

    /* not live: nothing sent, heartbeat still advances */
    p.live = false;
    stream_publish(&p);
    uint32_t pk = tx.packets;
    uint64_t hb = atomic_load(&shm->daemon_heartbeat);
    run(8620, 8630, 480, true, true);
    assert(tx.packets == pk && atomic_load(&shm->daemon_heartbeat) == hb + 10);
    printf("ok   idle: no packets, heartbeat every cycle\n");
}

/* A pause while the app's last frames are unsent, in every format: they are sent, then the last one fades to
 * zero in 5 ms, then zeros. DoP and DSD are never scaled. */
static uint8_t got[RATE * 8];
static uint32_t ngot;
static int keep(const uint8_t dst[6], const void *buf, size_t len)
{
    (void)dst;
    assert(ngot + len - ETA_AUDIO_HDR <= sizeof got);
    memcpy(got + ngot, (const uint8_t *)buf + ETA_AUDIO_HDR, len - ETA_AUDIO_HDR);
    ngot += (uint32_t)(len - ETA_AUDIO_HDR);
    return 0;
}

static void put_frame(uint32_t phys, uint8_t *o, uint64_t s, bool dop)
{
    for (int c = 0; c < 2; c++) {
        int32_t v = c ? -0x40000000 : 0x40000000;   /* half of full scale, 24 bits of it */
        if (dop) v = (int32_t)((s & 1 ? 0xFA000000u : 0x05000000u) | 0x695A00u);
        float f = (float)v / 2147483648.0f;
        if (phys == ETA_SHM_PHYS_S16) memcpy(o + 2 * c, (uint8_t *)&v + 2, 2);
        else if (phys == ETA_SHM_PHYS_S24_3) memcpy(o + 3 * c, (uint8_t *)&v + 1, 3);
        else if (phys == ETA_SHM_PHYS_F32) memcpy(o + 4 * c, &f, 4);
        else { if (phys == ETA_SHM_PHYS_S24_4) v >>= 8; memcpy(o + 4 * c, &v, 4); }
    }
}

static void pause_test(void)
{
    static const uint16_t bpf[] = { 4, 6, 8, 8, 8, 8 };
    const uint32_t fade = RATE * FADE_MS / 1000, stop = 5000;
    W.send = keep;
    for (int t = 0; t < 9; t++) {   /* 0-4: PCM, 5: native DSD, 6-8: DoP in 24, 24-in-32 and 32 bits */
        bool dop = t > 5;
        uint32_t phys = dop ? (uint32_t)t - 5 : (uint32_t)t;
        stream_params p = params(100 + (uint32_t)t);
        p.phys = phys;
        p.bpf_phys = bpf[phys];
        if (phys == ETA_SHM_PHYS_DSD32) p.wire = ETA_FMT_DSD_U32_BE;
        shm->phys = phys;
        shm->bytes_per_frame = bpf[phys];
        shm->ring_frames = RF;
        memset(shm->ring, 0, RF * 8);
        for (uint32_t s = 0; s < stop; s++) put_frame(phys, shm->ring + s * bpf[phys], s, dop);
        atomic_store(&shm->write_pos, stop);
        eta_lap_init(&lap, T0, RF, RATE, shm->timebase);
        eta_anchor_publish(&shm->anchor, &lap, 0);
        stream_publish(&p);
        ngot = 0;
        for (uint64_t i = 0; i < 400; i++) {   /* 200 ms; the app stops at 90 ms, 14 ms of it still to send */
            if (i == 180) { p.hold = true; stream_publish(&p); }
            sender_cycle(T0 + i * CYC);
        }
        uint32_t n = ngot / 8;
        assert(n > stop + 2 * fade);
        for (uint32_t s = 0; s < n; s++) {
            int32_t l, r;
            memcpy(&l, got + s * 8, 4);
            memcpy(&r, got + s * 8 + 4, 4);
            if (s < stop) assert(l && r);
            else if (t >= 5 || s >= stop + fade) assert(!l && !r);
            else {
                double want = 0.5 * (fade - 1 - (s - stop)) / fade, a = l / 2147483648.0, b = r / 2147483648.0;
                assert(a > want - 1e-4 && a < want + 1e-4 && b > -want - 1e-4 && b < -want + 1e-4);
            }
        }
    }
    printf("ok   pause: the rest is sent, a 5 ms fade in every PCM format, none in DoP or DSD\n");
}

static void caps_test(void)
{
    static const uint32_t rates[] = { 192000, 44100, 48000, 88200, 96000, 176400 };   /* any order */
    eta_caps c = { 0 };
    for (int i = 0; i < 6; i++) {   /* the user's Schiit: S16_LE, S24_3LE, S32_LE at 44.1-192 kHz */
        c.e[c.n++] = (eta_cap_entry){ ETA_FMT_S16_LE, rates[i] };
        c.e[c.n++] = (eta_cap_entry){ ETA_FMT_S24_3LE, rates[i] };
        c.e[c.n++] = (eta_cap_entry){ ETA_FMT_S32_LE, rates[i] };
    }
    eta_shm_format f[ETA_SHM_FORMATS];
    uint32_t n = caps_advertise(&c, f, ETA_SHM_FORMATS);
    assert(n == 30);
    for (uint32_t i = 0; i < n; i++) {
        assert(f[i].phys == i % 5);                       /* S16, S24_3, S24_4, S32, F32 at each rate */
        assert(i < 5 || f[i].rate >= f[i - 1].rate);      /* ascending */
    }
    assert(f[0].rate == 44100 && f[29].rate == 192000);

    eta_caps s16 = { 1, { { ETA_FMT_S16_LE, 44100 } } };   /* a 16-bit-only DAC: no 24/32-bit device formats */
    n = caps_advertise(&s16, f, ETA_SHM_FORMATS);
    assert(n == 2 && f[0].phys == ETA_SHM_PHYS_S16 && f[1].phys == ETA_SHM_PHYS_F32);

    eta_caps none = { 0 };
    assert(caps_advertise(&none, f, ETA_SHM_FORMATS) == 0);

    caps_publish(shm, f, 2, "ETA: Test DAC");
    assert(atomic_load(&shm->caps_seq) == 2 && atomic_load(&shm->caps_generation) == 1);
    assert(shm->n_formats == 2 && !strcmp(shm->device_name, "ETA: Test DAC"));
    printf("ok   caps -> device formats (Schiit: 30; 16-bit-only DAC: S16 + float) and publish\n");
}

int main(void)
{
    shm = calloc(1, sizeof *shm);
    assert(shm);
    shm->ring_bytes = ETA_SHM_RING_BYTES;
    W.shm = shm;
    stream_test();
    pause_test();
    caps_test();
    printf("all passed\n");
    free(shm);
    return 0;
}
