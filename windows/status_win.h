/* eta-send's status socket on Windows (docs/status-socket.md). SPDX-License-Identifier: MIT
 *
 * An AF_UNIX socket at %LOCALAPPDATA%\ETA\eta-send.sock: the per-user
 * folder's ACL keeps other users out. A thread serves connections from
 * snapshots the main loop publishes, so a slow client never stalls a cycle;
 * control commands come back to the main loop as a flag. */
#ifndef STATUS_WIN_H
#define STATUS_WIN_H

#include <stdbool.h>
#include <stdint.h>

/* The default socket path (also what eta-tui uses on Windows). */
const char *status_win_path(void);

/* Start serving. Returns 0, or -1 with a message printed (eta-send keeps going). */
int status_win_start(const char *path);

/* Main loop: replace the replies served for `status`, `peers` and `interfaces`. */
void status_win_publish(const char *status, const char *peers, const char *interfaces);

/* Main loop: true once after a client sent `unpair`. */
bool status_win_take_unpair(void);

/* Main loop: a `cycle <us>` / `rx buffer <ms>` a client asked for (validated), once; 0 if none. */
uint32_t status_win_take_cycle(void);
uint32_t status_win_take_rx_buffer(void);

#endif
