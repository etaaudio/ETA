/* Playing on this Mac's own outputs (Output.c). SPDX-License-Identifier: MIT */
#ifndef OUTPUT_H
#define OUTPUT_H
/* The second process, `ETA Player --play-here <the device's UID>`: a line with a command comes in, a line with the answer goes out. Ends with its input. */
int out_process(const char *_Nonnull uid);
#include <stdbool.h>
bool out_filter_there(int said);   /* for the window: whether the ETA Filter add-on is installed (eta_filter_there) */
#endif
