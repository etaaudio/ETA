/* etad's seen-receivers list and the `peers` reply, no root and no BPF. SPDX-License-Identifier: MIT
 * Build: make -C mac test-etad */
#include "etad.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define S 1000000000ull

static void mac(uint8_t m[6], uint8_t last) { uint8_t b[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, last }; memcpy(m, b, 6); }

static void bookkeeping(void)
{
    peer_list l = { 0 };
    uint8_t a[6], b[6];
    mac(a, 0x3e);
    mac(b, 0x3f);
    peers_note(&l, a, NULL, PEER_AVAILABLE, "eta-rx", "Eitr 2", 1, 10 * S);
    assert(l.n == 1 && !strcmp(l.e[0].id, "52:54:00:12:34:3e") && l.e[0].ifi == 1);
    peers_note(&l, b, NULL, PEER_REFUSED, NULL, NULL, 2, 11 * S);
    assert(l.n == 2 && !memcmp(l.e[0].mac, b, 6) && l.e[0].name[0] == 0);   /* newest first; no name from NOT_PAIRED */
    /* update: moves to the front, keeps the name when the new message has none, takes the new status */
    peers_note(&l, a, NULL, PEER_REFUSED, NULL, NULL, 3, 12 * S);
    assert(l.n == 2 && !memcmp(l.e[0].mac, a, 6) && !strcmp(l.e[0].name, "eta-rx") && !strcmp(l.e[0].detail, "Eitr 2"));
    assert(l.e[0].status == PEER_REFUSED && l.e[0].ifi == 3 && !memcmp(l.e[1].mac, b, 6));
    assert(peers_find(&l, "52:54:00:12:34:3f") == &l.e[1] && !peers_find(&l, "00:00:00:00:00:00"));
    /* age-out: b (11 s) goes at 71.5 s, a (12 s) stays */
    peers_age(&l, 71500000000ull);
    assert(l.n == 1 && !memcmp(l.e[0].mac, a, 6));
    peers_age(&l, 73 * S);
    assert(l.n == 0);
    /* cap: 20 devices keep the newest 16 */
    for (int i = 0; i < 20; i++) {
        uint8_t m[6];
        mac(m, (uint8_t)i);
        peers_note(&l, m, NULL, PEER_AVAILABLE, "r", "", 0, (100 + (uint64_t)i) * S);
    }
    assert(l.n == PEERS_MAX && l.e[0].mac[5] == 19 && l.e[PEERS_MAX - 1].mac[5] == 4);
    for (int i = 1; i < l.n; i++) assert(l.e[i - 1].last_ns >= l.e[i].last_ns);
    printf("ok   seen list: insert, update, newest first, age-out at 60 s, cap of 16\n");
}

static void reply(void)
{
    peer_list l = { 0 };
    uint8_t a[6], b[6];
    mac(a, 0x3f);
    mac(b, 0x01);
    char *j = json_peers(&l, NULL, NULL, 5 * S);
    pair_rec pr = { .paired = true };
    memcpy(pr.mac, a, 6);
    assert(j && !strcmp(j, "{\"ok\":true,\"paired\":null,\"seen\":[]}\n"));
    free(j);
    peers_note(&l, b, NULL, PEER_PAIRED, "old \"peer\"\n", "", 0, 1 * S);   /* was paired; no longer */
    peers_note(&l, a, NULL, PEER_AVAILABLE, "eta-rx", "Caf\xc3\xa9 DAC", 1, 4 * S);
    j = json_peers(&l, &pr, "eta-rx", 5 * S);
    assert(j);
    static const char head[] = "{\"ok\":true,\"paired\":{\"id\":\"52:54:00:12:34:3f\",\"mac\":\"52:54:00:12:34:3f\",\"name\":\"eta-rx\"},\"seen\":[";
    assert(!strncmp(j, head, sizeof head - 1));
    /* the current peer reads "paired" whatever was stored; the former one becomes "available"; network names are ASCII */
    assert(strstr(j, "{\"id\":\"52:54:00:12:34:3f\",\"mac\":\"52:54:00:12:34:3f\",\"name\":\"eta-rx\",\"detail\":\"Caf?? DAC\","
                     "\"status\":\"paired\",\"last_seen_s\":1.0}"));
    assert(strstr(j, "\"name\":\"old \\\"peer\\\"\\u000a\",\"detail\":\"\",\"status\":\"available\",\"last_seen_s\":4.0}"));
    assert(strstr(j, "\"seen\":[{\"id\":\"52:54:00:12:34:3f\""));   /* newest first */
    assert(j[strlen(j) - 1] == '\n' && !strchr(j, '\t'));
    free(j);
    printf("ok   peers reply shape, relative status, escaping\n");
}

/* SPEC 11.1: with DEVICE_ID the id is its hex, one entry per device whatever its MAC;
 * DNS-SD-only receivers list as "discovered" with no MAC. */
static void device_ids(void)
{
    peer_list l = { 0 };
    uint8_t a[6], b[6], z[6] = { 0 }, id[16], other[16];
    mac(a, 0x3e);
    mac(b, 0x50);
    for (int i = 0; i < 16; i++) { id[i] = (uint8_t)(0xa0 + i); other[i] = (uint8_t)i; }
    peers_note(&l, a, id, PEER_AVAILABLE, "eta-rx", "DAC", 0, 1 * S);
    assert(l.n == 1 && !strcmp(l.e[0].id, "a0a1a2a3a4a5a6a7a8a9aaabacadaeaf"));
    /* the same receiver answering on another interface, from another MAC: one entry, moved */
    peers_note(&l, b, id, PEER_AVAILABLE, "eta-rx", "DAC", 2, 2 * S);
    assert(l.n == 1 && !memcmp(l.e[0].mac, b, 6) && l.e[0].ifi == 2);
    /* NOT_PAIRED carries no ID: matched by its MAC, keeps the ID */
    peers_note(&l, b, NULL, PEER_REFUSED, NULL, NULL, 2, 3 * S);
    assert(l.n == 1 && l.e[0].has_id && l.e[0].status == PEER_REFUSED && !strcmp(l.e[0].name, "eta-rx"));
    /* a different ID from a MAC we know is a different device */
    peers_note(&l, b, other, PEER_AVAILABLE, "x", "", 2, 4 * S);
    assert(l.n == 2);
    /* a revision 1.2 receiver (no ID) whose MAC later sends an ID: one entry, now keyed by ID */
    peer_list m = { 0 };
    peers_note(&m, a, NULL, PEER_AVAILABLE, "old", "", 0, 1 * S);
    peers_note(&m, a, id, PEER_AVAILABLE, "old", "", 0, 2 * S);
    assert(m.n == 1 && m.e[0].has_id && !strcmp(m.e[0].id, "a0a1a2a3a4a5a6a7a8a9aaabacadaeaf"));
    /* announced only: no MAC; two announcements with no MAC never merge by MAC */
    peer_list d = { 0 };
    peers_note(&d, z, id, PEER_DISCOVERED, "Studio", "", 1, 1 * S);
    peers_note(&d, z, other, PEER_DISCOVERED, "Kitchen", "", 1, 1 * S);
    assert(d.n == 2);
    pair_rec pr = { .paired = true, .has_id = true };
    memcpy(pr.mac, a, 6);   /* stale MAC: the ID decides */
    memcpy(pr.id, id, 16);
    char *j = json_peers(&d, &pr, "Studio", 2 * S);
    assert(j);
    assert(strstr(j, "\"paired\":{\"id\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\",\"mac\":\"52:54:00:12:34:3e\",\"name\":\"Studio\"}"));
    assert(strstr(j, "{\"id\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\",\"mac\":\"\",\"name\":\"Studio\",\"detail\":\"\",\"status\":\"paired\""));
    assert(strstr(j, "{\"id\":\"000102030405060708090a0b0c0d0e0f\",\"mac\":\"\",\"name\":\"Kitchen\",\"detail\":\"\",\"status\":\"discovered\""));
    free(j);
    printf("ok   DEVICE_ID: hex id, one entry per device across MACs, discovered entries\n");
}

int main(void)
{
    bookkeeping();
    reply();
    device_ids();
    printf("all passed\n");
    return 0;
}
