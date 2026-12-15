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

/* Status socket thread: a command starting with "play". Writes a one-line JSON reply. */
void player_command(const char *cmd, const player_who *who, char *reply, size_t cap);

/* Main loop. What to send now: true with the format of the track that is due (native DSD,
 * or DoP after player_dop), false when nothing plays (stopped, paused, or still loading). */
bool player_want(eta_phys *phys, uint32_t *rate);

/* Main loop: the DAC lists no native DSD at this rate: send this track (and following DSD
 * tracks at the same rate) as DoP. */
void player_dop(void);
/* The DSD setting changed: forget the DoP choice auto made for the following tracks. */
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

#endif
