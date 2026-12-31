/* Receiver CAPS -> formats the device advertises (design: Sample formats).
 * SPDX-License-Identifier: MIT */
#include "etad.h"
#include <string.h>

_Atomic int shape_dither;
_Atomic uint64_t shape_feed;
void shape_now(eta_shape *s)
{
    uint64_t f = atomic_load_explicit(&shape_feed, memory_order_relaxed);
    s->dither = atomic_load_explicit(&shape_dither, memory_order_relaxed);
    s->cross.on = f != 0;
    if (f) s->cross.feed = (eta_feed){ (double)(f >> 32 & 0xFFFF) / 100, (double)(f >> 16 & 0xFFFF), (double)(f & 0xFFFF) };
}

eta_phys phys_of(uint32_t shm_phys) { return (eta_phys)shm_phys; }   /* the enums share values (eta_shm.h) */

uint32_t caps_advertise(const eta_caps *c, eta_shm_format *out, uint32_t max)
{
    static const eta_phys order[] = { ETA_PHYS_S16, ETA_PHYS_S24_3, ETA_PHYS_S24_4, ETA_PHYS_S32, ETA_PHYS_F32 };
    uint32_t rates[ETA_CAPS_MAX], nr = 0, n = 0;
    for (uint32_t i = 0; i < c->n; i++) {   /* distinct PCM rates, ascending */
        if (c->e[i].format >= ETA_FMT_DSD_U32_BE) continue;   /* ponytail: DSD/DoP rates come with M6 */
        uint32_t r = c->e[i].rate, k = 0;
        while (k < nr && rates[k] < r) k++;
        if (k < nr && rates[k] == r) continue;
        memmove(rates + k + 1, rates + k, (nr - k) * sizeof rates[0]);
        rates[k] = r;
        nr++;
    }
    for (uint32_t k = 0; k < nr; k++)
        for (size_t i = 0; i < sizeof order / sizeof order[0] && n < max; i++)
            if (eta_choose_wire(order[i], rates[k], c)) out[n++] = (eta_shm_format){ .phys = (uint8_t)order[i], .rate = rates[k] };
    return n;
}

void caps_publish(eta_shm *shm, const eta_shm_format *f, uint32_t n, const char *name)
{
    uint32_t s = atomic_load_explicit(&shm->caps_seq, memory_order_relaxed);
    atomic_store_explicit(&shm->caps_seq, s + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    shm->n_formats = n;
    memcpy(shm->formats, f, n * sizeof *f);
    strlcpy(shm->device_name, name, sizeof shm->device_name);
    atomic_store_explicit(&shm->caps_seq, s + 2, memory_order_release);
    atomic_fetch_add_explicit(&shm->caps_generation, 1, memory_order_release);
}
