// SPDX-License-Identifier: MIT
/* The Windows player's listening log (windows/listening.c) and the library as the Mac's library.json (keep_json). The cases of the log are those of the Mac's listening_log_test.swift. */
#include "../windows/json.h"
#include "../windows/listening.h"
#include <assert.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static char file[200];
static double noon, now_;
static song *made(const char *path, const char *title, const char *artist, const char *album) { tags t = { .title = (char *)title, .artist = (char *)artist, .album = (char *)album, .seconds = 200 }; return song_new(path, 5, &t, false); }
static song *named(const char *title) { char p[300]; snprintf(p, sizeof p, "D:\\Demo Music\\%s.flac", title); return made(p, title, "Bright Cartography", "Atlas of Small Rooms"); }
/* Plays it from one second to another, with a status every second. */
static void play_song(listening *l, song *s, int from, int to, double of) { for (int i = from; i <= to; i++) { listening_hear(l, s, i, of, now_); now_ += 1; } }
static void play_it(listening *l, const char *title, int from, int to) { song *s = named(title); play_song(l, s, from, to, 200); song_drop(s); }
static int plays_of(const listening *l, const char *title) { song *s = named(title); int n = listening_played(l, s, NULL); song_drop(s); return n; }
static bool secs(const listening *l, int n, const double *want) { if (l->n != n) return false; for (int i = 0; i < n; i++) if (fabs(l->plays[i].seconds - want[i]) > 0.01) return false; return true; }
#define SECS(l, ...) secs(l, sizeof (double[]){ __VA_ARGS__ } / sizeof(double), (double[]){ __VA_ARGS__ })
static char *text_of(const char *path) { FILE *f = fopen(path, "rb"); static char b[1 << 16]; size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0; b[n] = 0; if (f) fclose(f); return b; }
static void again(listening *l) { bool p = l->paused; listening_close(l); listening_open(l, file, p); }

static void test_plays(void)
{
    listening l;
    listening_open(&l, file, false);
    now_ = noon;
    play_it(&l, "Paper Harbor", 0, 29); assert(!l.n);   /* 29 seconds are no play */
    play_it(&l, "Paper Harbor", 30, 40); assert(SECS(&l, 40));
    listening_rest(&l); now_ += 600; play_it(&l, "Paper Harbor", 40, 50); assert(SECS(&l, 50));   /* a pause is no listening, and no new play */
    play_it(&l, "Paper Harbor", 150, 160); assert(SECS(&l, 60));   /* nor is a jump */
    listening_rest(&l); now_ += 600; play_it(&l, "Paper Harbor", 180, 190); assert(SECS(&l, 70));
    play_it(&l, "Paper Harbor", 0, 40); assert(SECS(&l, 70, 40));   /* from the start again it is a second play */
    play_it(&l, "Stairs at Nine", 0, 5);
    song *s = named("Short Hallway"); play_song(&l, s, 0, 10, 20); song_drop(s);
    assert(SECS(&l, 70, 40, 10) && plays_of(&l, "Paper Harbor") == 2 && !plays_of(&l, "Stairs at Nine") && plays_of(&l, "Short Hallway") == 1);   /* half of a short one is a play */
    listening_rest(&l); again(&l);
    assert(SECS(&l, 70, 40, 10) && plays_of(&l, "Paper Harbor") == 2 && !strcmp(l.plays[2].title, "Short Hallway") && fabs(l.plays[0].start - noon) < 1.01);   /* the same after a restart */
#ifndef _WIN32
    struct stat st; assert(!stat(file, &st) && (st.st_mode & 0777) == 0600);
#endif

    play_it(&l, "Lantern Weather", 0, 40); listening_pause(&l, true);
    assert(!plays_of(&l, "Paper Harbor"));   /* paused, it says nothing */
    play_it(&l, "Lantern Weather", 41, 80); play_it(&l, "Map of the Attic", 0, 40); listening_pause(&l, false);
    assert(SECS(&l, 70, 40, 10, 40));   /* what was played meanwhile isn't recorded */
    play_it(&l, "Lantern Weather", 81, 91); assert(SECS(&l, 70, 40, 10, 50));
    listening_rest(&l); now_ += 86400; play_it(&l, "Lantern Weather", 91, 131); assert(SECS(&l, 70, 40, 10, 50, 40));   /* on another day it is another play, also in the middle */
    listening_rest(&l);

    FILE *f = fopen(file, "ab"); fputs("\n{\"key\":\"cut o", f); fclose(f);
    again(&l); play_it(&l, "The Slow Elevator", 0, 40); listening_rest(&l); again(&l);
    assert(l.n == 6 && !strcmp(l.plays[5].title, "The Slow Elevator"));   /* a line that was cut off spoils no other */

    play_it(&l, "The Slow Elevator", 41, 45); assert(l.n == 6);   /* it goes on after a restart, and that is no new play */
    assert(listening_clear(&l) && !l.n && access(file, F_OK) && listening_clear(&l));
    play_it(&l, "The Slow Elevator", 46, 50); listening_rest(&l); assert(!l.n && access(file, F_OK));   /* what was cleared doesn't come back */
    now_ = noon; play_it(&l, "Key Under the Lamp", 0, 40);
    song *copy = made("E:\\copy.m4a", "key under the lamp", "BRIGHT CARTOGRAPHY", "Atlas of Small Rooms"), *other = made("E:\\x.m4a", "Key Under the Lamp", "Bright Cartography", "Ultramarine");
    double last = 0;
    assert(listening_played(&l, copy, &last) == 1 && last == l.plays[0].start && !listening_played(&l, other, NULL));   /* the same tags are the same song */
    song *a = made("D:\\a\\01.flac", "01", "", ""), *b = made("D:\\b\\01.flac", "01", "", "");
    play_song(&l, a, 0, 31, 200); assert(listening_played(&l, a, NULL) == 1 && !listening_played(&l, b, NULL));   /* without tags a song is its file */
    song_drop(copy); song_drop(other); song_drop(a); song_drop(b);
    listening_rest(&l); listening_clear(&l); listening_close(&l);
    printf("ok   listening log: what counts as a play, Pause, Clear, restarts\n");
}

static void test_lines(void)   /* the same lines as the Mac's */
{
    static const char MAC[] = "\n{\"title\":\"Tide \\\"9\\\"\",\"artist\":\"Bl\xC3\xB6ma\",\"start\":\"2026-12-01T20:15:30Z\",\"album\":\"A\\/B\",\"key\":\"bl\xC3\xB6ma\\u001fa\\/b\\u001ftide \\\"9\\\"\",\"seconds\":30.5}"
                              "\n{\"choice\":\"skipped\",\"path\":\"\\/x\",\"title\":\"T\",\"artist\":\"A\",\"album\":\"B\",\"mood\":\"calm\",\"time\":\"2026-12-01T20:16:30Z\",\"seconds\":3}"
                              "\n{\"title\":\"Tide \\\"9\\\"\",\"artist\":\"Bl\xC3\xB6ma\",\"start\":\"2026-12-01T20:15:30Z\",\"album\":\"A\\/B\",\"key\":\"bl\xC3\xB6ma\\u001fa\\/b\\u001ftide \\\"9\\\"\",\"seconds\":61}"
                              "\n{\"title\":\"\\ud83c\\udf0a\",\"artist\":\"\",\"start\":\"when\",\"album\":\"\",\"key\":\"x\",\"seconds\":61}";
    FILE *f = fopen(file, "wb"); fputs(MAC, f); fclose(f);
    listening l;
    listening_open(&l, file, false);
    assert(l.nchoices == 1 && l.choices[0].skipped && l.choices[0].seconds == 3 && l.choices[0].time == 1796156190 && !strcmp(l.choices[0].path, "/x"));
    assert(SECS(&l, 61) && !strcmp(l.plays[0].title, "Tide \"9\"") && !strcmp(l.plays[0].album, "A/B") && l.plays[0].start == 1796156130);   /* the last line of a play counts; a choice isn't one */
    song *s = made("D:\\1.flac", "TIDE \"9\"", "BL\xC3\x96MA", "a/B");
    assert(listening_played(&l, s, NULL) == 1);
    listening_clear(&l);
    now_ = 1796156130; play_song(&l, s, 0, 31, 200); listening_rest(&l);
    assert(!strcmp(text_of(file), "\n{\"key\":\"bl\xC3\xB6ma\\u001fa/b\\u001ftide \\\"9\\\"\",\"title\":\"TIDE \\\"9\\\"\",\"artist\":\"BL\xC3\x96MA\",\"album\":\"a/B\",\"start\":\"2026-12-01T20:15:30Z\",\"seconds\":30}"
                                  "\n{\"key\":\"bl\xC3\xB6ma\\u001fa/b\\u001ftide \\\"9\\\"\",\"title\":\"TIDE \\\"9\\\"\",\"artist\":\"BL\xC3\x96MA\",\"album\":\"a/B\",\"start\":\"2026-12-01T20:15:30Z\",\"seconds\":31}"));
    listening_clear(&l);
    assert(!listening_speaks(&l) && !l.nchoices);
    int was = l.changes;
    listening_chose(&l, s, "calm", true, 3.5, 1796156130); listening_chose(&l, s, "shuffle", false, 0, 1796156131);
    assert(!strcmp(text_of(file), "\n{\"choice\":\"skipped\",\"path\":\"D:\\\\1.flac\",\"title\":\"TIDE \\\"9\\\"\",\"artist\":\"BL\xC3\x96MA\",\"album\":\"a/B\",\"mood\":\"calm\",\"time\":\"2026-12-01T20:15:30Z\",\"seconds\":3.5}"
                                  "\n{\"choice\":\"heard\",\"path\":\"D:\\\\1.flac\",\"title\":\"TIDE \\\"9\\\"\",\"artist\":\"BL\xC3\x96MA\",\"album\":\"a/B\",\"mood\":\"shuffle\",\"time\":\"2026-12-01T20:15:31Z\"}"));
    again(&l);
    assert(l.nchoices == 2 && !l.n && l.choices[0].seconds == 3.5 && !l.choices[1].skipped && listening_speaks(&l) && was >= 0);   /* a choice is no play */
    listening other; listening_copy(&other, &l); assert(other.nchoices == 2); listening_close(&other);
    listening_pause(&l, true); listening_chose(&l, s, "calm", false, 0, 1); assert(l.nchoices == 2 && !listening_speaks(&l)); listening_pause(&l, false);
    song_drop(s); listening_clear(&l); listening_close(&l);
    printf("ok   listening log: the Mac's lines\n");
}

static void test_json(void)
{
    static const char J[] = "{\"a\":\"x\\\"b\\\":1\",\"b\":\"\\u00e9\\ud83c\\udf0a\\n\\\\\",\"c\":[{\"p\":\"1\"},{\"p\":\"2\"}],\"d\":-2.5,\"e\":\"\\ud83c\"}";
    char *t = jtext(J, "b"); assert(!strcmp(t, "\xC3\xA9\xF0\x9F\x8C\x8A\n\\")); free(t);
    t = jtext(J, "e"); assert(!strcmp(t, "\xEF\xBF\xBD")); free(t);
    assert(!jtext(J, "d") && !jtext(J, "none") && jnum(J, "d") == -2.5 && isnan(jnum(J, "a")));
    char *out; size_t n;
    FILE *f = open_memstream(&out, &n);
    jput(f, "a\"\\\t\x1f\xC3\xA9|\xC3|\xED\xA0\x80|\xC0\xAF|\xF0\x9F\x8C\x8A"); fclose(f);
    assert(!strcmp(out, "\"a\\\"\\\\\\u0009\\u001f\xC3\xA9|\xEF\xBF\xBD|\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD|\xEF\xBF\xBD\xEF\xBF\xBD|\xF0\x9F\x8C\x8A\"")); free(out);   /* one tag that isn't UTF-8 would spoil the whole file */
    printf("ok   json\n");
}

static void test_index(void)   /* what the suggestions add-on reads */
{
    keep k = { 0 };
    keep_add(&k, "D:\\Music");
    tags t = { .title = "Tide \"9\"", .artist = "Bl\xC3\xB6ma", .album = "\xC3\x89tude", .album_artist = "Various", .genre = "Jazz; Fusion", .bpm = 96.5, .seconds = 188 };
    keep_put(&k, song_new("D:\\Music\\x\\CD 1\\1.flac", 5, &t, false));
    char id[300]; uint8_t small[THUMB];
    song *s = *map_at(&k.songs, "D:\\Music\\x\\CD 1\\1.flac", false);
    album_id(s, id, sizeof id);
    memset(small, 0xff, sizeof small); keep_look(&k, id, (look){ 0.25, 0.5, true }, small);
    char *out, want[2000], spots[THUMB / 3 * 4 + 1]; size_t n;
    memset(spots, '/', sizeof spots - 1); spots[sizeof spots - 1] = 0;
    FILE *f = open_memstream(&out, &n); assert(keep_json(&k, f)); fclose(f);
    snprintf(want, sizeof want, "{\"folders\":[\"D:\\\\Music\"],\"path\":[\"D:\\\\Music\\\\x\\\\CD 1\\\\1.flac\"],\"title\":[\"Tide \\\"9\\\"\"],\"artist\":[\"Bl\xC3\xB6ma\"],\"album\":[\"\xC3\x89tude\"],\"albumArtist\":[\"Various\"],"
             "\"genre\":[\"Jazz; Fusion\"],\"seconds\":[188.000],\"bpm\":[96.5],\"lookID\":[\"D:\\\\Music\\\\x\\u000a\xC3\x89tude\"],\"hue\":[0.25],\"light\":[0.5],\"small\":[\"%s\"]}\n", spots);
    if (strcmp(out, want)) { printf("%s\n%s\n", out, want); abort(); }
    free(out);
    keep_unlook(&k, id); keep_look(&k, id, (look){ -1, 0, false }, NULL);   /* it has no cover */
    f = open_memstream(&out, &n); assert(keep_json(&k, f)); fclose(f);
    assert(strstr(out, "\"hue\":[null],\"light\":[-1],\"small\":[null]")); free(out);
    keep_unlook(&k, id); keep_remove(&k, "D:\\Music"); song_drop(s); free(k.folders); map_free(&k.songs); map_free(&k.looks);
    keep none = { 0 };
    f = open_memstream(&out, &n); assert(keep_json(&none, f)); fclose(f);
    assert(!strcmp(out, "{\"folders\":[],\"path\":[],\"title\":[],\"artist\":[],\"album\":[],\"albumArtist\":[],\"genre\":[],\"seconds\":[],\"bpm\":[],\"lookID\":[],\"hue\":[],\"light\":[],\"small\":[]}\n")); free(out);
    printf("ok   library.json: the Mac's lists\n");
}

int main(int argc, char **argv)
{
    assert(argc == 2 && setlocale(LC_CTYPE, "C.UTF-8"));
    snprintf(file, sizeof file, "%s/listening.jsonl", argv[1]);
    time_t t = time(NULL);
    struct tm d = *localtime(&t);
    d.tm_hour = 12; d.tm_min = d.tm_sec = 0; d.tm_isdst = -1;
    noon = (double)mktime(&d);
    test_json(); test_plays(); test_lines(); test_index();
}
