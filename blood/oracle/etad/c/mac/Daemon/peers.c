/* Receivers heard recently, for `peers` and `pair <id>` (docs/status-socket.md).
 * SPDX-License-Identifier: MIT
 *
 * Pure bookkeeping, no I/O: control.c calls it on its queue; tests call it directly.
 * id is the receiver's DEVICE_ID hex when it sent one (SPEC 11.1), else its MAC string. */
#include "etad.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AGE_NS (60ull * 1000000000ull)

static void mac_str(char *out, const uint8_t m[6])
{
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

static bool zero_mac(const uint8_t m[6]) { static const uint8_t z[6]; return !memcmp(m, z, 6); }

void peers_note(peer_list *l, const uint8_t mac[6], const uint8_t *devid, int status, const char *name, const char *detail, int ifi,
                uint64_t now)
{
    peer_seen e = { 0 };
    int at = -1;
    for (int i = 0; i < l->n && at < 0; i++)   /* the same device by DEVICE_ID, whatever its address */
        if (devid && l->e[i].has_id && !memcmp(l->e[i].devid, devid, ETA_DEVID_LEN)) at = i;
    for (int i = 0; i < l->n && at < 0; i++)   /* else by address (a NOT_PAIRED carries no ID) */
        if (!zero_mac(mac) && !memcmp(l->e[i].mac, mac, 6) && !(devid && l->e[i].has_id)) at = i;
    if (at >= 0) {   /* keep what we knew (a NOT_PAIRED carries no name), then move it to the front */
        e = l->e[at];
        memmove(&l->e[at], &l->e[at + 1], (size_t)(l->n - at - 1) * sizeof e);
        l->n--;
    }
    if (!zero_mac(mac)) memcpy(e.mac, mac, 6);
    if (devid) {
        e.has_id = true;
        memcpy(e.devid, devid, ETA_DEVID_LEN);
    }
    if (e.has_id) eta_devid_hex(e.devid, e.id);
    else mac_str(e.id, e.mac);
    e.status = status;
    if (ifi >= 0 || at < 0) e.ifi = ifi;
    e.last_ns = now;
    if (name) strlcpy(e.name, name, sizeof e.name);
    if (detail) strlcpy(e.detail, detail, sizeof e.detail);
    if (l->n == PEERS_MAX) l->n--;   /* full: the oldest (last) goes */
    memmove(&l->e[1], &l->e[0], (size_t)l->n * sizeof e);
    l->e[0] = e;
    l->n++;
}

void peers_age(peer_list *l, uint64_t now)
{
    while (l->n && now - l->e[l->n - 1].last_ns > AGE_NS) l->n--;   /* newest first: the old ones are at the end */
}

const peer_seen *peers_find(const peer_list *l, const char *id)
{
    for (int i = 0; i < l->n; i++)
        if (!strcmp(l->e[i].id, id)) return &l->e[i];
    return NULL;
}

static bool is_paired(const pair_rec *p, const peer_seen *e)
{
    if (!p) return false;
    if (p->has_id && e->has_id) return !memcmp(p->id, e->devid, ETA_DEVID_LEN);
    return !zero_mac(e->mac) && !memcmp(p->mac, e->mac, 6);
}

char *json_peers(const peer_list *l, const pair_rec *paired, const char *paired_name, uint64_t now)
{
    static const char *const st[] = { "paired", "available", "refused", "discovered", "not answering" };
    size_t cap = 512 + (size_t)l->n * 512, n = 0;
    char *o = malloc(cap);
    if (!o) return NULL;
#define PUT(...) do { int k_ = snprintf(o + n, cap - n, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= cap - n) { free(o); return NULL; } n += (size_t)k_; } while (0)
    PUT("{\"ok\":true,\"paired\":");
    if (paired) {
        char m[18], id[2 * ETA_DEVID_LEN + 1], nm[160];
        mac_str(m, paired->mac);
        if (paired->has_id) eta_devid_hex(paired->id, id);
        else strcpy(id, m);
        if (json_str(nm, sizeof nm, paired_name ? paired_name : "", true) < 0) { free(o); return NULL; }
        PUT("{\"id\":\"%s\",\"mac\":\"%s\",\"name\":%s}", id, m, nm);
    } else {
        PUT("null");
    }
    PUT(",\"seen\":[");
    for (int i = 0; i < l->n; i++) {
        const peer_seen *e = &l->e[i];
        char m[18] = "", nm[160], dt[160];
        if (!zero_mac(e->mac)) mac_str(m, e->mac);
        if (json_str(nm, sizeof nm, e->name, true) < 0 || json_str(dt, sizeof dt, e->detail, false) < 0) { free(o); return NULL; }
        int s = is_paired(paired, e) ? PEER_PAIRED
              : e->status == PEER_PAIRED ? PEER_AVAILABLE : e->status;   /* paired is always relative to now */
        PUT("%s{\"id\":\"%s\",\"mac\":\"%s\",\"name\":%s,\"detail\":%s,\"status\":\"%s\",\"last_seen_s\":%.1f}", i ? "," : "", e->id, m,
            nm, dt, st[s], (double)(now - e->last_ns) / 1e9);
    }
    PUT("]}\n");
#undef PUT
    return o;
}
