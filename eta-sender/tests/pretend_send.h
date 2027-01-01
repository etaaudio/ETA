/* A pretend eta-send with a receiver, for the ETA tab (test_proppage.c, tab_check.c): it takes and refuses settings as
 * linux/eta-send's main.c and status.c do. SPDX-License-Identifier: MIT */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static volatile unsigned cycle = 500, buffer = 5000;             /* us */
static unsigned want_cycle, want_buffer, on_its_way, sets, ms_gone;   /* asked for on the socket; at the receiver; how many SETs; the time */
static volatile bool paired = true, lost, refuses;               /* lost: the receiver never gets the SET; refuses: it answers with an error */
static char err[100], told[300];                                 /* told: `status`, as published last */

static void publish(void)
{
    snprintf(told, sizeof told, "{\"ok\":true,\"state\":\"READY\",\"paired\":%s,\"receiver\":\"Attic\",\"dac\":\"DAC\",\"rate\":48000,\"cycle_setting_us\":%u,\"buffer_ms\":%g,\"buffer_min_ms\":2%s%s%s}\n",
             paired ? "true" : "false", cycle, paired ? buffer / 1000.0 : 50, err[0] ? ",\"last_error\":\"" : "", err, err[0] ? "\"" : "");
}

static void a_ms(void)   /* of its main loop */
{
    if (++ms_gone % 20 == 0 && on_its_way) {   /* the receiver's answer */
        if (refuses) snprintf(err, sizeof err, "receiver refused the setting: buffer_ms is fixed");
        else buffer = on_its_way;
        on_its_way = 0;
    }
    if (ms_gone % 200 == 0) publish();
    if (want_cycle) {   /* the cycle first, whichever was asked for first */
        if (want_cycle * 2 > buffer) snprintf(err, sizeof err, "cycle: the %g ms buffer needs half that or less", buffer / 1000.0);
        else { cycle = want_cycle; err[0] = 0; }
    }
    if (want_buffer) {
        if (want_buffer < 2 * cycle) snprintf(err, sizeof err, "rx buffer: %g ms needs a send cycle of half that or less", want_buffer / 1000.0);
        else { if (!lost) on_its_way = want_buffer; err[0] = 0; sets++; }
    }
    want_cycle = want_buffer = 0;
}

static const char *answer(const char *line)   /* of its socket */
{
    double ms;
    if (!strcmp(line, "status\n")) return told;
    if (sscanf(line, "rx buffer %lf\n", &ms) == 1) want_buffer = (unsigned)(ms * 1000 + 0.5);
    else if (sscanf(line, "cycle %u\n", &want_cycle) != 1) return "{\"ok\":false,\"error\":\"unknown command\"}\n";
    return "{\"ok\":true}\n";
}
