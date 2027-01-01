/* etad pairing by DEVICE_ID, moving, paths and failover choices (SPEC 11.1, 11.2),
 * no root and no BPF. SPDX-License-Identifier: MIT
 * Build: make -C mac test-etad */
#include "etad.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t MAC_A[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x3e };   /* the receiver's eth0 */
static const uint8_t MAC_B[6] = { 0x00, 0xe0, 0x4c, 0x68, 0x01, 0x02 };   /* its USB adapter */
static uint8_t ID[16], OTHER[16];

static void pair_file(void)
{
    /* revision 1.2 file: just the MAC; paired by address, no ID, interface unknown */
    pair_rec p;
    assert(pair_decode(MAC_A, 6, &p) && p.paired && !p.has_id && !memcmp(p.mac, MAC_A, 6) && !p.ifname[0]);
    /* revision 1.3: round trip, and the MAC stays first so an older etad still reads it */
    pair_rec w = { .paired = true, .has_id = true, .binding = BIND_RAW };
    memcpy(w.mac, MAC_B, 6);
    memcpy(w.id, ID, 16);
    strcpy(w.ifname, "en14");
    uint8_t b[PAIR_FILE_LEN + 1];
    assert(pair_encode(&w, b) == PAIR_FILE_LEN && !memcmp(b, MAC_B, 6));
    assert(pair_decode(b, PAIR_FILE_LEN, &p) && p.paired && p.has_id && !memcmp(p.id, ID, 16) && !strcmp(p.ifname, "en14"));
    assert(!memcmp(p.mac, MAC_B, 6) && p.binding == BIND_RAW);
    /* a long interface name is cut, never unterminated */
    strcpy(w.ifname, "en123456789012x");
    pair_encode(&w, b);
    assert(pair_decode(b, PAIR_FILE_LEN, &p) && strlen(p.ifname) == 15);
    /* garbage and truncation are refused */
    assert(!pair_decode(b, 7, &p) && !pair_decode(b, PAIR_FILE_LEN - 1, &p));
    b[6] = 3;
    assert(!pair_decode(b, PAIR_FILE_LEN, &p));
    printf("ok   pair file: revision 1.2 MAC-only read, 1.3 round trip, MAC first, bad files refused\n");
}

static void move_by_id(void)
{
    pair_rec p = { .paired = true, .has_id = true };
    memcpy(p.mac, MAC_A, 6);
    memcpy(p.id, ID, 16);
    strcpy(p.ifname, "en14");
    assert(pair_match(&p, MAC_A, "en14", ID) == PM_PEER);
    assert(pair_match(&p, MAC_B, "en14", ID) == PM_MOVE);      /* new adapter at the receiver */
    assert(pair_match(&p, MAC_A, "en5", ID) == PM_MOVE);       /* this Mac reached it on another interface */
    assert(pair_match(&p, MAC_B, "en5", ID) == PM_MOVE);       /* both: failover to its other port */
    assert(pair_match(&p, MAC_A, "en14", OTHER) == PM_STRANGER);   /* someone else, even at the old address */
    assert(pair_match(&p, MAC_B, "en5", OTHER) == PM_STRANGER);
    assert(pair_match(&p, MAC_A, "en14", NULL) == PM_PEER);    /* no ID in the message: address only */
    assert(pair_match(&p, MAC_B, "en14", NULL) == PM_STRANGER);   /* ...and never a move */
    /* revision 1.2 pairing (no stored ID): address only, whatever the message carries */
    pair_rec o = { .paired = true };
    memcpy(o.mac, MAC_A, 6);
    assert(pair_match(&o, MAC_A, "en14", ID) == PM_PEER);      /* control.c then learns the ID */
    assert(pair_match(&o, MAC_A, "en5", NULL) == PM_PEER);
    assert(pair_match(&o, MAC_B, "en14", ID) == PM_STRANGER);
    /* a revision 1.2 file has no interface: the same MAC and ID is not a move */
    pair_rec q = p;
    q.ifname[0] = 0;
    assert(pair_match(&q, MAC_A, "en5", ID) == PM_PEER);
    pair_rec none = { 0 };
    assert(pair_match(&none, MAC_A, "en14", ID) == PM_STRANGER);
    printf("ok   move by DEVICE_ID: same ID elsewhere moves, other IDs and ID-less strangers don't\n");
}

static void paths(void)
{
    /* en0 Wi-Fi, en5 wired (receiver seen), en14 wired (receiver seen), en7 wired (link down), en8 wired (never seen) */
    path_in in[5] = {
        { true, true, true, true },
        { true, false, true, true },
        { true, false, true, true },
        { true, false, false, true },
        { true, false, true, false },
    };
    int out[8];
    int n = paths_order(in, 5, 2, -1, out);
    assert(n == 3 && out[0] == 1 && out[1] == 2 && out[2] == 0);   /* wired raw in interface order, then Wi-Fi; no dead or unknown links */
    n = paths_order(in, 5, 3, -1, out);                        /* the current path is listed even with its link down */
    assert(n == 4 && out[0] == 1 && out[1] == 2 && out[2] == 3 && out[3] == 0);
    n = paths_order(in, 5, -1, 0, out);                        /* the user pinned Wi-Fi: the one path */
    assert(n == 1 && out[0] == 0);
    in[1].usable = false;
    n = paths_order(in, 5, -1, -1, out);
    assert(n == 2 && out[0] == 2 && out[1] == 0);
    printf("ok   paths: wired first, then Wi-Fi; current always listed; a pinned interface is the only path\n");
}

static void failover(void)
{
    /* three paths, on the first: try the 2nd, the 3rd, then round again */
    assert(failover_pick(3, 0, 0) == 1 && failover_pick(3, 0, 1) == 2 && failover_pick(3, 0, 2) == 1);
    /* on the second: the best other path first */
    assert(failover_pick(3, 1, 0) == 0 && failover_pick(3, 1, 1) == 2 && failover_pick(3, 1, 2) == 0);
    /* only the current path, or none: nothing to fail over to */
    assert(failover_pick(1, 0, 0) == -1 && failover_pick(0, -1, 5) == -1);
    /* the current path no longer listed: all of them in order */
    assert(failover_pick(2, -1, 0) == 0 && failover_pick(2, -1, 1) == 1);
    printf("ok   failover: the other paths in order, round-robin; none when there is only one\n");
}

int main(void)
{
    for (int i = 0; i < 16; i++) { ID[i] = (uint8_t)(0x11 * (i + 1)); OTHER[i] = (uint8_t)~ID[i]; }
    pair_file();
    move_by_id();
    paths();
    failover();
    printf("all passed\n");
    return 0;
}
