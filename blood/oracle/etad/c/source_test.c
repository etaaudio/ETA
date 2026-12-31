#include "begin.h"
#include "mac/Daemon/source_test.c"

/* What plays, without its thread. v: active, stop, paused, hold, published, live, fresh, again, file, index, n, phys, rate, dsd, dop, exact, frames, began, from,
 * asked, songs; then of each song pos, from, frames, index, dsd, dop, exact */
void c_player(const uint64_t *v, size_t n)
{
    (void)n;
    P.active = v[0]; P.stop = v[1]; P.paused = v[2]; P.hold = (int)v[3]; P.published = v[4]; P.live = v[5]; P.fresh = v[6]; P.again = v[7];
    P.r.file = v[8]; P.idx = (int)v[9]; P.r.n = (int)v[10]; P.phys = (uint32_t)v[11]; P.rate = (uint32_t)v[12]; P.tdsd = (uint32_t)v[13]; P.tdop = v[14];
    P.texact = v[15]; P.tframes = v[16]; P.seg_pos0 = v[17]; P.pos_base = v[18]; P.asked = v[19]; P.songs = (int)v[20];
    for (int i = 0; i < P.r.n; i++) snprintf(P.r.name[i], sizeof P.r.name[i], "song \"%d\"", i);
    snprintf(P.name, sizeof P.name, "%s", P.r.n ? P.r.name[P.idx] : "");
    for (int i = 0; i < P.songs; i++) {
        const uint64_t *s = v + 21 + 7 * i;
        P.song[i].pos = s[0]; P.song[i].from = s[1]; P.song[i].frames = s[2]; P.song[i].idx = (int)s[3]; P.song[i].dsd = (uint32_t)s[4]; P.song[i].dop = s[5]; P.song[i].exact = s[6];
    }
}
/* what its user asked: stop, hold, again, skip, seek */
void c_player_asked(int64_t *o, size_t n)
{
    (void)n;
    o[0] = P.stop; o[1] = P.hold; o[2] = P.again; o[3] = P.skip; o[4] = P.seek_ms;
}
