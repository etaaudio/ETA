/* A pretend libasound with two cards, for rx_tests.blood: 2.8.1's alsa_out.c plays hw:0 and Blood's alsa.blood hw:1, and every call is
 * written down with what it was given, so the two can be compared. As in the kernel and alsa-lib, a card that is unplugged keeps its last
 * position and only its state changes.
 * With -DPRELOAD it is a library for LD_PRELOAD instead, for talk.py: two cards that are always there and take everything.
 * SPDX-License-Identifier: MIT */
#include "rx_rx.h"
#include <alsa/asoundlib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CARDS 2
struct _snd_pcm { int dev, plug; bool running; uint64_t t0, looked, stamp; snd_pcm_uframes_t written, done, frames; uint32_t rate, width; uint8_t *mem; snd_pcm_channel_area_t ar[2]; };
struct _snd_pcm_hw_params { snd_pcm_t *h; uint32_t rate, width, buffer_us; };
struct _snd_pcm_sw_params { snd_pcm_t *h; };
struct _snd_pcm_info { int dev, unit, stream; };

static struct { int plug, fail_in, stamps; uint64_t can; char log[1 << 16]; size_t n; int open; uint8_t heard[1 << 18]; size_t nheard; } card[CARDS]
#ifdef PRELOAD
    = { [0 ... CARDS - 1] = { .plug = 1, .stamps = 1, .can = ~0ull } }
#endif
    ;
#ifdef PRELOAD
__attribute__((visibility("hidden"))) uint64_t rx_mono(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
#define SAY(...) fprintf(stderr, __VA_ARGS__)   /* into the receiver's log */
#else
#define SAY(...) (void)0
#endif
static void note(int dev, const char *f, ...)
{
    va_list a;
    va_start(a, f);
    if (card[dev].n + 200 < sizeof card[dev].log) card[dev].n += (size_t)vsnprintf(card[dev].log + card[dev].n, 200, f, a);
    va_end(a);
}
/* one of the calls that set it up fails, if the test says so */
static int step(int dev) { return card[dev].plug && (!card[dev].fail_in || --card[dev].fail_in) ? 0 : -EINVAL; }
static bool there(snd_pcm_t *h) { return h->plug == card[h->dev].plug; }

void c_card(uint32_t dev, uint32_t plug, uint64_t can, uint32_t fail_in, uint32_t stamps)
{
    card[dev].plug = (int)plug;
    card[dev].can = can;
    card[dev].fail_in = (int)fail_in;
    card[dev].stamps = (int)stamps;
}
size_t c_card_said(uint32_t dev, uint8_t *o, size_t cap)   /* what was called since the last time */
{
    size_t n = card[dev].n < cap ? card[dev].n : cap;
    memcpy(o, card[dev].log, n);
    card[dev].n = 0;
    return n;
}
size_t c_card_heard(uint32_t dev, uint8_t *o, size_t cap)
{
    size_t n = card[dev].nheard < cap ? card[dev].nheard : cap;
    memcpy(o, card[dev].heard, n);
    card[dev].nheard = 0;
    return n;
}
uint32_t c_card_open(uint32_t dev) { return (uint32_t)card[dev].open; }

int snd_pcm_open(snd_pcm_t **h, const char *n, snd_pcm_stream_t s, int m)
{
    const char *id = strstr(n, "CARD=Card");   /* hw:CARD=Card11,DEV=0, or hw:1 */
    int dev = id ? atoi(id + 9) / 11 : atoi(n + 3);
    note(dev, "open %d %d\n", s, m);
    if (!card[dev].plug) return -ENODEV;
    *h = calloc(1, sizeof **h);
    (*h)->dev = dev;
    (*h)->plug = card[dev].plug;
    card[dev].open++;
    return 0;
}
int snd_pcm_close(snd_pcm_t *h) { note(h->dev, "close\n"); SAY("card %d closed\n", h->dev); card[h->dev].open--; free(h->mem); free(h); return 0; }
snd_pcm_state_t snd_pcm_state(snd_pcm_t *h) { note(h->dev, "state\n"); return !there(h) ? SND_PCM_STATE_DISCONNECTED : h->running ? SND_PCM_STATE_RUNNING : SND_PCM_STATE_PREPARED; }
static snd_pcm_uframes_t queued(snd_pcm_t *h)
{
    if (there(h)) {
        h->looked = rx_mono();
        uint64_t n = h->running ? (h->looked - h->t0) * h->rate / 1000000000ull : 0;
        h->done = n < h->written ? n : h->written;
    }
    return h->written - h->done;
}
snd_pcm_sframes_t snd_pcm_avail_update(snd_pcm_t *h)
{
    snd_pcm_uframes_t q = queued(h);
    note(h->dev, "avail\n");
    if (h->running && !q && there(h)) return -EPIPE;
    return (snd_pcm_sframes_t)(h->frames - q);
}
int snd_pcm_htimestamp(snd_pcm_t *h, snd_pcm_uframes_t *av, snd_htimestamp_t *t)
{
    uint64_t at = h->looked;
    note(h->dev, "stamp\n");
    *av = h->frames - (h->written - h->done);
    switch (card[h->dev].stamps) {
    case 0: return -1;
    case 1: *av = *av > 7 ? *av - 7 : 0; at -= 150000; break;   /* a little ago, and it is another position */
    case 2: at -= 20000000; break;                              /* too old */
    case 3: at += 1; break;                                     /* not yet */
    default: at = 0;                                            /* none */
    }
    t->tv_sec = (time_t)(at / 1000000000ull);
    t->tv_nsec = (long)(at % 1000000000ull);
    return 0;
}
int snd_pcm_start(snd_pcm_t *h) { note(h->dev, "start\n"); if (!there(h)) return -ENODEV; h->running = true; h->t0 = rx_mono(); return 0; }
int snd_pcm_drop(snd_pcm_t *h) { note(h->dev, "drop\n"); if (!there(h)) return -ENODEV; h->running = false; h->written = h->done = 0; return 0; }
int snd_pcm_prepare(snd_pcm_t *h) { note(h->dev, "prepare\n"); return there(h) ? step(h->dev) : -ENODEV; }
int snd_pcm_mmap_begin(snd_pcm_t *h, const snd_pcm_channel_area_t **ar, snd_pcm_uframes_t *off, snd_pcm_uframes_t *n)
{
    note(h->dev, "begin\n");   /* not how much: Blood asks for no more than its own buffer holds */
    if (!there(h)) return -ENODEV;
    snd_pcm_uframes_t room = h->frames - queued(h);
    *off = h->written % h->frames;
    if (*n > room) *n = room;
    if (*n > h->frames - *off) *n = h->frames - *off;
    *ar = h->ar;
    return 0;
}
snd_pcm_sframes_t snd_pcm_mmap_commit(snd_pcm_t *h, snd_pcm_uframes_t off, snd_pcm_uframes_t n)
{
    note(h->dev, "commit %lu %lu\n", off, n);
    size_t size = h->width * 2, b = n * size;
    if (card[h->dev].nheard + b <= sizeof card[h->dev].heard) memcpy(card[h->dev].heard + card[h->dev].nheard, h->mem + 8 + off * size, b), card[h->dev].nheard += b;
    h->written += n;
    return (snd_pcm_sframes_t)n;
}

size_t snd_pcm_hw_params_sizeof(void) { return sizeof(snd_pcm_hw_params_t); }
size_t snd_pcm_sw_params_sizeof(void) { return sizeof(snd_pcm_sw_params_t); }
size_t snd_pcm_info_sizeof(void) { return sizeof(snd_pcm_info_t); }
int snd_pcm_hw_params_malloc(snd_pcm_hw_params_t **p) { *p = calloc(1, sizeof **p); return 0; }
int snd_pcm_sw_params_malloc(snd_pcm_sw_params_t **p) { *p = calloc(1, sizeof **p); return 0; }
int snd_pcm_info_malloc(snd_pcm_info_t **p) { *p = calloc(1, sizeof **p); return 0; }
void snd_pcm_hw_params_free(snd_pcm_hw_params_t *p) { free(p); }
void snd_pcm_sw_params_free(snd_pcm_sw_params_t *p) { free(p); }
void snd_pcm_info_free(snd_pcm_info_t *p) { free(p); }

int snd_pcm_hw_params_any(snd_pcm_t *h, snd_pcm_hw_params_t *p) { *p = (snd_pcm_hw_params_t){ .h = h }; note(h->dev, "any\n"); return step(h->dev); }
int snd_pcm_hw_params_set_rate_resample(snd_pcm_t *h, snd_pcm_hw_params_t *p, unsigned v) { (void)p; note(h->dev, "resample %u\n", v); return step(h->dev); }
int snd_pcm_hw_params_set_access(snd_pcm_t *h, snd_pcm_hw_params_t *p, snd_pcm_access_t v) { (void)p; note(h->dev, "access %d\n", v); return step(h->dev); }
int snd_pcm_hw_params_set_channels(snd_pcm_t *h, snd_pcm_hw_params_t *p, unsigned v) { (void)p; note(h->dev, "channels %u\n", v); return step(h->dev); }
static int bit_of(snd_pcm_format_t f)
{
    static const snd_pcm_format_t all[] = { SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S24_3LE, SND_PCM_FORMAT_S24_LE, SND_PCM_FORMAT_S32_LE, SND_PCM_FORMAT_DSD_U32_BE, SND_PCM_FORMAT_DSD_U32_LE };
    for (int i = 0; i < 6; i++) if (all[i] == f) return i;
    return 6;
}
int snd_pcm_hw_params_set_format(snd_pcm_t *h, snd_pcm_hw_params_t *p, snd_pcm_format_t f)
{
    note(h->dev, "format %d\n", f);
    p->width = f == SND_PCM_FORMAT_S16_LE ? 2 : f == SND_PCM_FORMAT_S24_3LE ? 3 : 4;
    return card[h->dev].can >> bit_of(f) & 1 ? step(h->dev) : -EINVAL;
}
int snd_pcm_hw_params_test_rate(snd_pcm_t *h, snd_pcm_hw_params_t *p, unsigned r, int d) { (void)p; note(h->dev, "test %u %d\n", r, d); return card[h->dev].can >> (8 + r / 100 % 41) & 1 ? 0 : -EINVAL; }
int snd_pcm_hw_params_set_rate(snd_pcm_t *h, snd_pcm_hw_params_t *p, unsigned r, int d) { note(h->dev, "rate %u %d\n", r, d); p->rate = r; return step(h->dev); }
int snd_pcm_hw_params_set_period_time_near(snd_pcm_t *h, snd_pcm_hw_params_t *p, unsigned *v, int *d) { (void)p; note(h->dev, "period %u %d\n", *v, !d); *v += 3; return step(h->dev); }
int snd_pcm_hw_params_set_buffer_time_near(snd_pcm_t *h, snd_pcm_hw_params_t *p, unsigned *v, int *d) { note(h->dev, "buffer %u %d\n", *v, !d); p->buffer_us = *v; return step(h->dev); }
int snd_pcm_hw_params(snd_pcm_t *h, snd_pcm_hw_params_t *p)
{
    note(h->dev, "hw\n");
    if (step(h->dev)) return -EINVAL;
    h->rate = p->rate;
    h->width = p->width;
    SAY("card %d opened: %u bytes, %u Hz, %u us\n", h->dev, p->width, p->rate, p->buffer_us);
    h->frames = (uint64_t)p->rate * p->buffer_us / 1000000;
    h->mem = calloc(h->frames * h->width * 2 + 8, 1);
    for (unsigned i = 0; i < 2; i++) h->ar[i] = (snd_pcm_channel_area_t){ h->mem, 64 + i * h->width * 8, h->width * 16 };
    return 0;
}
int snd_pcm_hw_params_get_buffer_size(const snd_pcm_hw_params_t *p, snd_pcm_uframes_t *v) { note(p->h->dev, "size\n"); *v = p->h->frames; return step(p->h->dev); }
int snd_pcm_sw_params_current(snd_pcm_t *h, snd_pcm_sw_params_t *p) { p->h = h; note(h->dev, "sw current\n"); return step(h->dev); }
int snd_pcm_sw_params_get_boundary(const snd_pcm_sw_params_t *p, snd_pcm_uframes_t *v) { note(p->h->dev, "boundary\n"); *v = 1u << 30; return step(p->h->dev); }
int snd_pcm_sw_params_set_start_threshold(snd_pcm_t *h, snd_pcm_sw_params_t *p, snd_pcm_uframes_t v) { (void)p; note(h->dev, "threshold %lu\n", v); return step(h->dev); }
int snd_pcm_sw_params_set_tstamp_mode(snd_pcm_t *h, snd_pcm_sw_params_t *p, snd_pcm_tstamp_t v) { (void)p; note(h->dev, "stamps %d\n", v); return step(h->dev); }
int snd_pcm_sw_params_set_tstamp_type(snd_pcm_t *h, snd_pcm_sw_params_t *p, snd_pcm_tstamp_type_t v) { (void)p; note(h->dev, "clock %d\n", v); return step(h->dev); }
int snd_pcm_sw_params(snd_pcm_t *h, snd_pcm_sw_params_t *p) { (void)p; note(h->dev, "sw\n"); return step(h->dev); }

int snd_pcm_info(snd_pcm_t *h, snd_pcm_info_t *i) { i->dev = h->dev; note(h->dev, "info\n"); return step(h->dev); }
int snd_pcm_info_get_card(const snd_pcm_info_t *i) { return i->dev; }
int snd_card_get_name(int c, char **n) { note(c, "name\n"); if (step(c)) return -EINVAL; *n = strdup("Café DAC"); return 0; }

/* ---- the list of cards: which are there, and which of their devices play, from the bits of `cards` ---- */
#ifdef PRELOAD
static uint64_t cards = 3 | 1 << 24 | 1 << 27;   /* both, and a device that plays on each */
#else
static uint64_t cards;
#endif
struct _snd_ctl { int card; };
struct _snd_ctl_card_info { char id[16], name[80]; };
void c_cards(uint64_t which) { cards = which; }
int snd_card_next(int *c) { while (++*c < 8) if (cards >> *c & 1) return 0; *c = -1; return 0; }
int snd_ctl_open(snd_ctl_t **c, const char *n, int m)
{
    int k = atoi(n + 3);
    if (m || cards >> (8 + k) & 1) return -EBUSY;
    *c = calloc(1, sizeof **c);
    (*c)->card = k;
    return 0;
}
int snd_ctl_close(snd_ctl_t *c) { free(c); return 0; }
size_t snd_ctl_card_info_sizeof(void) { return sizeof(snd_ctl_card_info_t); }
int snd_ctl_card_info_malloc(snd_ctl_card_info_t **p) { *p = calloc(1, sizeof **p); return 0; }
void snd_ctl_card_info_free(snd_ctl_card_info_t *p) { free(p); }
int snd_ctl_card_info(snd_ctl_t *c, snd_ctl_card_info_t *i)
{
    snprintf(i->id, sizeof i->id, "Card%d", c->card * 11);
    snprintf(i->name, sizeof i->name, "Größe \"%d\"", c->card);
    return cards >> (16 + c->card) & 1 ? -1 : 0;
}
const char *snd_ctl_card_info_get_id(const snd_ctl_card_info_t *i) { return i->id; }
const char *snd_ctl_card_info_get_name(const snd_ctl_card_info_t *i) { return i->name; }
int snd_ctl_pcm_next_device(snd_ctl_t *c, int *d) { (void)c; *d = *d < 2 ? *d + 1 : -1; return 0; }
int snd_ctl_pcm_info(snd_ctl_t *c, snd_pcm_info_t *i) { return i->unit == 0 && i->stream == SND_PCM_STREAM_PLAYBACK && cards >> (24 + c->card * 3 + i->dev) & 1 ? 0 : -ENOENT; }
void snd_pcm_info_set_device(snd_pcm_info_t *i, unsigned v) { i->dev = (int)v; }
void snd_pcm_info_set_subdevice(snd_pcm_info_t *i, unsigned v) { i->unit = (int)v; }
void snd_pcm_info_set_stream(snd_pcm_info_t *i, snd_pcm_stream_t v) { i->stream = (int)v; }

#ifndef PRELOAD
/* ---- 2.8.1's alsa_out.c, on hw:0 ---- */
bool usb_held(rx_output *o) { (void)o; return false; }
void c_alsa_new(uint8_t f, uint32_t rate, uint32_t buffer_us)
{
    rx.ndev = 1;
    snprintf(rx.dev[0], sizeof rx.dev[0], "hw:0");
    atomic_store(&rx.buffer_us, buffer_us);
    if (!rx.ring.buf) ring_alloc(&rx.ring);
    ring_reset(&rx.ring, (eta_format)f, rate);
}
void c_alsa_put(uint64_t pos, const uint8_t *s, size_t n, uint32_t frames) { (void)n; ring_put(&rx.ring, pos, s, frames); }
uint32_t c_alsa_caps(uint8_t *o, size_t cap)   /* format and rate, 5 bytes each; then the name */
{
    eta_caps c;
    alsa_sink.caps(&c);
    memset(o, 0, cap);
    for (uint32_t i = 0; i < c.n; i++) { o[i * 5] = c.e[i].format; eta_put32(o + i * 5 + 1, c.e[i].rate); }
    memcpy(o + 400, rx.dac_name, sizeof rx.dac_name);
    return c.n;
}
int c_alsa_open(uint8_t f, uint32_t rate) { return (alsa_sink.open)(0, (eta_format)f, rate); }
void c_alsa_do(uint8_t what, uint32_t frames)
{
    if (what == 0) alsa_sink.start(0);
    else if (what == 1) alsa_sink.stop(0);
    else if (what == 2) (alsa_sink.close)(0);
    else alsa_sink.fill(0, &rx.ring, frames);
}
int64_t c_alsa_delay(uint64_t *at, size_t n) { return alsa_sink.delay(0, n ? at : NULL); }
uint32_t c_alsa_lost(void) { return alsa_lost(0); }
size_t c_alsa_outputs(uint8_t *o, size_t cap, uint32_t max)
{
    rx_output x[16];
    size_t n = 0;
    int k = alsa_outputs(x, (int)max);
    for (int i = 0; i < k; i++) n += (size_t)snprintf((char *)o + n, cap - n, "%s|%s|%d\n", x[i].id, x[i].name, x[i].card);
    return n;
}
#endif
