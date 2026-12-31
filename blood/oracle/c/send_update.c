/* Sends an update file to the paired receiver (SPEC 7.5), or has it start the other system on its card: what to send next, what the answers mean, and when to give up.
 * The control loop (etad: control.c, eta-send: main.c) gives it the time, the answers and each CAPS, and sends what it writes. No I/O and no clock of its own.
 * SPDX-License-Identifier: MIT */
#include "send_update.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define S 1000000000ull

static void fail(update_run *r, const char *why)
{
    r->st = UPD_FAILED;
    snprintf(r->error, sizeof r->error, "%s", why);
    free(r->file);
    r->file = NULL;
}

static const char *reason(int why)
{
    switch (why) {
    case ETA_UPD_EHEADER: case ETA_UPD_ESIGNATURE: return "The receiver refused the file: it is damaged, or not from ETA Audio.";
    case ETA_UPD_EKEY: return "The receiver refused the file: it isn't signed by ETA Audio.";
    case ETA_UPD_ESYSTEM: return "This file is for another system.";
    case ETA_UPD_EBOARD: return "This file is for another board.";
    case ETA_UPD_EOLDER: return "The receiver already has this version or a newer one.";
    case ETA_UPD_ESIZE: return "This update is too large for the receiver's card. Write the card by hand.";
    case ETA_UPD_EDATA: return "The update didn't arrive whole. Nothing was changed; try again.";
    case ETA_UPD_ETRIAL: return "The receiver is still trying its last update. Try again in 3 minutes.";
    case ETA_UPD_EBUSY: return "The receiver is busy: another computer plays to it or updates it. Stop that, then try again.";
    case ETA_UPD_EWRITE: return "The receiver couldn't write its card. The old version stays. The card may be worn out.";
    default: return "The receiver refused the update.";
    }
}

bool update_active(const update_run *r) { return r->st >= UPD_BEGIN && r->st <= UPD_KEEPING; }
int update_percent(const update_run *r) { return r->st < UPD_SENDING ? 0 : r->st > UPD_SENDING ? 100 : (int)((uint64_t)r->place * 100 / r->u.length); }

/* A file for another system: which one to get instead */
static const char *other_system(const char *file, const char *receiver)
{
    if (!strcmp(file, "ode-os") && !strcmp(receiver, "beta-os"))
        return "This is an ODE update. Drop it on a Pi that runs ODE. To put ODE beside βETA OS, use the file ending in -with-ode.update.";
    if (!strcmp(file, "beta-os") && !strcmp(receiver, "ode-os"))
        return "This is a βETA OS update. Drop it on a Pi that runs βETA OS. To update ODE, use the file ode-rpi4-….update or ode-rpi5-….update.";
    return reason(ETA_UPD_ESYSTEM);
}

/* What a file is, and whether it is one for this receiver. NULL, or why not. The signature is the receiver's to check. */
const char *update_check(const uint8_t *file, size_t size, const char *system, const char *running, eta_update *u)
{
    if (size < ETA_UPD_HDR || eta_update_parse(file, ETA_UPD_HDR, u)) return "This isn't an update file.";
    if (!system[0]) return "This receiver can't be updated over the network. Write its card by hand once.";
    int e = eta_update_allowed(u, system, NULL, running, 0);
    if (e == -ETA_UPD_ESYSTEM) return other_system(u->system, system);
    if (e) return reason(-e);
    return eta_update_data(u, file + ETA_UPD_HDR, size - ETA_UPD_HDR) ? "The file is damaged or incomplete. Download it again." : NULL;
}

/* Takes file (malloc'd) in every case. room: bytes one message may have. */
const char *update_start(update_run *r, uint8_t *file, size_t size, const char *system, const char *running, bool dac, uint16_t epoch, uint32_t room, uint64_t now)
{
    eta_update u;
    const char *e = update_active(r) ? "An update is already running." : update_check(file, size, system, running, &u);
    if (e) { free(file); return e; }
    free(r->file);
    memset(r, 0, sizeof *r);
    r->file = file;
    r->u = u;
    r->had_dac = dac;
    r->epoch = epoch;
    uint32_t left = (room > 1302 ? 1302 : room) - ETA_CTRL_HDR - 3 - 6;   /* UPDATE_STEP, UPDATE_PLACE */
    r->piece = left / 257 * 255 + (left % 257 > 2 ? left % 257 - 2 : 0);
    r->st = UPD_BEGIN;
    r->began = r->heard = r->moved = now;
    return NULL;
}

/* The next message, or 0. */
size_t update_next(update_run *r, uint64_t now, uint16_t epoch, uint8_t *b, size_t cap)
{
    if (!update_active(r)) return 0;
    /* a large file on slow Wi-Fi may take long: only an update that stands still is given up */
    if (r->st <= UPD_SENDING && now - r->moved > 60 * S) { fail(r, "The update didn't get any further for a minute. Nothing was changed; try again over a cable."); return 0; }
    if (r->st <= UPD_SENDING && now - r->heard > 10 * S) { fail(r, "The receiver stopped answering. Nothing was changed. Check its power and the network, then try again."); return 0; }
    if (r->st == UPD_WRITING && (now - r->heard > 10 * S || now - r->written > 180 * S)) { r->st = UPD_RESTARTING; r->written = now; }   /* the answer got lost: see what comes back */
    if (r->st >= UPD_RESTARTING && now - r->written > 300 * S) {
        fail(r, r->no_dac ? "The new version found no DAC, so the receiver goes back to the old one by itself."
                          : "The receiver didn't come back in time. It goes back to the old version by itself. If it doesn't show up, switch its power off and on.");
        return 0;
    }
    if (r->st == UPD_RESTARTING || now < r->rest || (r->waiting && now - r->sent < S / 5)) return 0;
    static const uint8_t steps[] = { [UPD_BEGIN] = ETA_UPD_BEGIN, [UPD_SENDING] = ETA_UPD_PIECE, [UPD_WRITING] = ETA_UPD_END, [UPD_KEEPING] = ETA_UPD_KEEP };
    uint8_t p[4];
    eta_ctrl_begin(b, cap, ETA_T_UPDATE, epoch);
    eta_ctrl_add_tlv(b, cap, ETA_TAG_UPDATE_STEP, &steps[r->st], 1);
    if (r->st == UPD_SENDING) {
        uint32_t n = r->u.length - r->place < r->piece ? r->u.length - r->place : r->piece;
        eta_put32(p, r->place);
        eta_ctrl_add_tlv(b, cap, ETA_TAG_UPDATE_PLACE, p, 4);
        for (uint32_t i = 0; i < n; i += 255)
            eta_ctrl_add_tlv(b, cap, ETA_TAG_UPDATE_DATA, r->file + ETA_UPD_HDR + r->place + i, (uint8_t)(n - i < 255 ? n - i : 255));
    } else if (r->st == UPD_KEEPING) {
        char s[ETA_UPD_NAME + ETA_UPD_VER];
        eta_ctrl_add_tlv(b, cap, ETA_TAG_SYSTEM, s, (uint8_t)snprintf(s, sizeof s, "%s %s", r->u.system, r->u.version));
    } else eta_ctrl_add_tlv(b, cap, ETA_TAG_UPDATE_HEADER, r->file, ETA_UPD_HDR);
    r->waiting = true;
    r->sent = now;
    return (size_t)eta_ctrl_finish(b);
}

/* An UPDATE_STATE from the receiver */
void update_answer(update_run *r, const eta_tlv_index *t, uint64_t now)
{
    if (!update_active(r) || r->st == UPD_RESTARTING || !t->v[ETA_TAG_UPDATE_RESULT] || t->n[ETA_TAG_UPDATE_RESULT] != 2) return;
    int state = t->v[ETA_TAG_UPDATE_RESULT][0], why = t->v[ETA_TAG_UPDATE_RESULT][1];
    r->heard = now;
    if (state == ETA_UPD_REFUSED && why == ETA_UPD_EBUSY && r->st == UPD_BEGIN && now - r->began < 15 * S) { r->rest = now + S; return; }   /* our own music is still closing */
    if (state == ETA_UPD_REFUSED && why == ETA_UPD_ENOTBEGUN && r->st != UPD_BEGIN && r->st != UPD_KEEPING && r->again++ < 3) { r->st = UPD_BEGIN; r->waiting = false; return; }
    if (state == ETA_UPD_REFUSED) { fail(r, r->st == UPD_KEEPING ? "The receiver didn't keep the new version. It goes back to the old one by itself." : reason(why)); return; }
    if (r->st == UPD_KEEPING) { if (state == ETA_UPD_KEPT) { r->st = UPD_DONE; free(r->file); r->file = NULL; } return; }
    if (state == ETA_UPD_RECEIVING) {
        if (!t->v[ETA_TAG_UPDATE_PLACE] || t->n[ETA_TAG_UPDATE_PLACE] != 4) return;
        uint32_t at = eta_get32(t->v[ETA_TAG_UPDATE_PLACE]);
        /* the same place again is a late copy of the last answer: only the timer repeats a piece, or every one would go twice from then on */
        if (at > r->u.length || (r->st != UPD_BEGIN && at == r->place)) return;
        r->place = at;
        r->moved = now;
        r->st = at == r->u.length ? UPD_WRITING : UPD_SENDING;
        if (r->st == UPD_WRITING) r->written = now;
        r->waiting = false;
    } else if (r->st == UPD_WRITING && state == ETA_UPD_WRITING) {
        r->rest = now + S / 2;
    } else if (r->st == UPD_WRITING && state == ETA_UPD_WRITTEN) {
        r->st = UPD_RESTARTING;
        r->written = now;
    }
}

/* A CAPS from the receiver: which version runs, does it have a DAC, and which start of it is this (epoch) */
void update_caps(update_run *r, const char *system, const char *version, bool dac, uint16_t epoch)
{
    if (r->st < UPD_WRITING || r->st > UPD_KEEPING || epoch == r->epoch) return;
    if (strcmp(system, r->u.system) || strcmp(version, r->u.version)) {
        fail(r, r->st == UPD_WRITING ? "The receiver restarted before the update was written. The old version runs; try again."
                                     : "The new version didn't work on this receiver, so it went back to the old one.");
        return;
    }
    r->no_dac = r->had_dac && !dac;
    if (r->no_dac) { r->st = UPD_RESTARTING; return; }   /* no "keep": without a DAC it goes back */
    if (r->st != UPD_KEEPING) { r->st = UPD_KEEPING; r->waiting = false; r->rest = 0; }
}

/* ---- the other system on the receiver's card ----
 * To us that is another receiver: it comes up with its own DEVICE_ID and name, or never says a word (ETA may be off on it). */

const char *const other_states[] = { "", "asking", "restarting", "done", "failed" };

static const char *shown(const char *system) { return !strcmp(system, "ode-os") ? "ODE" : !strcmp(system, "beta-os") ? "βETA OS" : system; }

void other_name(const uint8_t *v, size_t n, char out[ETA_UPD_NAME])
{
    out[0] = 0;
    if (!v || !n || n >= ETA_UPD_NAME) return;
    for (size_t i = 0; i < n; i++) if (!((v[i] >= 'a' && v[i] <= 'z') || (v[i] >= '0' && v[i] <= '9') || v[i] == '-')) return;
    memcpy(out, v, n);
    out[n] = 0;
}

bool other_active(const other_run *r) { return r->st == OTHER_ASKING || r->st == OTHER_RESTARTING; }

const char *other_start(other_run *r, const char *to, const char *offered, uint16_t epoch, uint64_t now)
{
    if (other_active(r)) return OTHER_BUSY;
    if (!offered[0] || strcmp(to, offered)) return "The receiver doesn't have that system on its card.";
    *r = (other_run){ .st = OTHER_ASKING, .epoch = epoch, .began = now, .heard = now };
    snprintf(r->to, sizeof r->to, "%s", offered);
    return NULL;
}

void other_fail(other_run *r, const char *to, const char *why)
{
    char name[ETA_UPD_NAME];
    snprintf(name, sizeof name, "%s", to);   /* may be r's own */
    *r = (other_run){ .st = OTHER_FAILED };
    snprintf(r->to, sizeof r->to, "%s", name);
    snprintf(r->error, sizeof r->error, "%s", why);
}

static void restarts(other_run *r, uint64_t now) { r->st = OTHER_RESTARTING; r->began = now; }

/* The next message, or 0. */
size_t other_next(other_run *r, bool playing, uint64_t now, uint16_t epoch, uint8_t *b, size_t cap)
{
    if (!other_active(r)) return 0;
    if (r->st == OTHER_ASKING && now - r->heard > 10 * S) {
        if (!r->ready) { other_fail(r, r->to, "The receiver doesn't answer. Check its power and the network, then try again."); return 0; }
        restarts(r, now);   /* its last answer got lost */
    }
    if (now - r->began > 300 * S) {
        char e[sizeof r->error];
        snprintf(e, sizeof e, "%s doesn't answer. Open its page: if it is there, %s runs. If not, switch the receiver's power off and on.", shown(r->to), shown(r->to));
        other_fail(r, r->to, e);
        return 0;
    }
    if (r->st != OTHER_ASKING || playing || now < r->rest || now - r->sent < S / 5) return 0;
    static const uint8_t step = ETA_UPD_SWITCH;
    eta_ctrl_begin(b, cap, ETA_T_UPDATE, epoch);
    eta_ctrl_add_tlv(b, cap, ETA_TAG_UPDATE_STEP, &step, 1);
    eta_ctrl_add_tlv(b, cap, ETA_TAG_OTHER_SYSTEM, r->to, (uint8_t)strlen(r->to));
    r->sent = now;
    return (size_t)eta_ctrl_finish(b);
}

/* An UPDATE_STATE from the receiver */
void other_answer(other_run *r, const eta_tlv_index *t, uint64_t now)
{
    if (r->st != OTHER_ASKING || !t->v[ETA_TAG_UPDATE_RESULT] || t->n[ETA_TAG_UPDATE_RESULT] != 2) return;
    int state = t->v[ETA_TAG_UPDATE_RESULT][0], why = t->v[ETA_TAG_UPDATE_RESULT][1];
    r->heard = now;
    if (state == ETA_UPD_WRITING) { r->ready = true; r->rest = now + S / 2; }
    else if (state == ETA_UPD_WRITTEN) restarts(r, now);
    else if (state == ETA_UPD_REFUSED && why == ETA_UPD_EBUSY && now - r->began < 15 * S) r->rest = now + S;
    else if (state == ETA_UPD_REFUSED) {
        char e[sizeof r->error];
        switch (why) {
        case ETA_UPD_ESYSTEM: snprintf(e, sizeof e, "%s isn't on the receiver's card any more. Send the update file with it again.", shown(r->to)); break;
        case ETA_UPD_EWRITE: snprintf(e, sizeof e, "The receiver couldn't get %s ready. Switch its power off and on, then try again.", shown(r->to)); break;
        case ETA_UPD_ETRIAL: case ETA_UPD_EBUSY: snprintf(e, sizeof e, "%s", reason(why)); break;
        default: snprintf(e, sizeof e, "The receiver refused to start %s.", shown(r->to));
        }
        other_fail(r, r->to, e);
    }
}

bool other_caps(other_run *r, const uint8_t id[ETA_DEVID_LEN], bool ours, const char *system, uint16_t epoch, uint64_t now)
{
    bool there = !strcmp(system, r->to);
    if (!other_active(r)) return false;
    if (ours) {
        if (epoch == r->epoch) return false;
        if (there) r->st = OTHER_DONE;
        else if (r->st == OTHER_ASKING) r->epoch = epoch;   /* only its network program started again: asking again starts nothing twice */
        else if (system[0]) {
            char e[sizeof r->error];
            snprintf(e, sizeof e, "%s didn't start. %s is running again.", shown(r->to), shown(system));
            other_fail(r, r->to, e);
        }
        return false;
    }
    if (!there) return false;
    for (int i = 0; i < r->nrunning; i++) if (!memcmp(r->running[i], id, ETA_DEVID_LEN)) return false;
    if (now - r->heard < 5 * S) {   /* the one asked restarts 3 s after its last answer, and then has to start: this is another computer */
        if (r->nrunning < (int)(sizeof r->running / sizeof r->running[0])) memcpy(r->running[r->nrunning++], id, ETA_DEVID_LEN);
        return false;
    }
    if (r->st != OTHER_RESTARTING) return false;
    r->st = OTHER_DONE;
    return true;
}
