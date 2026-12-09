/* The pair record, recognising a moved receiver, paths and the failover choice
 * (SPEC 11.1, 11.2). SPDX-License-Identifier: MIT
 *
 * Pure decisions, no I/O: control.c calls them on its queue; tests call them directly. */
#include "etad.h"
#include <string.h>

/* The `peer` file. Revision 1.2 etad wrote the receiver's 6-byte MAC; revision 1.3
 * keeps the MAC first (an older etad reading the new file still finds it) and adds:
 *   [6] version 2  [7] flags (bit 0: DEVICE_ID known)  [8] binding (0 raw, 1 UDP)
 *   [9..24] DEVICE_ID  [25..40] interface name, NUL-padded */
size_t pair_encode(const pair_rec *p, uint8_t out[PAIR_FILE_LEN])
{
    memset(out, 0, PAIR_FILE_LEN);
    memcpy(out, p->mac, 6);
    out[6] = 2;
    out[7] = p->has_id ? 1 : 0;
    out[8] = p->binding;
    memcpy(out + 9, p->id, ETA_DEVID_LEN);
    strncpy((char *)out + 25, p->ifname, 15);
    return PAIR_FILE_LEN;
}

bool pair_decode(const uint8_t *b, ssize_t n, pair_rec *p)
{
    memset(p, 0, sizeof *p);
    if (n == 6) {   /* revision 1.2: the MAC only */
        memcpy(p->mac, b, 6);
        p->paired = true;
        return true;
    }
    if (n < PAIR_FILE_LEN || b[6] != 2) return false;
    memcpy(p->mac, b, 6);
    p->has_id = b[7] & 1;
    p->binding = b[8];
    memcpy(p->id, b + 9, ETA_DEVID_LEN);
    memcpy(p->ifname, b + 25, 15);
    p->ifname[15] = 0;
    p->paired = true;
    return true;
}

int pair_match(const pair_rec *p, const uint8_t mac[6], const char *ifname, const uint8_t *devid)
{
    if (!p->paired) return PM_STRANGER;
    bool same_mac = !memcmp(p->mac, mac, 6);
    if (p->has_id && devid) {   /* SPEC 11.1: the ID decides, whatever the address */
        if (memcmp(p->id, devid, ETA_DEVID_LEN)) return PM_STRANGER;
        bool same_if = !p->ifname[0] || !ifname || !strcmp(p->ifname, ifname);
        return same_mac && same_if ? PM_PEER : PM_MOVE;
    }
    return same_mac ? PM_PEER : PM_STRANGER;   /* no ID on one side: address only, never a move */
}

int paths_order(const path_in *in, int n, int pinned, int only, int *out)
{
    if (only >= 0) {   /* the user pinned one interface: that is the only path */
        out[0] = only;
        return 1;
    }
    int k = 0;
    for (int pass = 0; pass < 2; pass++)   /* wired raw Ethernet in interface order, then Wi-Fi raw (SPEC 11.2) */
        for (int i = 0; i < n; i++)
            if (in[i].wifi == (pass == 1) && (i == pinned || (in[i].usable && in[i].link && in[i].known))) out[k++] = i;
    return k;
}

int failover_pick(int npaths, int cur, unsigned round)
{
    int alts = npaths - (cur >= 0 && cur < npaths ? 1 : 0);
    if (alts <= 0) return -1;
    int want = (int)(round % (unsigned)alts);
    for (int i = 0; i < npaths; i++) {
        if (i == cur) continue;
        if (want-- == 0) return i;
    }
    return -1;
}
