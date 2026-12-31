/* Sends an update file to a receiver (SPEC 7.5), or has it start the other system on its card: update.c, for etad and for eta-send. SPDX-License-Identifier: MIT */
#ifndef ETA_UPDATE_RUN_H
#define ETA_UPDATE_RUN_H

#include "eta_proto.h"
#include "eta_update.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { UPD_NONE, UPD_BEGIN, UPD_SENDING, UPD_WRITING, UPD_RESTARTING, UPD_KEEPING, UPD_DONE, UPD_FAILED };
typedef struct {
    int st;
    uint8_t *file;            /* the whole file, malloc'd, while it runs */
    eta_update u;
    bool had_dac, no_dac;     /* before; and now, on the new version */
    uint16_t epoch;           /* the receiver's before the update: another one is a new start */
    uint32_t place, piece;
    bool waiting;
    int again;
    uint64_t began, heard, moved, sent, rest, written;   /* moved: the last time the receiver took a new piece */
    char error[160];
} update_run;
bool update_active(const update_run *r);
int update_percent(const update_run *r);
const char *update_check(const uint8_t *file, size_t size, const char *system, const char *running, eta_update *u);
const char *update_start(update_run *r, uint8_t *file, size_t size, const char *system, const char *running, bool dac, uint16_t epoch, uint32_t room, uint64_t now);
size_t update_next(update_run *r, uint64_t now, uint16_t epoch, uint8_t *b, size_t cap);
void update_answer(update_run *r, const eta_tlv_index *t, uint64_t now);
void update_caps(update_run *r, const char *system, const char *version, bool dac, uint16_t epoch);

/* ---- the other system on the receiver's card (βETA OS's eta-update/update.md) ---- */
#define OTHER_BUSY "The receiver is already starting its other system."

enum { OTHER_NONE, OTHER_ASKING, OTHER_RESTARTING, OTHER_DONE, OTHER_FAILED };
extern const char *const other_states[];   /* as the status says them */
typedef struct {
    int st;
    char to[ETA_UPD_NAME];
    uint16_t epoch;                      /* the receiver's when it was asked: another one is a new start */
    bool ready;                          /* it said it gets ready: silence means that it restarts */
    uint64_t began, heard, sent, rest;   /* began: this state */
    uint8_t running[16][ETA_DEVID_LEN];  /* receivers that ran that system before the restart: none of them is the one asked */
    int nrunning;
    char error[160];
} other_run;
void other_name(const uint8_t *v, size_t n, char out[ETA_UPD_NAME]);   /* OTHER_SYSTEM in CAPS (v NULL: not there), or "" if it is no name */
bool other_active(const other_run *r);
const char *other_start(other_run *r, const char *to, const char *offered, uint16_t epoch, uint64_t now);   /* NULL, or why not */
void other_fail(other_run *r, const char *to, const char *why);
size_t other_next(other_run *r, bool playing, uint64_t now, uint16_t epoch, uint8_t *b, size_t cap);   /* playing: our own stream isn't closed yet */
void other_answer(other_run *r, const eta_tlv_index *t, uint64_t now);
/* A CAPS from any receiver. ours: the one that was asked. True: it is the one asked, which now runs the other system with a DEVICE_ID of its own. */
bool other_caps(other_run *r, const uint8_t id[ETA_DEVID_LEN], bool ours, const char *system, uint16_t epoch, uint64_t now);

#endif
