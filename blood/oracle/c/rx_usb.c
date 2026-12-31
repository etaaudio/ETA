/* 2.8.1's usb_dac.c and usb_out.c on their own pretend DAC, for rx_tests.blood. SPDX-License-Identifier: MIT */
#define W(name) c_world_##name
#include "rx_usb_world.h"
#include <stdio.h>
#define rx c_usb_rx   /* not the poll thread's */
#define rx_mono c_usb_mono
#define usb_held c_usb_held
#define alsa_sink c_usb_alsa_sink   /* the test asks ALSA itself: this one only says what it offers */
#define ioctl fake_ioctl
#define nanosleep fake_sleep
#include "rx_usb_dac.c"
#include "rx_usb_out.c"
#undef ioctl
#undef nanosleep

struct rx rx;
uint64_t rx_mono(void) { return now_ns; }

/* ---- usb_dac.c alone ---- */
static usb_dac d;
static uint8_t *desc;   /* exactly as long as it is */
static size_t ndesc;
static struct { struct usbdevfs_urb u; struct usbdevfs_iso_packet_desc room[MAX_PACKS]; } t;

static int64_t *put_setting(int64_t *o, const dac_setting *a)
{
    int64_t v[] = { a->alt, a->ep_out, a->ep_fb, a->subslot, a->bits, a->ch, a->term, a->out_max, a->out_shift, a->fb_max, a->fb_shift };
    memcpy(o, v, sizeof v);
    return o + sizeof v / sizeof v[0];
}

int c_dac_parse(const uint8_t *b, size_t n)
{
    free(desc);
    desc = malloc(n ? n : 1);
    memcpy(desc, b, ndesc = n);
    return dac_parse(&d, desc, n);
}
int c_dac_clock(void) { return dac_clock(&d, 0, desc, ndesc); }
void c_dac_dsd(uint8_t on) { d.dsd = on; }
int c_dac_fits(uint8_t bytes, uint32_t rate) { return dac_fits(&d, bytes, rate); }
int c_dac_set(uint8_t bytes, uint32_t rate) { return dac_set(&d, 0, bytes, rate); }
int c_dac_stop(void) { return dac_stop(&d, 0); }
void c_dac_is(int64_t *o, size_t n)   /* 53 numbers, then each format and rate */
{
    (void)n;
    *o++ = d.ac_if; *o++ = d.as_if; *o++ = d.more;
    for (int i = 0; i < 3; i++) o = put_setting(o, &d.set[i]);
    o = put_setting(o, &d.raw);
    *o++ = d.clock; *o++ = d.nf; *o++ = d.a ? d.a == &d.raw ? 3 : d.a - d.set : -1; *o++ = d.rate; *o++ = d.nominal; *o++ = d.fb; *o++ = d.phase; *o++ = d.scale;
    for (unsigned i = 0; i < d.nf; i++) { *o++ = d.f[i].bytes == DAC_DSD ? 3 : d.f[i].bytes - 2; *o++ = d.f[i].rate; }
}
static uint64_t told(uint32_t *o, uint32_t frames)
{
    for (int i = 0; i < t.u.number_of_packets; i++) o[i] = t.u.iso_frame_desc[i].length;
    return (uint64_t)t.u.endpoint << 56 | (uint64_t)t.u.number_of_packets << 32 | frames;
}
uint64_t c_dac_packets(uint32_t us, uint32_t *o, size_t n)
{
    (void)n;
    uint32_t frames = dac_packets(&d, &t.u, us);
    dac_keep(&d);
    return told(o, frames);
}
uint64_t c_dac_ask(uint32_t us, uint32_t *o, size_t n) { (void)n; dac_ask_feedback(&d, &t.u, us); return told(o, 0); }
int c_dac_follow(uint32_t count, const uint32_t *actual, size_t na, const uint8_t *data, size_t nd)   /* after c_dac_ask; data: 4 bytes a packet */
{
    static uint8_t b[4 * MAX_PACKS];
    (void)na; (void)nd;
    t.u.buffer = b;
    t.u.number_of_packets = (int)count;
    for (uint32_t i = 0, at = 0; i < count; at += t.u.iso_frame_desc[i++].length) {
        t.u.iso_frame_desc[i].actual_length = actual[i];
        t.u.iso_frame_desc[i].status = actual[i] ? 0 : 1;
        memcpy(b + at, data + 4 * i, t.u.iso_frame_desc[i].length);
    }
    return dac_feedback(&d, &t.u);
}

/* ---- usb_out.c ---- */
static eta_caps alsa_has;
static void a_caps(eta_caps *c) { *c = alsa_has; snprintf(rx.dac_name, sizeof rx.dac_name, "Test DAC"); }
static void a_close(int k) { (void)k; }
const sink_ops alsa_sink = { .name = "alsa", .caps = a_caps, .close = a_close };

void c_usb_new(const char *cards, size_t a, const char *devices, size_t b)
{
    if (u.direct) usb_sink.close(0);
    memset(&u, 0, sizeof u);
    u.fd = -1;
    snprintf(asound, sizeof asound, "%.*s", (int)a, cards);
    snprintf(usbdev, sizeof usbdev, "%.*s", (int)b, devices);
    if (!rx.ring.buf) ring_alloc(&rx.ring);
}

/* As the helper looks for the DAC `id`, for which ALSA offers `alsa`: 5 bytes a format. o: formats on offer, is it ETA's, tries that weren't
 * allowed, its card. s: its id, the one that is refused, and what was said last. */
size_t c_usb_look(const uint8_t *alsa, size_t n, uint8_t busy, uint32_t dacs, const char *id, size_t ni, int64_t *o, size_t no, char *s, size_t cap)
{
    eta_caps c = { 0 };
    alsa_has.n = 0;
    for (size_t i = 0; i < n; i += 5) alsa_has.e[alsa_has.n++] = (eta_cap_entry){ alsa[i], read32(alsa + i + 1) };
    rx.busy = busy;
    rx.ndev = (int)dacs;
    snprintf(rx.dev[0], sizeof rx.dev[0], "%.*s", (int)ni, id);
    usb_sink.caps(&c);
    int64_t v[] = { c.n, u.direct, u.denied, u.direct ? u.card : -1 };
    memcpy(o, v, no * 8);
    return (size_t)snprintf(s, cap, "%s|%s|%s", rx.dev[0], u.refused, u.said);
}
int c_usb_open(uint8_t f, uint32_t rate, uint32_t buffer_us) { atomic_store(&rx.buffer_us, buffer_us); return (usb_sink.open)(0, (eta_format)f, rate); }
void c_usb_ring(uint8_t f, uint32_t rate) { ring_reset(&rx.ring, (eta_format)f, rate); }
void c_usb_put(uint64_t pos, const uint8_t *s, size_t n, uint32_t frames) { (void)n; ring_put(&rx.ring, pos, s, frames); }
int64_t c_usb_do(uint8_t what, uint32_t frames)
{
    switch (what) {
    case 0: return usb_sink.delay(0, NULL);
    case 1: usb_sink.fill(0, &rx.ring, frames); return 0;
    case 2: usb_sink.start(0); return 0;
    case 3: usb_sink.stop(0); return 0;
    case 4: usb_sink.close(0); return 0;
    case 5: return usb_lost();
    case 6: return usb_bad();
    case 7: return usb_sink.fill_ms(0);
    case 8: return u.direct;
    case 9: return rx.ring.gaps;
    }
    return -1;
}
