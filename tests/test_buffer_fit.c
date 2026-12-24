/* The Windows player's buffer picture: the same answers as eta-tui's. */
#include "../windows/buffer_fit.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    assert(fit_block(24000, 2000) == 1 && fit_block(96000, 250) == 12 && fit_block(20000, 3000) == 1);
    assert(fit_near(20000, 3000, 10000, -1) == 18000 && fit_near(20000, 3000, 10000, 1) == 21000);
    assert(fit_near(10000, 4000, 10000, -1) == 0 && fit_near(500000, 3000, 10000, 1) == 0 && fit_near(2000, 3000, 1000, 1) == 6000);
    assert(fit_near(350, 125, 350, 1) == 375 && fit_near(350, 125, 350, -1) == 0 && fit_near(500, 250, 350, 1) == 750);
    static const unsigned c[] = { 125, 250, 500, 1000, 2000, 3000, 4000 };
    for (unsigned us = 500; us <= 500000; us += 250)
        for (int i = 0; i < 7; i++) {
            unsigned b = c[i] * fit_block(us, c[i]);
            assert(us < c[i] || (us + b - 1) / b <= 40);
            assert(us % c[i] || !(us % b));   /* fits: whole blocks */
        }
    printf("ok   buffer fit: blocks and nearest even sizes\n");
    assert(play_forecast(20000, 500) == 0 && play_forecast(2000, 500) == 3 && play_forecast(2000, 250) == 2);
    assert(play_forecast(500000, 4000) == 0 && play_forecast(350, 125) == 3 && play_forecast(1000, 1000) == 3 && play_forecast(12000, 3000) == 1);
    play_track p = { 0 };
    for (int s = 0; s <= 10; s++) assert(play_update(&p, 2000, 250, 1, 7, s) == 2);   /* the start isn't counted; not 20 s yet */
    for (int s = 11; s <= 23; s++) play_update(&p, 2000, 250, 1, 7, s);
    assert(play_update(&p, 2000, 250, 1, 7, 23.5) == 0);   /* 20 s clean: the receiver knows better */
    assert(play_update(&p, 2000, 250, 1, 8, 24) == 1 && play_update(&p, 2000, 250, 1, 300, 25) == 3);   /* a gap shows at once */
    assert(play_update(&p, 2000, 250, 0, 0, 26) == 0 && play_update(&p, 5000, 125, 1, 0, 27) == 2 && play_update(&p, 1000, 1000, 1, 0, 28) == 3);
    printf("ok   buffer fit: playback colours\n");
}
