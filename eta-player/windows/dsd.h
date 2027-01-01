/* PCM to DSD: a delta-sigma modulator. SPDX-License-Identifier: MPL-2.0
 * From BAE Sender (sender/dsd.c and dsd.h at 8912ae3), without its version for two channels at once. That copy leads: carry changes over by hand.
 *
 * Error-feedback form: v = u + F(e), y = sign(v), e = y - v, F = NTF - 1, so Y = U + NTF * E.
 * NTF = N(z^-1) / D(z^-1): the quantisation noise is pushed out of the audio band, up toward the
 * DSD rate, where the DAC's analogue filter takes it.
 *   N: standard puts all its zeros at DC, (1 - z^-1)^5. Precision spreads seven over 0..20 kHz at
 *      the roots of the Legendre polynomial P7 (they minimise the in-band noise power for the order).
 *   D: a digital Butterworth high-pass's poles, its corner found by bisection so the NTF's largest
 *      gain (out of band) is 1.5: the usual limit for a 1-bit loop to stay stable. */
#ifndef BAE_DSD_H
#define BAE_DSD_H
#include <complex.h>
#undef I   /* Windows' headers have parameters of that name */
#include <math.h>
#include <stdint.h>
#include <string.h>

#define BAE_PI 3.14159265358979323846
#define BAE_SDM_MAX 7

typedef struct {
    int order;
    double b[BAE_SDM_MAX + 1], a[BAE_SDM_MAX + 1];   /* the loop's filter on the error: (NTF - 1) = B / A */
    double z[BAE_SDM_MAX + 2];                        /* its state */
    uint64_t resets;     /* times the loop went unstable and was reset */
} bae_sdm;

/* Standard: 5th order, noise nulls all at DC. Precision: 7th order, its nulls spread over
 * 0..20 kHz where they take out the most noise (the roots of the Legendre polynomial). Poles for an
 * out-of-band gain of 1.5 (Lee's rule) in both. `bitrate` places precision's nulls. */
enum { BAE_SDM_STANDARD, BAE_SDM_PRECISION };

/* Roots of the Legendre polynomial P_n in (0, 1), by Newton from Chebyshev guesses. */
static inline int bae_legendre_roots(int n, double out[])
{
    int k = 0;
    for (int i = 1; i <= n / 2; i++) {
        double x = cos(BAE_PI * (i - 0.25) / (n + 0.5));
        for (int it = 0; it < 100; it++) {
            double p0 = 1, p1 = x;
            for (int j = 2; j <= n; j++) { double p2 = ((2 * j - 1) * x * p1 - (j - 1) * p0) / j; p0 = p1; p1 = p2; }
            double dp = n * (x * p1 - p0) / (x * x - 1);
            x -= p1 / dp;
        }
        out[k++] = x;
    }
    return k;
}

static inline void bae_poly_mul(double complex *p, int *len, double complex r)   /* p *= (1 - r z^-1) */
{
    p[*len] = 0;
    for (int j = *len; j > 0; j--) p[j] -= r * p[j - 1];
    (*len)++;
}

/* D for a corner at fc (cycles per sample), and the NTF's largest gain over 0..pi. */
static inline double bae_sdm_design(int order, const double n[], double fc, double a[])
{
    double complex d[BAE_SDM_MAX + 1] = { 1 };
    int len = 1;
    double wc = 2 * tan(BAE_PI * fc);
    for (int i = 0; i < order; i++) {
        double complex s = cexp(_Complex_I * BAE_PI * (2 * i + order + 1) / (2.0 * order));   /* low-pass prototype */
        double complex hp = wc / s;                                                  /* high-pass */
        bae_poly_mul(d, &len, (2 + hp) / (2 - hp));                                      /* bilinear */
    }
    for (int j = 0; j <= order; j++) a[j] = creal(d[j]);
    double peak = 0;
    for (int k = 0; k <= 1024; k++) {
        double complex z1 = cexp(-_Complex_I * BAE_PI * k / 1024), nn = 0, dd = 0, zp = 1;
        for (int j = 0; j <= order; j++) { nn += n[j] * zp; dd += a[j] * zp; zp *= z1; }
        peak = fmax(peak, cabs(nn / dd));
    }
    return peak;
}

static inline void bae_sdm_init(bae_sdm *m, int kind, double bitrate)
{
    memset(m, 0, sizeof *m);
    int order = kind == BAE_SDM_PRECISION ? 7 : 5;
    double complex nc[BAE_SDM_MAX + 1] = { 1 };
    int len = 1;
    bae_poly_mul(nc, &len, 1);   /* one zero at DC (an odd order's middle Legendre root is 0) */
    if (order == 5) for (int i = 1; i < 5; i++) bae_poly_mul(nc, &len, 1);
    else {
        double r[4];
        int k = bae_legendre_roots(7, r);
        for (int i = 0; i < k; i++) {
            double th = 2 * BAE_PI * r[i] * 20000.0 / bitrate;   /* the band 0..20 kHz */
            bae_poly_mul(nc, &len, cexp(_Complex_I * th));
            bae_poly_mul(nc, &len, cexp(-_Complex_I * th));
        }
    }
    double n[BAE_SDM_MAX + 1];
    for (int j = 0; j <= order; j++) n[j] = creal(nc[j]);
    double lo = 1e-4, hi = 0.45;   /* a higher corner gives a larger out-of-band gain */
    for (int it = 0; it < 60; it++) {
        double mid = (lo + hi) / 2, a[BAE_SDM_MAX + 1];
        if (bae_sdm_design(order, n, mid, a) > 1.5) hi = mid; else lo = mid;
    }
    bae_sdm_design(order, n, lo, m->a);
    m->order = order;
    for (int j = 1; j <= order; j++) m->b[j] = n[j] - m->a[j];
}


/* One channel, one sample in (keep it within +-0.5: SACD's 50% modulation), one bit out: 1 or 0. */
static inline int bae_sdm_bit(bae_sdm *m, double u)
{
    double g = m->z[1], v = u + g, y = v >= 0 ? 1.0 : -1.0, e = y - v;
    if (v > 8 || v < -8) { for (int i = 0; i <= BAE_SDM_MAX + 1; i++) m->z[i] = 0; m->resets++; }
    else {
        int n = m->order;
        for (int i = 1; i < n; i++) m->z[i] = m->b[i] * e - m->a[i] * g + m->z[i + 1];
        m->z[n] = m->b[n] * e - m->a[n] * g;
    }
    return y > 0;
}
#endif
