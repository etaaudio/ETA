/* eta-send's status socket (docs/status-socket.md), Linux and Windows. SPDX-License-Identifier: MIT
 *
 * An AF_UNIX socket. Windows: %LOCALAPPDATA%\ETA\eta-send.sock, the per-user folder's ACL keeps
 * other users out. Linux: /run/eta-send/eta-send.sock for the service (group eta, like eta-rx's),
 * or $XDG_RUNTIME_DIR/eta-send.sock when run as a user. A thread serves connections from snapshots
 * the main loop publishes, so a slow client never stalls a cycle; control commands come back to
 * the main loop as flags, and `play ...` goes to the player with the client's identity. */
#ifndef STATUS_H
#define STATUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The default socket path (also what eta-tui uses). */
const char *status_default_path(void);

/* Start serving. Returns 0, or -1 with a message printed (eta-send keeps going). */
int status_start(const char *path);

/* Main loop: replace the replies served for `status`, `peers` and `interfaces`. */
void status_publish(const char *status, const char *peers, const char *interfaces);

/* Main loop: true once after a client sent `unpair`. */
bool status_take_unpair(void);

/* Main loop: a `cycle <us>` / `rx buffer <ms>` a client asked for (validated), once; 0 if none. */
uint32_t status_take_cycle(void);
uint32_t status_take_rx_buffer(void);

/* Main loop: an `rx output <id> ...` a client asked for (revision 1.10: up to 4, space-separated), once; false if none. */
bool status_take_rx_output(char *out, size_t cap);

/* Main loop: a `group <receiver,...>` a client asked for (revision 1.9), once; false if none. */
bool status_take_group(char *out, size_t cap);

#endif
