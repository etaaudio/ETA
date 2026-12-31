/* In place of 2.8.1's dsd.h, which has another license: nothing works. The tests ask for no DSD. SPDX-License-Identifier: MIT */
#include <stdlib.h>
#define BAE_PI 3.14159265358979323846
typedef struct { int none; } bae_sdm;
static inline void bae_sdm_init(bae_sdm *s, int kind, double rate) { (void)s; (void)kind; (void)rate; abort(); }
static inline int bae_sdm_bit(bae_sdm *s, double v) { (void)s; (void)v; abort(); }
