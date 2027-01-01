/* SPDX-License-Identifier: MIT */
#include "eta_sync.h"

void eta_sync_reset(eta_sync *s, uint32_t rate) { *s = (eta_sync){ .rate = rate }; }

/* An alpha-beta filter: it tracks the drift too, so a follower ppm off isn't left
 * drift x tau behind, as a plain average would be. */
void eta_sync_sample(eta_sync *s, uint64_t arrived_pos, double played, uint64_t now_ns)
{
    double lag = (double)arrived_pos - played;
    if (!s->have) {
        s->lag = lag;
        s->drift = 0;
        s->n = 1;
        s->have = true;
        s->last_ns = s->first_ns = now_ns;
        return;
    }
    double dt = (double)(now_ns - s->last_ns);
    if (dt <= 0) dt = 1;
    double a = dt / (double)(s->tau_ns ? s->tau_ns : ETA_SYNC_TAU_NS);
    if (a > 1) a = 1;
    double b = a * a / (2 - a);   /* critically damped */
    /* A long tau_ns starts as a least-squares line through every sample so far (the expanding-
     * memory gains), so it has the drift within a second or two rather than falling drift x tau_ns
     * behind first; once those gains drop below tau_ns's it carries on as above. */
    double n = ++s->n;
    if (s->tau_ns && 2 * (2 * n - 1) / (n * (n + 1)) > a) { a = 2 * (2 * n - 1) / (n * (n + 1)); b = 6 / (n * (n + 1)); }
    s->lag += s->drift * dt;
    double e = lag - s->lag;
    s->lag += a * e;
    s->drift += b * e / dt;
    s->last_ns = now_ns;
}

int32_t eta_sync_lag_ns(const eta_sync *s, int32_t dac_latency_ns)
{
    double ns = s->lag * 1e9 / s->rate + dac_latency_ns;
    return ns >= INT32_MAX ? INT32_MAX : ns <= INT32_MIN ? INT32_MIN : (int32_t)ns;
}

static double frames_of(const eta_sync *s, int32_t target_ns, int32_t dac_latency_ns)
{
    return ((double)target_ns - dac_latency_ns) * s->rate / 1e9;
}

int eta_sync_slip(eta_sync *s, int32_t target_ns, int32_t dac_latency_ns)
{
    if (!s->have || s->last_ns - s->first_ns < ETA_SYNC_TAU_NS) return ETA_SLIP_NONE;   /* not settled yet */
    double err = s->lag - frames_of(s, target_ns, dac_latency_ns);   /* > 0: we play late */
    if (err * 1e9 / s->rate > ETA_SYNC_REALIGN_NS || -err * 1e9 / s->rate > ETA_SYNC_REALIGN_NS) {
        s->have = false;   /* start afresh once output restarts */
        return ETA_SLIP_REALIGN;
    }
    double step = s->step > 1 ? s->step : 1, band = step - 1 + ETA_SYNC_DEADBAND;
    if (band < s->band_ns * 1e-9 * s->rate) band = s->band_ns * 1e-9 * s->rate;
    if (err > band) { s->lag -= step; s->slips++; return ETA_SLIP_DROP; }
    if (err < -band) { s->lag += step; s->slips++; return ETA_SLIP_REPEAT; }
    return ETA_SLIP_NONE;
}

int64_t eta_sync_start_frames(uint32_t rate, int32_t target_ns, int32_t dac_latency_ns)
{
    return (int64_t)(((double)target_ns - dac_latency_ns) * rate / 1e9 + 0.5);
}
