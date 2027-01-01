// SPDX-License-Identifier: MIT
/* Mix on Windows without its page: the list, the shuffle, what the add-on is asked and answers, and the numbers. The cases are those of the Mac's list_test.swift, suggest_test.swift and insights_test.swift. */
#include "../windows/insights.h"
#include "../windows/json.h"
#include "../windows/mix.h"
#include <assert.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static song *made(const char *path, const char *title, const char *artist, const char *album, const char *genre, double bpm)
{
    tags t = { .title = (char *)title, .artist = (char *)artist, .album = (char *)album, .genre = (char *)genre, .bpm = bpm, .seconds = 200, .f = { "FLAC", 44100, 16, 2 } };
    return song_new(path, 5, &t, false);
}
static song *S[80], *A[4];   /* the library, and an album */
static bool can(const song *s) { return s->f.channels == 2; }
static mixlist fresh(void) { return (mixlist){ .can = can }; }
static const char *names(const mixlist *l, int from)   /* "s0 s1 album0" */
{
    static char out[4000];
    out[0] = 0;
    for (int i = from; i < l->n; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", i > from ? " " : "", l->rows[i].s->title);
    return out;
}
static bool eta(mixlist *l, int number, int from, int to) { return list_take(l, number, S + from, NULL, to - from + 1); }
static bool is(const mixlist *l, const char *want) { if (!strcmp(names(l, 0), want)) return true; printf("got  %s\nwant %s\n", names(l, 0), want); return false; }
static bool named(const mix_row *r, const void *title) { return !strcmp(r->s->title, title); }

static void test_list(void)
{
    mixlist l = fresh();
    assert(list_ask(&l, SHUFFLE, false, false, 7) && !list_ask(&l, SHUFFLE, false, false, 7));   /* asking for more twice is one question */
    int q = l.q.number;
    assert(eta(&l, q, 0, 3) && !eta(&l, q, 0, 3) && l.n == 4 && list_following(&l) == 0 && list_ahead(&l) == 4);   /* an answer that comes twice counts once */
    list_plays(&l, l.rows[1].id);
    list_ask(&l, CALM, true, false, 0); int old = l.q.number;
    assert(list_renews(&l) && l.q.nplayed == 2 && l.q.after == l.rows[1].id && l.dice == 7);
    list_ask(&l, SHUFFLE, true, false, 0); int new = l.q.number;
    assert(!eta(&l, old, 4, 6) && l.n == 4);   /* a late answer changes nothing */
    list_plays(&l, l.rows[2].id);
    song *mixed[] = { S[2], S[4], S[5], S[6] };
    assert(list_take(&l, new, mixed, NULL, 4) && is(&l, "s0 s1 s2 s4 s5 s6"));   /* a song that began while they were looked for stays, and doesn't come again */
    int row = list_choose(&l, A, 4, 1, FROM_ALBUM), rows[200], start;
    assert(row == 4 && is(&l, "s0 s1 s2 album0 album1 album2 album3 s4 s5 s6"));   /* an album comes right after what plays, and ETA's songs stay below it */
    assert(list_batch(&l, 7, rows, &start) == 8 && start == 7);   /* ETA's songs one at a time */
    int n = list_batch(&l, row, rows, &start);
    assert(n == 7 && start == 4 && rows[6] == 6);   /* the album whole */
    list_plays(&l, l.rows[row].id); list_gave(&l, rows, n);
    assert(list_led(&l) && list_following(&l) == 5);
    list_ask(&l, SHUFFLE, true, false, 0);
    assert(eta(&l, l.q.number, 7, 8) && is(&l, "s0 s1 s2 album0 album1 album2 album3 s7 s8"));   /* other choices never touch an album that plays */
    assert(list_stands(&l, A, 4) == 3 && list_stands(&l, S + 7, 1) == -1);
    list_plays(&l, l.rows[6].id); assert(!list_led(&l) && list_following(&l) == 7);   /* after its last song the list goes on by ETA Player */
    list_plays(&l, l.rows[4].id);
    list_choose(&l, A, 1, 0, PICKED); assert(is(&l, "s0 s1 s2 album0 album1 album0 s7 s8"));   /* another choice takes the place of the rest of it */

    list_ask(&l, BALANCED, true, false, 11);
    char *text; size_t len;
    FILE *f = open_memstream(&text, &len); assert(list_save(&l, f)); fclose(f);
    mixlist b = fresh();
    f = fmemopen(text, len, "rb"); assert(list_load(&b, f)); fclose(f);
    assert(is(&b, names(&l, 0)) && list_at(&b) == 4 && b.dice == 11 && b.unfinished && !b.q.on && !b.ngiven);   /* the same after a restart, and the question is asked again */
    for (int i = 0; i < l.n; i++) assert(b.rows[i].from == l.rows[i].from && b.rows[i].by == l.rows[i].by && b.rows[i].s->seconds == 200 && can(b.rows[i].s) && b.rows[i].id != 0);
    list_free(&b);
    f = fmemopen(text, len / 2, "rb"); assert(!list_load(&b, f) && !b.n); fclose(f); free(text);   /* a damaged one is a new one */
    list_free(&l); list_free(&b);

    l = fresh();
    song *mute = song_new("/m/mute.flac", 5, &(tags){ .title = "mute", .f = { "FLAC", 44100, 16, 6 } }, false), *three[] = { S[0], mute, S[1] };
    list_ask(&l, SHUFFLE, false, false, 1); unsigned why[] = { WHY_GENRE | WHY_MOOD, 0, WHY_TEMPO };
    list_take(&l, l.q.number, three, why, 3);
    assert(l.rows[0].why == (WHY_GENRE | WHY_MOOD) && l.rows[2].why == WHY_TEMPO);
    list_plays(&l, l.rows[0].id); assert(list_following(&l) == 2);   /* one that can't be played is passed over */
    assert(list_lose(&l, named, "s1") && is(&l, "s0 mute") && list_following(&l) == -1);
    assert(list_lose(&l, named, "s0") && is(&l, "mute") && !l.now);   /* it was to play, and its file is gone */
    list_ask(&l, SHUFFLE, true, false, 0); assert(l.q.nplayed == 1);
    assert(list_take(&l, l.q.number, NULL, NULL, 0) && l.n == 1 && !l.q.on);   /* no answer leaves the list as it was, and comes to rest */
    list_free(&l); song_drop(mute);

    l = fresh();   /* long lists: only the last 100 that were played stay */
    song *many[160]; for (int i = 0; i < 160; i++) many[i] = S[i % 80];
    list_choose(&l, many, 160, 0, PICKED); list_plays(&l, l.rows[150].id);
    assert(l.n == 110 && list_at(&l) == 100);
    n = list_batch(&l, 100, rows, &start); assert(n == 60 && start == 50);
    list_free(&l);
    printf("ok   mix: the list\n");
}

static double chance(void *x)   /* SplitMix64: the same numbers each time */
{
    uint64_t *s = x, z = *s += 0x9E3779B97F4A7C15u;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u; z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
    return (double)((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
}
static uint64_t dice = 7;
static bool near(double a, double b) { return fabs(a - b) < 1e-9; }
static bool apart(const song *a, const song *b) { return (!a->artist[0] || strcasecmp(a->artist, b->artist)) && (!a->album[0] || strcasecmp(a->album, b->album)); }

static void test_shuffle(void)
{
    /* skips */
    song *t[] = { made("/j", "", "", "", "Jazz; Fusion", 100), made("/r", "", "", "", "Rock", 0), made("/fast", "", "", "", "", 151), made("/none", "", "", "", "", 0) };
    song *rock = made("/x", "", "", "", " ROCK ;Pop", 0), *jazz = made("/y", "", "", "", "jazz", 0), *fusion = made("/z", "", "", "", "Fusion", 0), *quick = made("/q", "", "", "", "", 200), *at120 = made("/t", "", "", "", "", 120), *both = made("/b", "", "", "", "Jazz", 110);
    #define W(s, ...) taste_weight((outcome[]){ __VA_ARGS__ }, sizeof (outcome[]){ __VA_ARGS__ } / sizeof(outcome), t, 4, s)
    #define SKIP(p, s) { (char *)(p), true, s }
    #define HEARD(p) { (char *)(p), false, 0 }
    assert(taste_weight(NULL, 0, t, 4, rock) == 1);
    assert(near(W(rock, SKIP("/r", 0)), 0.75) && near(W(rock, SKIP("/r", 5)), 0.75) && near(W(rock, SKIP("/r", 17.5)), 1 - 0.25 * 0.55) && near(W(rock, SKIP("/r", 200)), 0.975));
    assert(near(W(jazz, SKIP("/j", 0)), 0.75) && W(fusion, SKIP("/j", 0)) == 1 && W(jazz, SKIP("/r", 0)) == 1 && W(t[3], SKIP("/r", 0)) == 1);   /* the first genre counts */
    assert(near(W(rock, SKIP("/r", 17.5), SKIP("/r", 17.5)), 1 - 0.1375 * 2.5) && near(W(rock, SKIP("/none", 0), SKIP("/gone", 0), SKIP("/r", 0)), 0.5));   /* a row of skips counts more */
    assert(near(W(rock, SKIP("/r", 0), SKIP("/r", 0), SKIP("/r", 0), SKIP("/r", 0), SKIP("/r", 0)), 0.4));
    assert(near(W(rock, SKIP("/r", 0), HEARD("/r")), 0.875) && near(W(quick, SKIP("/fast", 0), HEARD("/fast")), 0.875) && near(W(rock, SKIP("/r", 0), HEARD("/none"), SKIP("/r", 0)), 0.5));   /* a listen takes half back, and ends the row */
    assert(near(W(at120, SKIP("/j", 0)), 0.75) && W(quick, SKIP("/j", 0)) == 1 && near(W(both, SKIP("/j", 0), SKIP("/j", 0), SKIP("/j", 0), SKIP("/j", 0)), 0.2));
    for (int i = 0; i < 4; i++) song_drop(t[i]);
    song_drop(rock); song_drop(jazz); song_drop(fusion); song_drop(quick); song_drop(at120); song_drop(both);
    assert(outcome_skips(0, 200) && outcome_skips(179, 200) && !outcome_skips(197, 200) && !outcome_skips(181, 200) && outcome_skips(16.5, 20) && !outcome_skips(17.5, 20) && outcome_skips(10, 0));

    /* 40 songs of 8 artists on 20 albums */
    song *f[40]; int out[60], count[40] = { 0 }; map used = { 0 };
    for (int i = 0; i < 40; i++) { char p[20], a[20], b[20]; snprintf(p, 20, "/%d", i); snprintf(a, 20, "%s %d", i % 2 ? "ARTIST" : "Artist", i % 8); snprintf(b, 20, "Album %d", i % 20); f[i] = made(p, p, a, b, i < 20 ? "Jazz" : "Rock", 0); }
    #define PICK(n, all, nall, after, used) shuffle_pick(n, all, nall, after, used, NULL, 0, chance, &dice, out)
    for (int i = 0; i < 4000; i++) { assert(PICK(1, f, 40, NULL, &used) == 1); count[out[0]]++; }
    for (int i = 0; i < 40; i++) assert(count[i] >= 60 && count[i] <= 145);   /* the whole library, evenly: 100, -4.1 to +4.6 sigma */
    for (int r = 0; r < 200; r++) {
        bool seen[40] = { 0 }; const song *before = f[r % 40];
        assert(PICK(25, f, 40, before, &used) == 25);
        seen[r % 40] = true;
        for (int i = 0; i < 25; i++) { assert(!seen[out[i]] && apart(before, f[out[i]])); seen[out[i]] = true; before = f[out[i]]; }   /* no song twice, and neighbours apart */
    }
    for (int i = 0; i < 30; i++) map_at(&used, f[i]->path, true);
    assert(PICK(4, f, 40, NULL, &used) == 4); for (int i = 0; i < 4; i++) assert(out[i] >= 30);   /* not what was used */
    map_free(&used);
    assert(PICK(4, f, 2, f[0], &used) == 4 && out[0] == 1 && out[1] == 0 && out[2] == 1 && out[3] == 0);   /* a small library starts over */
    assert(PICK(5, f, 1, NULL, &used) == 1 && !PICK(5, f, 1, f[0], &used) && !PICK(5, f, 0, NULL, &used));
    outcome nine[9]; for (int i = 0; i < 9; i++) nine[i] = (outcome){ "/0", true, 1 };
    int less = 0; for (int i = 0; i < 4000; i++) { shuffle_pick(1, f, 40, NULL, &used, nine, 9, chance, &dice, out); less += out[0] < 20; }
    assert(less >= 1010 && less <= 1280);   /* a skipped genre comes less often, but comes: 1143 +- 4.7 sigma */
    for (int i = 0; i < 40; i++) song_drop(f[i]);
    printf("ok   mix: the shuffle, and what skips teach it\n");
}

static void test_addon(void)
{
    char *played[] = { "D:\\m\\0.flac", "D:\\m\\2.flac" };
    outcome heard[] = { { "D:\\m\\0.flac", true, 3 }, { "D:\\m\\2.flac", false, 0 } };
    char *text = suggest_request("C:\\l.json", "D:\\m\\\"1\".flac", CALM, 3, 11, played, 2, heard, 2);
    assert(!strcmp(text, "{\"version\":1,\"library\":\"C:\\\\l.json\",\"seed\":\"D:\\\\m\\\\\\\"1\\\".flac\",\"mood\":\"calm\",\"count\":3,\"seed_rng\":11,\"played\":[\"D:\\\\m\\\\0.flac\",\"D:\\\\m\\\\2.flac\"],"
                         "\"feedback\":[{\"path\":\"D:\\\\m\\\\0.flac\",\"event\":\"skip\",\"played_s\":3.000},{\"path\":\"D:\\\\m\\\\2.flac\",\"event\":\"listen\"}]}")); free(text);
    char **p; unsigned *why; int k;
    #define SAYS(json, code) suggest_answer(json, code, "D:\\1", played, 2, 3, &p, &why, &k)
    assert(SAYS("{\"version\":1,\"songs\":[{\"path\":\"D:\\\\9\",\"why\":[\"same_genre\",\"of_tomorrow\",\"near_tempo\"]},{\"path\":\"D:\\\\m\\\\2.flac\"},{\"path\":\"D:\\\\1\"},{\"path\":\"b\"},{\"path\":3},{},{\"path\":\"\\\\\\\\nas\\\\8\",\"why\":\"same_genre\"},"
                "{\"path\":\"D:\\\\9\"},{\"path\":\"D:\\\\7\",\"why\":[\"mood_tempo\"]},{\"path\":\"D:\\\\6\"}],\"more\":{}}\n", 0) == SUGGEST_OK && k == 3);   /* whole paths, each once, without those that played, no more than asked for */
    assert(!strcmp(p[0], "D:\\9") && !strcmp(p[1], "\\\\nas\\8") && !strcmp(p[2], "D:\\7") && why[0] == (WHY_GENRE | WHY_TEMPO) && !why[1] && why[2] == WHY_MOOD);
    for (int i = 0; i < k; i++) free(p[i]);
    free(p); free(why);
    assert(SAYS("{\"version\":2,\"songs\":[]}", 0) == SUGGEST_VERSION && SAYS("{\"songs\":[]}", 0) == SUGGEST_VERSION && SAYS("{\"version\":1}", 0) == SUGGEST_FAILED && SAYS("{\"version\":1,\"songs\":\"/a\"}", 0) == SUGGEST_FAILED);
    assert(SAYS("", 0) == SUGGEST_FAILED && SAYS("{", 0) == SUGGEST_FAILED && SAYS("[]", 0) == SUGGEST_FAILED && SAYS("words", 0) == SUGGEST_FAILED && SAYS("{\"version\":1,\"songs\":[{\"path\":\"D:\\\\9\"}", 0) == SUGGEST_FAILED);
    assert(SAYS("{\"version\":1,\"songs\":[{\"path\":\"D:\\\\1\"}]}", 0) == SUGGEST_NOTHING && SAYS("", 3) == SUGGEST_LIBRARY && SAYS("", 4) == SUGGEST_NOTHING && SAYS("{\"version\":1,\"songs\":[{\"path\":\"D:\\\\9\"}]}", 1) == SUGGEST_FAILED && SAYS("", 0xC0000005) == SUGGEST_FAILED && !p);
    assert(mood_from("calm", SHUFFLE) == CALM && mood_from("new", SHUFFLE) == SHUFFLE && mood_from(NULL, BALANCED) == BALANCED);
    printf("ok   mix: what the add-on is asked and answers\n");
}

/* ---- the numbers ---- */

static double now_;
static listening L;
static void heard(const char *title, const char *artist, const char *album, int days, double seconds)
{
    static int cap;
    if (!L.n) cap = 0;
    if (L.n == cap) L.plays = realloc(L.plays, (size_t)(cap = L.cap = cap ? 2 * cap : 64) * sizeof *L.plays);
    L.plays[L.n++] = (play){ listening_key("", title, artist, album), strdup(title), strdup(artist), strdup(album), now_ - days * 86400.0 - 3600, seconds };
}
static void ends(int n, int skipped, int days) { L.choices = realloc(L.choices, (size_t)(L.nchoices + n + skipped) * sizeof *L.choices); for (int i = 0; i < n + skipped; i++) L.choices[L.nchoices++] = (log_choice){ strdup("/x"), i >= n, now_ - days * 86400.0, 0 }; L.choices_cap = L.nchoices; }
static insights all_of_it(song **s, int n) { insights i; insights_make(&i, &L, s, n, now_, 1); L.file = strdup(""); listening_close(&L); return i; }
static const char *shares(const char *const *tags, const double *seconds, int n)
{
    static char out[600];
    share s[SHARES];
    int k = shares_of(tags, seconds, n, s);
    out[0] = 0;
    for (int i = 0; i < k; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s %d", i ? "|" : "", s[i].name, s[i].percent);
    return out;
}
#define SHARES_ARE(want, tags, ...) assert(!strcmp(shares((const char *const[])tags, (const double[]){ __VA_ARGS__ }, sizeof (double[]){ __VA_ARGS__ } / sizeof(double)), want))
#define T(...) { __VA_ARGS__ }

static void test_numbers(void)
{
    struct tm d = { .tm_year = 126, .tm_mon = 4, .tm_mday = 14, .tm_hour = 20, .tm_isdst = -1 };   /* Thursday, May 14, 2026 */
    now_ = (double)mktime(&d);
    insights i = all_of_it(NULL, 0); assert(!i.streak && !i.longest && !i.songs && i.songs_before < 0 && insights_gauge(&i) < 0); insights_free(&i);
    for (int k = 0; k < 7; k++) heard("a", "Copper Fable", "U", (int[]){ 0, 1, 2, 10, 11, 12, 13 }[k], 60);
    i = all_of_it(NULL, 0); assert(i.streak == 3 && i.longest == 4 && i.weeks[11].n == 4 && i.weeks[10].n == 7 && !i.weeks[11].played[0] && i.weeks[11].played[1] && i.weeks[11].played[3] && i.weeks[11].month == 4 && i.weeks[11].mday == 11 && i.weeks[0].month == 1 && i.weeks[0].mday == 23); insights_free(&i);   /* its weeks begin on Monday */
    heard("a", "Copper Fable", "U", 1, 60); heard("a", "Copper Fable", "U", 2, 60); i = all_of_it(NULL, 0); assert(i.streak == 2); insights_free(&i);   /* today may still come */
    heard("a", "Copper Fable", "U", 2, 60); heard("a", "Copper Fable", "U", 3, 60); i = all_of_it(NULL, 0); assert(!i.streak && i.longest == 2); insights_free(&i);
    heard("a", "Copper Fable", "U", 0, 100); heard("b", "Copper Fable", "U", 29, 50); heard("c", "Copper Fable", "U", 30, 7); heard("d", "Copper Fable", "U", 59, 3); heard("e", "Copper Fable", "U", 60, 1000);
    i = all_of_it(NULL, 0); assert(i.songs == 2 && i.seconds == 150 && i.songs_today == 1 && i.seconds_today == 100 && i.songs_before == 2 && i.seconds_before == 10); insights_free(&i);
    ends(6, 1, 0); i = all_of_it(NULL, 0); assert(insights_gauge(&i) < 0 && ENOUGH_ENDS - i.ended == 3); insights_free(&i);
    ends(7, 3, 0); i = all_of_it(NULL, 0); assert(insights_gauge(&i) == 70); insights_free(&i);
    ends(0, 12, 0); ends(7, 3, 40); i = all_of_it(NULL, 0); assert(insights_gauge(&i) == 0 && i.ended == 12); insights_free(&i);

    SHARES_ARE("", T("Jazz"), 0);
    SHARES_ARE("hip hop 50|Jazz 50", T("Hip-Hop", "hip hop", "HipHop", "Jazz"), 10, 30, 10, 50);   /* one spelling, the one heard most */
    SHARES_ARE("Jazz 60|Fusion 40", T("Jazz; Fusion", " ; Fusion"), 60, 40);
    SHARES_ARE("A 34|B 33|C 33", T("A", "B", "C"), 1, 1, 1);
    SHARES_ARE("A 30|B 25|C 15|D 10|E 8|Other 12", T("A", "B", "C", "D", "E", "F", ""), 30, 25, 15, 10, 8, 7, 5);
    SHARES_ARE("A 100", T("A", "B"), 9999, 1);
    for (int r = 0; r < 500; r++) {
        static const char *const G[] = { "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l" };
        double w[12]; share s[SHARES]; int n = 1 + (int)(12 * chance(&dice)), sum = 0;
        for (int k = 0; k < n; k++) w[k] = 1 + floor(1000 * chance(&dice));
        for (int k = shares_of(G, w, n, s); k--;) sum += s[k].percent;
        assert(sum == 100);
    }
    song *one = made("/m/a.flac", "a", "Copper Fable", "Ultramarine", "Jazz", 0);
    heard("A", "COPPER FABLE", "Ultramarine", 0, 75); heard("b", "Copper Fable", "Ultramarine", 0, 25);
    i = all_of_it(&one, 1); assert(i.nshares == 2 && !strcmp(i.shares[0].name, "Jazz") && i.shares[0].percent == 75 && !strcmp(i.shares[1].name, "No genre") && i.shares[1].kind == SHARE_UNTAGGED); insights_free(&i); song_drop(one);

    map known = { 0 };
    map_at(&known, "copper fable", true); map_at(&known, "velvet parallax", true); map_at(&known, "salt, pine & sons", true);
    static const struct { const char *artist, *title, *who; } WHO[] = {
        { "Copper Fable", "Lattice (feat. Odalys)", "Copper Fable|Odalys" }, { "Copper Fable", "Lattice [ft. Odalys] (Live)", "Copper Fable|Odalys" }, { "Copper Fable", "Lattice featuring Odalys (Live)", "Copper Fable|Odalys" },
        { "Copper Fable feat. Odalys", "Lattice", "Copper Fable|Odalys" }, { "Copper Fable FT Odalys", "Lattice", "Copper Fable|Odalys" }, { "Copper Fable feat. Odalys", "Lattice (feat.  ODALYS)", "Copper Fable|Odalys" },
        { "Copper Fable; Odalys", "", "Copper Fable|Odalys" }, { "Salt, Pine & Sons", "", "Salt, Pine & Sons" }, { "Ember/Oak with Marl and Fen", "", "Ember/Oak with Marl and Fen" },
        { "Copper Fable", "Lattice (feat. Salt, Pine & Sons)", "Copper Fable|Salt, Pine & Sons" }, { "Odalys", "Lattice (feat. Marl & Fen)", "Odalys|Marl & Fen" }, { "Odalys", "Lattice (feat. Copper Fable & Velvet Parallax)", "Odalys|Copper Fable|Velvet Parallax" },
        { "Odalys", "Defeat. The Loft Craft", "Odalys" }, { "Various Artists", "", "" }, { "", "", "" } };
    for (size_t k = 0; k < NEL(WHO); k++) {
        char out[12][300], all[2000] = "";
        int n = artists_of(WHO[k].artist, WHO[k].title, &known, out, 12);
        for (int j = 0; j < n; j++) snprintf(all + strlen(all), sizeof all - strlen(all), "%s%s", j ? "|" : "", out[j]);
        if (strcmp(all, WHO[k].who)) { printf("%s, %s: %s\n", WHO[k].artist, WHO[k].title, all); abort(); }
    }
    map_free(&known);

    heard("a", "Copper Fable", "Ultramarine", 0, 100); heard("b (feat. Odalys)", "Copper  fable", "Slow Prisms", 0, 60); heard("c", "Odalys", "Ember", 0, 30); heard("d", "Marl", "x", 0, 20); heard("e", "Fen", "x", 0, 10); heard("f", "Oak", "x", 0, 5); heard("g", "Various Artists", "x", 0, 500);
    song *two[] = { made("/z", "z", "Copper Fable", "Ultramarine", "", 0), made("/y", "y", "Copper Fable", "Slow Prisms", "", 0) };
    i = all_of_it(two, 2);
    assert(i.nartists == 4 && !strcmp(i.artists[0].name, "Copper Fable") && i.artists[0].seconds == 160 && !strcmp(i.artists[1].name, "Odalys") && i.artists[1].seconds == 90 && !strcmp(i.artists[3].name, "Fen"));   /* a song counts in full for each */
    assert(!strcmp(i.artists[0].picture, "/z") && i.artists[0].dated == 5 && !i.artists[1].picture);   /* the cover of the album played most, where the library has one */
    insights_free(&i); song_drop(two[0]); song_drop(two[1]);

    enum { MANY = 30000 };   /* a large library and an old log */
    song **lib = malloc(MANY * sizeof *lib); char t[40], a[40], b[40], g[40], p[40];
    for (int k = 0; k < 2 * MANY; k++) { snprintf(t, 40, "s%d", k % 9000); snprintf(a, 40, "Artist %d", k % 700); snprintf(b, 40, "Album %d", k % 900); heard(t, a, b, k % 400, 60); }
    for (int k = 0; k < MANY; k++) { snprintf(t, 40, "s%d", k); snprintf(a, 40, "Artist %d", k % 700); snprintf(b, 40, "Album %d", k % 900); snprintf(g, 40, "Genre %d", k % 20); snprintf(p, 40, "/%d", k); lib[k] = made(p, t, a, b, g, 0); }
    clock_t c = clock(); i = all_of_it(lib, MANY); assert((double)(clock() - c) / CLOCKS_PER_SEC < 8); insights_free(&i);
    for (int k = 0; k < MANY; k++) song_drop(lib[k]);
    free(lib);
    printf("ok   mix: the numbers\n");
}

int main(void)
{
    assert(setlocale(LC_CTYPE, "C.UTF-8"));
    for (int i = 0; i < 80; i++) { char p[20], t[20]; snprintf(p, 20, "/s/%d.flac", i); snprintf(t, 20, "s%d", i); S[i] = made(p, t, "", "", "", 0); }
    for (int i = 0; i < 4; i++) { char p[20], t[20]; snprintf(p, 20, "/a/%d.flac", i); snprintf(t, 20, "album%d", i); A[i] = made(p, t, "", "", "", 0); }
    test_list(); test_shuffle(); test_addon(); test_numbers();
    for (int i = 0; i < 80; i++) song_drop(S[i]);
    for (int i = 0; i < 4; i++) song_drop(A[i]);
}
