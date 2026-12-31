/* The receiver's tests and the sender's each have a made-up libasound, and one program holds both. Six calls are in both: they go to the
 * sender's cards once its test has said so, else to the receiver's. Built in place of rx_pretend_alsa.c.
 * SPDX-License-Identifier: MIT */
#define snd_ctl_open rx_snd_ctl_open
#define snd_ctl_close rx_snd_ctl_close
#define snd_pcm_open rx_snd_pcm_open
#define snd_pcm_close rx_snd_pcm_close
#define snd_pcm_prepare rx_snd_pcm_prepare
#define snd_pcm_start rx_snd_pcm_start
#include "rx_pretend_alsa.c"
#undef snd_ctl_open
#undef snd_ctl_close
#undef snd_pcm_open
#undef snd_pcm_close
#undef snd_pcm_prepare
#undef snd_pcm_start

extern bool s_a_on;
int s_snd_ctl_open(snd_ctl_t **, const char *, int), s_snd_ctl_close(snd_ctl_t *);
int s_snd_pcm_open(snd_pcm_t **, const char *, snd_pcm_stream_t, int), s_snd_pcm_close(snd_pcm_t *);
int s_snd_pcm_prepare(snd_pcm_t *), s_snd_pcm_start(snd_pcm_t *);

int snd_ctl_open(snd_ctl_t **c, const char *name, int mode) { return (s_a_on ? s_snd_ctl_open : rx_snd_ctl_open)(c, name, mode); }
int snd_ctl_close(snd_ctl_t *c) { return (s_a_on ? s_snd_ctl_close : rx_snd_ctl_close)(c); }
int snd_pcm_open(snd_pcm_t **p, const char *name, snd_pcm_stream_t s, int mode) { return (s_a_on ? s_snd_pcm_open : rx_snd_pcm_open)(p, name, s, mode); }
int snd_pcm_close(snd_pcm_t *p) { return (s_a_on ? s_snd_pcm_close : rx_snd_pcm_close)(p); }
int snd_pcm_prepare(snd_pcm_t *p) { return (s_a_on ? s_snd_pcm_prepare : rx_snd_pcm_prepare)(p); }
int snd_pcm_start(snd_pcm_t *p) { return (s_a_on ? s_snd_pcm_start : rx_snd_pcm_start)(p); }
