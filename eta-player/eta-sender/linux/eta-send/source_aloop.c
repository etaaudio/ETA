/* The ETA loopback card as eta-send's source on Linux. SPDX-License-Identifier: MIT
 *
 * Apps play to the "eta" ALSA device: device 0 of the kernel's snd-aloop
 * card loaded with id=ETA (packaging installs /etc/modprobe.d/eta.conf and
 * /etc/alsa/conf.d/50-eta.conf). eta-send captures device 1, which carries
 * exactly what was played, and sets the card's rate shift so both ends run
 * at the DAC's pace: nothing dropped, repeated or resampled. Integer formats
 * arrive bit-perfect; float (a desktop mix) is converted like on Windows.
 *
 * Same interface as the Windows driver source (windows/source_drv.h), so
 * eta-send's --driver code runs unchanged. */
#include "../../windows/source_drv.h"
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <string.h>

#define CARD "hw:ETA"
#define MARGIN_MS 12   /* capture queue we keep: aloop's jiffies timer moves in up to 10 ms steps (HZ=100) */

static struct {
    snd_ctl_t *ctl;
    snd_ctl_elem_value_t *active, *format, *rate, *chans, *shift[2];
    snd_pcm_t *pcm;
    drv_format last, open_as;
    long shift_now;
    double avg_ms;   /* capture queue, smoothed over ~1 s: aloop's timer moves it in steps */
    bool primed;
    drv_stats st;
} A;

static snd_ctl_elem_value_t *elem(const char *name, unsigned dev)
{
    snd_ctl_elem_value_t *v;
    if (snd_ctl_elem_value_malloc(&v)) return NULL;
    snd_ctl_elem_value_set_interface(v, SND_CTL_ELEM_IFACE_PCM);
    snd_ctl_elem_value_set_name(v, name);
    snd_ctl_elem_value_set_device(v, dev);
    snd_ctl_elem_value_set_subdevice(v, 0);
    if (snd_ctl_elem_read(A.ctl, v) < 0) { snd_ctl_elem_value_free(v); return NULL; }
    return v;
}

int drv_open(void)
{
    static bool said;
    if (snd_ctl_open(&A.ctl, CARD, 0) < 0) {
        if (!said) fprintf(stderr, "eta-send: no ETA loopback card: sudo modprobe snd-aloop id=ETA pcm_substreams=1 (packaging sets this up)\n");
        said = true;
        return -1;
    }
    /* "Slave" = the other end of the cable: on the capture device, what apps play. */
    A.active = elem("PCM Slave Active", 1);
    A.format = elem("PCM Slave Format", 1);
    A.rate = elem("PCM Slave Rate", 1);
    A.chans = elem("PCM Slave Channels", 1);
    A.shift[0] = elem("PCM Rate Shift 100000", 0);
    A.shift[1] = elem("PCM Rate Shift 100000", 1);
    if (!A.active || !A.format || !A.rate || !A.chans || !A.shift[0] || !A.shift[1]) {
        fprintf(stderr, "eta-send: " CARD " isn't an snd-aloop card\n");
        return -1;
    }
    A.shift_now = 100000;
    return 0;
}

static long rd(snd_ctl_elem_value_t *v)
{
    return snd_ctl_elem_read(A.ctl, v) < 0 ? -1 : snd_ctl_elem_value_get_integer(v, 0);
}

drv_format drv_get_format(void)
{
    drv_format f = A.last;
    f.running = rd(A.active) == 1;
    if (f.running) {
        long fmt = rd(A.format), rate = rd(A.rate), ch = rd(A.chans);
        static const struct { long a; eta_phys p; } m[] = {
            { SND_PCM_FORMAT_S16_LE, ETA_PHYS_S16 }, { SND_PCM_FORMAT_S24_3LE, ETA_PHYS_S24_3 },
            { SND_PCM_FORMAT_S24_LE, ETA_PHYS_S24_4 }, { SND_PCM_FORMAT_S32_LE, ETA_PHYS_S32 },
            { SND_PCM_FORMAT_FLOAT_LE, ETA_PHYS_F32 },
        };
        bool ok = false;
        for (size_t i = 0; i < sizeof m / sizeof m[0]; i++)
            if (m[i].a == fmt) { f.phys = m[i].p; ok = true; }
        static bool said;
        if ((!ok || ch != 2) && !said) fprintf(stderr, "eta-send: an app plays %ld channels, ALSA format %ld: ETA takes stereo S16/S24/S32/float\n", ch, fmt), said = true;
        if (ok && ch == 2 && rate > 0) { f.rate = (uint32_t)rate; f.known = true; A.last = f; }
    }
    return f;
}

static void close_pcm(void)
{
    if (A.pcm) snd_pcm_close(A.pcm);
    A.pcm = NULL;
}

static bool open_pcm(drv_format f)
{
    static const snd_pcm_format_t af[] = { SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S24_3LE, SND_PCM_FORMAT_S24_LE,
                                           SND_PCM_FORMAT_S32_LE, SND_PCM_FORMAT_FLOAT_LE };
    close_pcm();
    if (snd_pcm_open(&A.pcm, CARD ",1,0", SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK) < 0) return A.pcm = NULL, false;
    if (snd_pcm_set_params(A.pcm, af[f.phys], SND_PCM_ACCESS_RW_INTERLEAVED, 2, f.rate, 0, 200000) < 0 ||
        snd_pcm_start(A.pcm) < 0) {
        fprintf(stderr, "eta-send: can't capture the ETA loopback at %u Hz\n", f.rate);
        close_pcm();
        return false;
    }
    A.open_as = f;
    A.primed = false;
    A.avg_ms = MARGIN_MS;
    return true;
}

eta_shape *drv_shape;

void drv_read(eta_format w, uint8_t *out, uint32_t frames, uint32_t owed)
{
    static uint8_t in[16384 * 8];
    uint32_t bpf = eta_bytes_per_frame(w), got = 0;
    drv_format f = A.last;
    if (f.known && (!A.pcm || f.rate != A.open_as.rate || f.phys != A.open_as.phys)) open_pcm(f);
    if (A.pcm && frames <= 16384) {
        snd_pcm_sframes_t av = snd_pcm_avail(A.pcm);
        if (av == -EPIPE) { snd_pcm_prepare(A.pcm); snd_pcm_start(A.pcm); A.primed = false; A.st.resyncs++; av = 0; }
        uint32_t margin = A.open_as.rate * MARGIN_MS / 1000;
        if (!A.primed && av >= (snd_pcm_sframes_t)margin) A.primed = true;   /* start reading with a margin queued */
        if (A.primed && av > (snd_pcm_sframes_t)(margin * 4 + owed)) {   /* far ahead of what is still due: drop back to the margin */
            snd_pcm_forward(A.pcm, (snd_pcm_uframes_t)(av - margin - owed));
            A.st.resyncs++;
        }
        if (A.primed) {
            snd_pcm_sframes_t r = snd_pcm_readi(A.pcm, in, frames);
            if (r > 0) got = (uint32_t)r;
            if (got) eta_shape_run(drv_shape, A.open_as.phys, w, A.open_as.rate, in, out, got);
        }
        snd_pcm_sframes_t left = snd_pcm_avail(A.pcm);
        A.st.level_ms = left > 0 ? left * 1000.0 / A.open_as.rate : 0;
        A.avg_ms += (A.st.level_ms - A.avg_ms) * 0.002;
    }
    if (got < frames) {   /* not playing, or behind: silence */
        memset(out + (size_t)got * bpf, 0, (size_t)(frames - got) * bpf);
        A.st.silent += frames - got;
    }
}

/* Both ends of the cable run at nominal * shift / 100000 (10 ppm steps). The
 * DAC offset sets it; the capture queue's distance from the margin trims it,
 * so the 10 ppm steps average out instead of drifting the queue. */
void drv_set_ppb(int64_t ppb)
{
    if (!A.ctl) return;
    double trim = 0;
    if (A.pcm && A.primed) {
        double err = A.avg_ms - MARGIN_MS;   /* ms too much queued */
        trim = -err * 10;                          /* 1 ms off: 10 units = 100 ppm, correcting over ~10 s */
        if (trim > 200) trim = 200;
        if (trim < -200) trim = -200;
    }
    /* measured on a Pi 4 (kernel 6.18): a larger shift slows the cable, so both terms go in negated */
    double u = -(double)ppb / 1e4 - trim;
    long v = 100000 + (long)(u + (u >= 0 ? 0.5 : -0.5));
    if (v == A.shift_now) return;
    A.shift_now = v;
    for (int d = 0; d < 2; d++) {
        snd_ctl_elem_value_set_integer(A.shift[d], 0, v);
        snd_ctl_elem_write(A.ctl, A.shift[d]);
    }
}

drv_stats drv_get_stats(void) { return A.st; }
