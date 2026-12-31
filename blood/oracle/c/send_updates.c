/* See updates.h. SPDX-License-Identifier: MIT */
#include "send_updates.h"
#include "send_thread.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    eta_mutex mu;
    updates_rx rx;
    bool running, asked;
    update_run run;
    char to[ETA_UPD_NAME];   /* the system asked for, until the main loop takes it */
} U = { .rx.no = "No receiver is connected." };

void updates_init(void) { eta_mutex_init(&U.mu); }

void updates_receiver(const updates_rx *r, bool running)
{
    eta_lock(&U.mu);
    U.rx = *r;
    U.running = running;
    eta_unlock(&U.mu);
}

bool updates_running(void)
{
    eta_lock(&U.mu);
    bool r = U.running || U.asked || U.to[0];
    eta_unlock(&U.mu);
    return r;
}

bool updates_take(update_run *r, uint64_t now)
{
    eta_lock(&U.mu);
    bool any = U.asked;
    if (any) {
        free(r->file);
        *r = U.run;
        r->began = r->heard = r->moved = now;
        U.asked = false;
        U.running = true;
    }
    eta_unlock(&U.mu);
    return any;
}

bool updates_take_switch(char to[ETA_UPD_NAME])
{
    eta_lock(&U.mu);
    memcpy(to, U.to, ETA_UPD_NAME);
    U.to[0] = 0;
    if (to[0]) U.running = true;
    eta_unlock(&U.mu);
    return to[0];
}

static const char *switch_command(const char *to, const updates_rx *rx)
{
    other_run r = { 0 };
    const char *err = other_start(&r, to, rx->other, rx->epoch, 0);
    if (err) return err;
    eta_lock(&U.mu);
    memcpy(U.to, r.to, sizeof U.to);
    eta_unlock(&U.mu);
    return NULL;
}

void updates_command(const char *cmd, const player_who *who, char *reply, size_t cap)
{
    bool check = !strncmp(cmd, "rx update-check ", 16);
    const char *path = cmd + (check ? 16 : 10), *err = NULL;
    eta_lock(&U.mu);
    updates_rx rx = U.rx;
    bool busy = U.running || U.asked || U.to[0];
    eta_unlock(&U.mu);
    size_t size = 0;
    uint8_t *file = NULL;
    eta_update what;
    if (busy) err = rx.switching ? OTHER_BUSY : "An update is already running.";
    else if (rx.no) err = rx.no;
    else if (!strncmp(cmd, "rx switch ", 10)) err = switch_command(cmd + 10, &rx);
    else file = player_read_file(path, who, 256u << 20, &size, &err);
    if (file && check) {
        err = update_check(file, size, rx.system, rx.version, &what);
        free(file);
    } else if (file) {
        update_run r = { 0 };
        err = update_start(&r, file, size, rx.system, rx.version, rx.dac, rx.epoch, rx.room, 0);
        eta_lock(&U.mu);
        if (!err) { U.run = r; U.asked = true; }   /* the only thread that starts one */
        eta_unlock(&U.mu);
    }
    if (err) snprintf(reply, cap, "{\"ok\":false,\"error\":\"%s\"}", err);
    else if (check) snprintf(reply, cap, "{\"ok\":true,\"system\":\"%s\",\"version\":\"%s\"}", what.system, what.version);
    else snprintf(reply, cap, "{\"ok\":true}");
}
