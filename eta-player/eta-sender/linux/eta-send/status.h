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
#include "eta_proto.h"   /* ETA_DEVID_LEN */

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
/* `dsd auto|native|dop|pcm`: 0 to 3; -1 when not asked. */
int status_take_dsd(void);
/* `dither auto|on|off`: 0, 1, 2; -1 when not asked. */
int status_take_dither(void);
/* `play feed off|<dB> <Hz> <us>`: crossfeed, checked. false: not asked. */
bool status_take_feed(char *out, size_t cap);
uint32_t status_take_rx_buffer(void);
/* `rx usb <ms|auto>`: the USB block, us, 0 = automatic; -1 when not asked. */
int status_take_rx_block(void);
/* `sender normal|priority|standby`: 0, 1, 2; -1 when not asked. */
int status_take_mode(void);
/* `autoswitch off|on` (SPEC 11.5): 0, 1; -1 when not asked. */
int status_take_autoswitch(void);
/* `rx pair <id>` (revision 1.8): a waiting sender's DEVICE_ID, 32 hex digits; false if none asked. */
bool status_take_rx_pair(char out[2 * ETA_DEVID_LEN + 1]);

/* `ahead off|on` (SPEC 10.4): 0, 1; -1 when not asked. */
int status_take_ahead(void);
/* `interface <name>|auto`: once; false if none asked. */
bool status_take_interface(char *out, size_t cap);
/* Main loop: what was chosen ("auto" or a name) and the interface in use, for `interfaces`. */
void status_interface(const char *mode, const char *name);

/* Main loop: an `rx output <id> ...` a client asked for (revision 1.10: up to 4, space-separated), once; false if none. */
bool status_take_rx_output(char *out, size_t cap);

/* Main loop: a `group <receiver,...>` a client asked for (revision 1.9), once; false if none. */
bool status_take_group(char *out, size_t cap);

#endif
