/* A pretend sound device for eta-send --driver, in place of source_aloop.c. SPDX-License-Identifier: MIT
 * The file named by STUB_DRV holds "<rate> <1 if an app plays>", read again at each look. */
#include "../windows/source_drv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int drv_open(void) { return 0; }

drv_format drv_get_format(void)
{
    static drv_format f = { .rate = 48000, .phys = ETA_PHYS_S32, .known = true };
    FILE *h = fopen(getenv("STUB_DRV"), "r");
    unsigned rate, on;
    if (h && fscanf(h, "%u %u", &rate, &on) == 2) { f.rate = rate; f.running = on; }
    if (h) fclose(h);
    return f;
}

eta_shape *drv_shape;
void drv_read(eta_format w, uint8_t *out, uint32_t frames, uint32_t owed) { (void)owed; memset(out, 0x11, (size_t)frames * eta_bytes_per_frame(w)); }
void drv_set_ppb(int64_t ppb) { (void)ppb; }
drv_stats drv_get_stats(void) { return (drv_stats){ 0 }; }
