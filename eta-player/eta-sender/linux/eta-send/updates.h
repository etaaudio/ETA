/* `rx update <file>` and `rx switch <system>` over the status socket: an update file to the receiver (SPEC 7.5), or the other system on its card. SPDX-License-Identifier: MIT
 * The socket's thread reads and checks the file, which takes a second; the main loop gets it ready to send, and
 * mac/Daemon/update.c says what to send when. Left out unless ETA_SEND_UPDATES is defined (main.c is also part of
 * other programs, which don't list its files). */
#ifndef UPDATES_H
#define UPDATES_H

#include "../../mac/Daemon/update.h"
#include "player.h"

typedef struct {
    const char *no;          /* why no update can be sent now, or NULL */
    char system[ETA_UPD_NAME], version[ETA_UPD_VER];   /* the receiver's, from its CAPS; "" = it can't be updated */
    char other[ETA_UPD_NAME];   /* the other system on its card, or "" */
    bool switching;          /* what runs is a switch to that */
    bool dac;
    uint16_t epoch;
    uint32_t room;           /* bytes one message may have */
} updates_rx;

void updates_init(void);
void updates_receiver(const updates_rx *r, bool running);   /* main loop, every now and then: who would get one; running: one is on its way */
bool updates_take(update_run *r, uint64_t now);              /* main loop: one a client asked for, once */
bool updates_take_switch(char to[ETA_UPD_NAME]);              /* the same: the system a client wants started */
bool updates_running(void);
/* The socket's thread. `rx update <path>` starts one; `rx update-check <path>` says which version it is.
 * `rx switch <system>` has the receiver start the other system on its card. */
void updates_command(const char *cmd, const player_who *who, char *reply, size_t cap);

#endif
