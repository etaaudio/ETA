/* etad interface enumeration and JSON builders, no root and no BPF. SPDX-License-Identifier: MIT
 * Build: make -C mac test-etad */
#include "etad.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void escaping(void)
{
    char o[64];
    assert(json_str(o, sizeof o, "plain", false) == 7 && !strcmp(o, "\"plain\""));
    assert(json_str(o, sizeof o, "a\"b\\c", false) > 0 && !strcmp(o, "\"a\\\"b\\\\c\""));
    assert(json_str(o, sizeof o, "tab\there\n", false) > 0 && !strcmp(o, "\"tab\\u0009here\\u000a\""));
    assert(json_str(o, sizeof o, "Caf\xc3\xa9", false) > 0 && !strcmp(o, "\"Caf??\""));        /* network: ASCII only */
    assert(json_str(o, sizeof o, "Caf\xc3\xa9", true) > 0 && !strcmp(o, "\"Caf\xc3\xa9\""));    /* macOS label: UTF-8 kept */
    assert(json_str(o, 6, "toolong", false) == -1);                                            /* never truncates silently */
    printf("ok   JSON string escaping\n");
}

static void interfaces_json(void)
{
    iface_info f[2] = {
        { "en14", "USB 10/100/1000 LAN", false, true, 1500 },
        { "en0", "Wi-\"Fi\"\n", true, false, 1500 },
    };
    char *j = json_interfaces(f, 2, "auto", 0);
    assert(j);
    assert(!strncmp(j, "{\"ok\":true,\"mode\":\"auto\",\"interfaces\":[", 39));
    assert(strstr(j, "{\"name\":\"en14\",\"kind\":\"ethernet\",\"label\":\"USB 10/100/1000 LAN\",\"mtu\":1500,\"link\":true,\"selected\":true}"));
    assert(strstr(j, "{\"name\":\"en0\",\"kind\":\"wifi\",\"label\":\"Wi-\\\"Fi\\\"\\u000a\",\"mtu\":1500,\"link\":false,\"selected\":false}"));
    assert(j[strlen(j) - 1] == '\n' && !strchr(j, '\t'));
    free(j);
    j = json_interfaces(f, 0, "en0", -1);
    assert(j && !strcmp(j, "{\"ok\":true,\"mode\":\"en0\",\"interfaces\":[]}\n"));
    free(j);
    printf("ok   interfaces reply shape\n");
}

/* This Mac: whatever en* exist. Prints them, checks the invariants. */
static void scan(void)
{
    iface_info f[ETAD_MAX_IF];
    int n = iface_scan(f, ETAD_MAX_IF), wifi = 0;
    for (int i = 0; i < n; i++) {
        printf("     %-6s %-8s link %-4s mtu %-5u \"%s\"\n", f[i].name, f[i].wifi ? "wifi" : "ethernet", f[i].link ? "up" : "down",
               f[i].mtu, f[i].label);
        assert(!strncmp(f[i].name, "en", 2) && f[i].label[0] && f[i].mtu >= 576);
        bool link;
        uint32_t mtu;
        iface_refresh(f[i].name, &link, &mtu);
        assert(link == f[i].link && mtu == f[i].mtu);
        wifi += f[i].wifi;
    }
    assert(wifi <= 1 || n > 1);
    char *j = json_interfaces(f, n, "auto", -1);
    assert(j);
    free(j);
    printf("ok   scanned %d interface(s), %d Wi-Fi\n", n, wifi);
}

int main(void)
{
    escaping();
    interfaces_json();
    scan();
    printf("all passed\n");
    return 0;
}
