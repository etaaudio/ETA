/* In place of 2.8.1's eta_filter_load.h: the ETA Filter add-on isn't there, and nothing of it runs. SPDX-License-Identifier: MIT */
#include <stdbool.h>
typedef struct { bool on; } eta_filter;
static inline void filter_open(eta_filter *f, double rate) { (void)f; (void)rate; }
static inline void filter_frame(eta_filter *f, double rate, double s[2]) { (void)f; (void)rate; (void)s; }
static inline void filter_close(eta_filter *f) { (void)f; }
static inline bool filter_active(const eta_filter *f) { (void)f; return false; }
