/* eta-send's file player: the Linux and Windows counterpart of the Mac's `eta play`.
 * SPDX-License-Identifier: MIT
 *
 * eta-tui sends a list of files over the status socket (`play files ...`); a loader thread
 * reads each into RAM (the one playing and the next), opening it as the user who asked, and
 * common/eta_decode.c decodes it. While a track plays, the player is eta-send's source, ahead
 * of the eta device or the Windows driver. Tracks in one format follow each other gaplessly;
 * a change of rate or format re-opens the stream. Commands and the `player` status object are
 * the Mac's (docs/status-socket.md). */
#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "eta_format.h"

/* Who sent a command (Linux: from the socket's peer credentials). Files open as this user. */
typedef struct { bool known; uint32_t uid, gid; } player_who;

void player_init(void);

/* A whole file, malloc'd, opened as the user who asked; NULL and *err, or over `most` bytes (0: any size). */
uint8_t *player_read_file(const char *path, const player_who *who, size_t most, size_t *size, const char **err);

/* Status socket thread: a command starting with "play". Writes a one-line JSON reply. */
void player_command(const char *cmd, const player_who *who, char *reply, size_t cap);

/* Main loop. What to send now: true with the format of the track that is due (native DSD,
 * or DoP after player_dop, or PCM after player_pcm), false when nothing plays (stopped, paused, or still loading). */
bool player_want(eta_phys *phys, uint32_t *rate);

/* Main loop: the DAC lists no native DSD at this rate: send this track (and following DSD
 * tracks at the same rate) as DoP. */
void player_dop(void);
/* The same with PCM in this format (eta_dsd_way chose it). false: it can't be made into that. */
bool player_pcm(eta_phys phys, uint32_t rate, bool dither);
/* The track due is a lossy song, and nobody has said yet at which rate those go: its rate, else 0. */
uint32_t player_lossy(void);
/* The answer (eta_up_rate chose it): this track, and following lossy ones at `rate`, go at `to`, a multiple of it or the same. */
void player_up(uint32_t rate, uint32_t to, bool dither);
/* The track due is DSD that goes as DoP or PCM, or a lossy song at a multiple of its rate, for a DAC that is gone: load it anew, at the same place. false: it isn't. */
bool player_dsd_anew(void);
/* The DSD setting or the DAC changed: forget how the following tracks were to go, lossy ones too. */
void player_dsd_changed(void);

/* Main loop: the DAC takes no form of this track: skip it, saying why. */
void player_unplayable(const char *why);

/* Main loop: up to `frames` frames in player_want's format. Fewer at the end of the queue, or
 * where the next track has another format (player_want then says which) or isn't loaded yet. */
uint32_t player_read(uint8_t *out, uint32_t frames);

/* Main loop: the `player` object for the status reply ("null" when nothing is queued). */
void player_json(char *out, size_t cap);

/* Main loop: true when the player was told to start (a new `play files`), once. Starting
 * playback is new audio: it takes the receiver from another sender (SPEC 1.7). */
bool player_take_started(void);
/* Main loop: true when the user pressed play since the last call: start, resume, next or previous, but not a seek.
 * That ends standby. */
bool player_take_pressed(void);

/* Songs sent ahead (SPEC 10.4), main loop. player_read then runs minutes ahead of the DAC; what `player_json` shows and
 * the commands mean is what the DAC plays, which player_songs_heard says (frames of the stream; unsure: the receiver
 * hasn't answered for a while). */
void player_songs_begin(eta_phys phys, uint32_t rate);   /* a stream of them in this format starts with the track due */
void player_songs_heard(uint64_t frame, bool unsure);
bool player_songs_stop(void);   /* paused, stopped, or gone elsewhere: close it */
bool player_songs_jump(void);   /* gone elsewhere: no need to know where the DAC stops */
void player_songs_over(uint64_t frame);   /* it is closed, and the DAC stopped here: go on from there */

#endif
