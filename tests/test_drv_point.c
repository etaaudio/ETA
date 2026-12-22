/* A sender held up by the system reads its backlog without a jump (windows/drv_point.h).
 * SPDX-License-Identifier: MIT */
#include "../windows/drv_point.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#define F_MS 48          /* frames per ms */
#define CAP  181         /* what one cycle can carry: S32 in a 1,452-byte packet */

/* 1 ms cycles for 3 s, one wake-up `stall` ms late. Returns the jumps; *bad: frames that came from
 * another place than the one due (skipped, repeated) or weren't there yet. */
static int run(int stall, bool tell_owed, int64_t *bad)
{
    int64_t pos = 0, rp = -1, off = 0;
    int jumps = 0;
    *bad = 0;
    for (int t = 100; t < 3100; t++) {
        if (t == 1000) t += stall;
        int64_t wp = (int64_t)t * F_MS, due = (int64_t)(t - 99) * F_MS - pos, f = due > CAP ? CAP : due;
        double back, level = rp < 0 ? -1 : (double)(wp - rp) / F_MS;
        if (drv_jump(level, tell_owed ? (double)(due - f) / F_MS : 0, &back)) {
            if (rp >= 0) jumps++;
            rp = wp - (int64_t)(back * F_MS);
            if (pos == 0) off = rp;
        }
        if (rp != off + pos) *bad += f;
        else if (rp + f > wp) *bad += rp + f - wp;
        rp += f;
        pos += f;
    }
    return jumps;
}

int main(void)
{
    int64_t bad;
    for (int stall = 0; stall <= 480; stall++) {
        int j = run(stall, true, &bad);
        if (j || bad) { printf("stall %d ms: %d jumps, %lld wrong frames\n", stall, j, (long long)bad); return 1; }
    }
    int j = run(60, false, &bad);   /* without it: what went wrong before */
    assert(j > 0 && bad > 0);
    printf("a 60 ms stall: %d jumps when the backlog is not known, none when it is\n", j);
    double back;
    assert(drv_jump(3000, 3000, &back) && back == DRV_TARGET_MS);   /* the PC slept: from the present */
    assert(drv_jump(-1, 0, &back) && drv_jump(1, 0, &back) && !drv_jump(8, 0, &back));
    puts("ok");
    return 0;
}
