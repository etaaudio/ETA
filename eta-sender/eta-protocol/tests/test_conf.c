/* Design item 58 (config part). SPDX-License-Identifier: MIT
 * Build: see tests/run.sh */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE   /* mkdtemp on macOS */
#include "eta_conf.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char dir[256];

static const char *file(const char *name, const char *text)
{
    static char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (text) { FILE *f = fopen(path, "w"); assert(f); fputs(text, f); fclose(f); }
    return path;
}

static void parsing(void)
{
    eta_conf_kv kv[] = {
        { "interface", "", NULL }, { "name", "", "box" }, { "mode", "", "busy" },
        { "poll_cpu", "", "3" }, { "sim_ppm", "", "0" },
    };
    const char *p = file("a.conf",
        "# receiver\n"
        "\n"
        "  interface =  eth1  \r\n"
        "name=Living room DAC\n"
        "mode = sleep\n"
        "mode = busy # not a comment: '#' only starts a line comment\n"
        "colour = blue\n"
        "this line has no equals\n"
        "sim_ppm =\n"
        "poll_cpu = 2");                 /* no trailing newline */
    assert(eta_conf_load(p, kv, 5) == 0);
    assert(!strcmp(kv[0].value, "eth1"));
    assert(!strcmp(kv[1].value, "Living room DAC"));
    assert(!strcmp(kv[2].value, "busy # not a comment: '#' only starts a line comment"));
    assert(!strcmp(kv[3].value, "2"));
    assert(!strcmp(kv[4].value, ""));    /* present but empty overrides the default */

    /* defaults when the key is missing, -ENOENT when the file is */
    p = file("b.conf", "interface = eth0\n");
    assert(eta_conf_load(p, kv, 5) == 0);
    assert(!strcmp(kv[1].value, "box") && !strcmp(kv[3].value, "3"));
    assert(eta_conf_load(file("missing.conf", NULL), kv, 5) == -ENOENT);
    assert(!strcmp(kv[2].value, "busy"));  /* defaults applied even then */

    /* a value that doesn't fit is an error, not a silent truncation */
    char big[300] = "interface = ";
    memset(big + strlen(big), 'x', 200);
    strcat(big, "\nname = ok\n");
    assert(eta_conf_load(file("c.conf", big), kv, 5) == -EINVAL);
    assert(!strcmp(kv[0].value, "") && !strcmp(kv[1].value, "ok"));

    /* an over-long line is skipped without eating the next one */
    char huge[1200] = "# ";
    memset(huge + 2, 'y', 1000);
    strcat(huge, "\nname = after\n");
    assert(eta_conf_load(file("d.conf", huge), kv, 5) == 0 && !strcmp(kv[1].value, "after"));
}

static void state(void)
{
    const char *p = file("peer", NULL);
    char buf[64];
    assert(eta_state_load(p, buf, sizeof buf) == -ENOENT);
    assert(eta_state_save(p, "\x00\x11\x22\x33\x44\x55", 6) == 0);
    assert(eta_state_load(p, buf, sizeof buf) == 6 && !memcmp(buf, "\x00\x11\x22\x33\x44\x55", 6));
    assert(eta_state_save(p, "new", 3) == 0);
    assert(eta_state_load(p, buf, sizeof buf) == 3 && !memcmp(buf, "new", 3));
    char tmp[600];
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    assert(access(tmp, F_OK) != 0);       /* no temporary left behind */
    /* failure leaves nothing half-written */
    char bad[600];
    snprintf(bad, sizeof bad, "%s/no-such-dir/peer", dir);
    assert(eta_state_save(bad, "x", 1) == -ENOENT);
    assert(eta_state_load(p, buf, sizeof buf) == 3);
    assert(chdir(dir) == 0);
    assert(eta_state_save("bare", "x", 1) == 0);   /* bare file name: directory is "." */
}

int main(void)
{
    const char *t = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s/eta-conf-XXXXXX", t ? t : "/tmp");
    assert(mkdtemp(dir));
    parsing();
    printf("ok   config parsing, defaults, errors\n");
    state();
    printf("ok   atomic state save and load\n");
    unsigned char id1[16], id2[16], zero[16] = { 0 };
    char idp[300];
    snprintf(idp, sizeof idp, "%s/device_id", dir);
    assert(eta_device_id(idp, id1) == 0 && memcmp(id1, zero, 16));
    assert(eta_device_id(idp, id2) == 0 && !memcmp(id1, id2, 16));   /* made once, then the same every time */
    printf("ok   device id made once and kept\nall passed\n");
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    return system(cmd) ? 1 : 0;
}
