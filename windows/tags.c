/* Tags without a library: every size in a file is checked against what was read, as files come from anywhere. SPDX-License-Identifier: MIT */
#define _FILE_OFFSET_BITS 64
#include "tags.h"
#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define seek64 _fseeki64
#define tell64 _ftelli64
#else
#include <strings.h>
#define seek64 fseeko
#define tell64 ftello
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#endif

enum { MOST_TAG = 24 << 20 };   /* a cover of more is none */

static uint64_t be(const uint8_t *p, int n) { uint64_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static uint64_t le(const uint8_t *p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; }

static bool get(FILE *f, int64_t at, void *to, size_t n) { return at >= 0 && !seek64(f, at, SEEK_SET) && fread(to, 1, n, f) == n; }

/* n bytes from the file, with a 0 after them; NULL if they aren't there. */
static uint8_t *part(FILE *f, int64_t at, uint64_t n)
{
    if (n > MOST_TAG) return NULL;
    uint8_t *b = malloc((size_t)n + 1);
    if (b && !get(f, at, b, (size_t)n)) { free(b); return NULL; }
    if (b) b[n] = 0;
    return b;
}

static void set(char **to, const char *s, size_t n)
{
    while (n && (unsigned char)*s <= ' ') s++, n--;
    while (n && (unsigned char)s[n - 1] <= ' ') n--;
    if (*to || !n || !(*to = malloc(n + 1))) return;
    for (size_t i = 0; i < n; i++) (*to)[i] = (unsigned char)s[i] < ' ' ? ' ' : s[i];
    (*to)[n] = 0;
}

static void tempo(tags *t, const char *s) { double b = atof(s); if (!t->bpm && b >= 20 && b <= 400) t->bpm = b; }   /* 0 is how some programs write "unknown" */
static void year(tags *t, const char *s) { int y = 0; for (int i = 0; i < 4 && isdigit((unsigned char)s[i]); i++) y = y * 10 + s[i] - '0'; if (!t->year && y > 0) t->year = y; }

static void picture(tags *t, const uint8_t *p, size_t n, bool front)
{
    if (!n || (t->pic && (t->front || !front))) return;
    uint8_t *c = malloc(n);
    if (!c) return;
    memcpy(c, p, n);
    free(t->pic);
    t->pic = c; t->npic = n; t->front = front;
}

/* ---- FLAC (RFC 9639) ---- */

static void comment(tags *t, const char *s, size_t n)
{
    static const struct { const char *key; size_t at; } TEXT[] = {
        { "TITLE", offsetof(tags, title) }, { "ARTIST", offsetof(tags, artist) }, { "ALBUM", offsetof(tags, album) }, { "ALBUMARTIST", offsetof(tags, album_artist) },
        { "ALBUM ARTIST", offsetof(tags, album_artist) }, { "GENRE", offsetof(tags, genre) }, { "COMPOSER", offsetof(tags, composer) } };
    const char *eq = memchr(s, '=', n);
    if (!eq) return;
    size_t k = (size_t)(eq - s), v = n - k - 1;
    for (size_t i = 0; i < sizeof TEXT / sizeof *TEXT; i++)
        if (strlen(TEXT[i].key) == k && !_strnicmp(TEXT[i].key, s, k)) { set((char **)((char *)t + TEXT[i].at), eq + 1, v); return; }
    char w[16] = "";
    memcpy(w, eq + 1, v < 15 ? v : 15);
    if ((k == 4 && !_strnicmp(s, "DATE", 4)) || (k == 4 && !_strnicmp(s, "YEAR", 4))) year(t, w);
    else if (k == 11 && !_strnicmp(s, "TRACKNUMBER", 11)) t->track = atoi(w);
    else if ((k == 3 && !_strnicmp(s, "BPM", 3)) || (k == 5 && !_strnicmp(s, "TEMPO", 5))) tempo(t, w);
}

static bool flac(FILE *f, int64_t at, bool pic, tags *t)
{
    strcpy(t->f.kind, "FLAC");
    uint8_t h[34];
    bool known = false;
    for (at += 4;;) {
        if (!get(f, at, h, 4)) return known;
        int kind = h[0] & 127;
        bool last = h[0] >> 7;
        uint32_t n = (uint32_t)be(h + 1, 3);
        if (kind == 0 && n >= 34) {
            if (!get(f, at + 4, h, 34)) return false;
            t->f.rate = (int)(be(h + 10, 3) >> 4);
            t->f.channels = (h[12] >> 1 & 7) + 1;
            t->f.bits = ((h[12] & 1) << 4 | h[13] >> 4) + 1;
            uint64_t frames = (uint64_t)(h[13] & 15) << 32 | be(h + 14, 4);
            if (t->f.rate) { t->seconds = (double)frames / t->f.rate; known = true; }
        } else if (kind == 4 || (kind == 6 && pic)) {
            uint8_t *b = part(f, at + 4, n);
            if (b && kind == 4) {
                uint64_t i = 4 + (n >= 4 ? le(b, 4) : n);   /* past the name of the program that wrote it */
                for (i += 4; i + 4 <= n;) {
                    uint64_t l = le(b + i, 4);
                    if (l > n - i - 4) break;
                    comment(t, (char *)b + i + 4, (size_t)l);
                    i += 4 + l;
                }
            } else if (b && n >= 32) {
                uint64_t mime = be(b + 4, 4), text = mime + 12 <= n ? be(b + 8 + mime, 4) : n, from = 32 + mime + text;
                if (mime < n && text < n && from <= n) { uint64_t l = be(b + from - 4, 4); if (l <= n - from) picture(t, b + from, (size_t)l, be(b, 4) == 3); }
            }
            free(b);
        }
        at += 4 + (int64_t)n;
        if (last) return known;
    }
}

/* ---- ID3v2 ---- */

/* A text frame as UTF-8: enc 0 Latin-1, 1 UTF-16 with a mark, 2 UTF-16BE, 3 UTF-8. The first of several values. */
static char *text(const uint8_t *b, size_t n, int enc)
{
    char *o = malloc(3 * n + 1), *p = o;
    if (!o) return NULL;
    if (enc == 3) { size_t l = 0; while (l < n && b[l]) l++; memcpy(o, b, l); o[l] = 0; return o; }
    bool big = enc == 2;
    if (enc == 1 && n >= 2 && (b[0] | b[1] << 8) != 0xFEFF && b[0] == 0xFE) big = true;
    size_t i = enc == 1 && n >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF)) ? 2 : 0;
    for (size_t w = enc ? 2 : 1; i + w <= n; i += w) {
        uint32_t c = !enc ? b[i] : big ? (uint32_t)(b[i] << 8 | b[i + 1]) : (uint32_t)(b[i] | b[i + 1] << 8);
        if (!c) break;
        if (enc && c >= 0xD800 && c < 0xDC00 && i + 4 <= n) {
            uint32_t d = big ? (uint32_t)(b[i + 2] << 8 | b[i + 3]) : (uint32_t)(b[i + 2] | b[i + 3] << 8);
            if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
        }
        if (c < 0x80) *p++ = (char)c;
        else if (c < 0x800) { *p++ = (char)(0xC0 | c >> 6); *p++ = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { *p++ = (char)(0xE0 | c >> 12); *p++ = (char)(0x80 | (c >> 6 & 63)); *p++ = (char)(0x80 | (c & 63)); }
        else { *p++ = (char)(0xF0 | c >> 18); *p++ = (char)(0x80 | (c >> 12 & 63)); *p++ = (char)(0x80 | (c >> 6 & 63)); *p++ = (char)(0x80 | (c & 63)); }
    }
    *p = 0;
    return o;
}

static void frame(tags *t, const char *id, const uint8_t *b, size_t n, bool pic)
{
    if (n < 2) return;
    if (id[0] == 'T') {
        static const struct { const char *id, *old; size_t at; } TEXT[] = {
            { "TIT2", "TT2", offsetof(tags, title) }, { "TPE1", "TP1", offsetof(tags, artist) }, { "TALB", "TAL", offsetof(tags, album) },
            { "TPE2", "TP2", offsetof(tags, album_artist) }, { "TCON", "TCO", offsetof(tags, genre) }, { "TCOM", "TCM", offsetof(tags, composer) } };
        char *s = text(b + 1, n - 1, b[0] & 3);
        if (!s) return;
        for (size_t i = 0; i < sizeof TEXT / sizeof *TEXT; i++)
            if (!strcmp(id, TEXT[i].id) || !strcmp(id, TEXT[i].old)) {
                const char *v = s;
                if (i == 4 && *v == '(') { const char *e = strchr(v, ')'); if (e && e[1]) v = e + 1; }   /* "(17)Rock" */
                if (i != 4 || !isdigit((unsigned char)*v)) set((char **)((char *)t + TEXT[i].at), v, strlen(v));   /* ponytail: a genre that is only a number of the 1990s' list is none */
            }
        if (!strcmp(id, "TRCK") || !strcmp(id, "TRK")) { if (!t->track) t->track = atoi(s); }
        if (!strcmp(id, "TBPM") || !strcmp(id, "TBP")) tempo(t, s);
        if (!strcmp(id, "TYER") || !strcmp(id, "TDRC") || !strcmp(id, "TYE")) year(t, s);
        free(s);
    } else if (pic && (!strcmp(id, "APIC") || !strcmp(id, "PIC"))) {
        size_t i = id[3] ? 1 : 4;   /* PIC: three letters for the type */
        if (id[3]) { while (i < n && b[i]) i++; i++; }
        if (i + 2 >= n) return;
        bool front = b[i++] == 3, wide = b[0] == 1 || b[0] == 2;
        while (i < n && (b[i] || (wide && (i + 1 >= n || b[i + 1])))) i += wide ? 2 : 1;
        i += wide ? 2 : 1;
        if (i < n) picture(t, b + i, n - i, front);
    }
}

/* Returns the tag's whole length, 0 if there is none. */
static int64_t id3(FILE *f, int64_t at, bool pic, tags *t)
{
    uint8_t h[10];
    if (!get(f, at, h, 10) || memcmp(h, "ID3", 3) || h[3] < 2 || h[3] > 4) return 0;
    uint32_t size = (uint32_t)((h[6] & 127) << 21 | (h[7] & 127) << 14 | (h[8] & 127) << 7 | (h[9] & 127));
    uint8_t *b = part(f, at + 10, size);
    if (!b) return size + 10;
    size_t n = size;
    if (h[5] & 0x80 && h[3] < 4) {   /* unsynchronised: FF 00 stands for FF */
        size_t k = 0;
        for (size_t i = 0; i < n; i++) { b[k++] = b[i]; if (b[i] == 0xFF && i + 1 < n && !b[i + 1]) i++; }
        n = k;
    }
    size_t i = 0, head = h[3] == 2 ? 6 : 10;
    if (h[5] & 0x40 && h[3] > 2 && n >= 4) i = h[3] == 4 ? (size_t)(b[0] << 21 | b[1] << 14 | b[2] << 7 | b[3]) : (size_t)be(b, 4) + 4;
    while (i < n && n - i > head && b[i]) {
        char id[5] = "";
        memcpy(id, b + i, h[3] == 2 ? 3 : 4);
        size_t l = h[3] == 2 ? (size_t)be(b + i + 3, 3) : h[3] == 4 ? (size_t)((b[i + 4] & 127) << 21 | (b[i + 5] & 127) << 14 | (b[i + 6] & 127) << 7 | (b[i + 7] & 127)) : (size_t)be(b + i + 4, 4);
        int flags = h[3] == 2 ? 0 : b[i + 9];
        i += head;
        if (!l || l > n - i) break;
        if (h[3] == 4 && flags & 1 && l > 4) frame(t, id, b + i + 4, l - 4, pic);   /* its length again before it */
        else if (!(flags & (h[3] == 4 ? 0x0C : 0xC0))) frame(t, id, b + i, l, pic);   /* not packed or locked */
        i += l;
    }
    free(b);
    return size + 10;
}

/* ---- WAV, AIFF, DFF: chunks ---- */

static bool chunks(FILE *f, bool pic, tags *t, const char *ext)
{
    uint8_t h[64];
    if (!get(f, 0, h, 16)) return false;
    bool dff = !memcmp(h, "FRM8", 4), wav = !memcmp(h, "RIFF", 4) || !memcmp(h, "RF64", 4), aif = !memcmp(h, "FORM", 4);
    if (!dff && !wav && !aif) return false;
    strcpy(t->f.kind, dff ? "DFF" : wav ? "WAV" : "AIFF");
    (void)ext;
    int head = dff ? 12 : 8;
    int64_t at = dff ? 16 : 12;
    uint64_t data = 0;
    int align = 0;
    for (int n = 0; n < 200 && get(f, at, h, (size_t)head); n++) {
        uint64_t len = dff ? be(h + 4, 8) : wav ? le(h + 4, 4) : be(h + 4, 4);
        char id[5] = "";
        memcpy(id, h, 4);
        int64_t in = at + head;
        if (dff && !strcmp(id, "PROP")) { at = in + 4; continue; }   /* step into it: "SND " then its own chunks */
        if (dff && !strcmp(id, "FS  ") && get(f, in, h, 4)) { t->f.rate = (int)be(h, 4); t->f.bits = 1; }
        if (dff && !strcmp(id, "CHNL") && get(f, in, h, 2)) t->f.channels = (int)be(h, 2);
        if (dff && !strcmp(id, "DSD ") && t->f.rate) t->seconds = (double)len * 8 / (t->f.channels ? t->f.channels : 2) / t->f.rate;
        if (wav && !strcmp(id, "fmt ") && len >= 16 && get(f, in, h, 16)) { t->f.channels = (int)le(h + 2, 2); t->f.rate = (int)le(h + 4, 4); align = (int)le(h + 12, 2); t->f.bits = le(h, 2) == 3 ? 0 : (int)le(h + 14, 2); }
        if (wav && !strcmp(id, "data")) data = len;
        if (aif && !strcmp(id, "COMM") && len >= 18 && get(f, in, h, 18)) {
            t->f.channels = (int)be(h, 2); t->f.bits = (int)be(h + 6, 2);
            int e = (int)(be(h + 8, 2) & 0x7FFF) - 16383;   /* an 80-bit float */
            t->f.rate = e >= 0 && e < 31 ? (int)(be(h + 10, 8) >> (63 - e)) : 0;
            if (t->f.rate) t->seconds = (double)be(h + 2, 4) / t->f.rate;
        }
        if (!_stricmp(id, "ID3 ")) id3(f, in, pic, t);
        if (aif && len < 4096 && (!strcmp(id, "NAME") || !strcmp(id, "AUTH"))) { uint8_t *b = part(f, in, len); if (b) set(id[0] == 'N' ? &t->title : &t->artist, (char *)b, strlen((char *)b)); free(b); }
        if (wav && !strcmp(id, "LIST") && len >= 4 && len < 1 << 20) {
            uint8_t *b = part(f, in, len);
            for (uint64_t i = 4; b && !memcmp(b, "INFO", 4) && i + 8 <= len;) {
                uint64_t l = le(b + i + 4, 4);
                if (l > len - i - 8) break;
                static const struct { const char *id; size_t at; } INFO[] = { { "INAM", offsetof(tags, title) }, { "IART", offsetof(tags, artist) }, { "IPRD", offsetof(tags, album) }, { "IGNR", offsetof(tags, genre) } };
                char *s = text(b + i + 8, (size_t)l, 3);
                for (size_t k = 0; s && k < 4; k++) if (!memcmp(b + i, INFO[k].id, 4)) set((char **)((char *)t + INFO[k].at), s, strlen(s));
                if (s && !memcmp(b + i, "ICRD", 4)) year(t, s);
                if (s && !memcmp(b + i, "ITRK", 4) && !t->track) t->track = atoi(s);
                free(s);
                i += 8 + l + (l & 1);
            }
            free(b);
        }
        if (len > (uint64_t)1 << 48) break;
        at = in + (int64_t)len + (int64_t)(len & 1);
    }
    if (wav && align && t->f.rate) t->seconds = (double)data / align / t->f.rate;
    return t->f.rate > 0;
}

static bool dsf(FILE *f, bool pic, tags *t)
{
    uint8_t h[80];
    if (!get(f, 0, h, 80) || memcmp(h, "DSD ", 4)) return false;
    strcpy(t->f.kind, "DSF");
    t->f.channels = (int)le(h + 52, 4); t->f.rate = (int)le(h + 56, 4); t->f.bits = 1;
    if (t->f.rate > 0) t->seconds = (double)le(h + 64, 8) / t->f.rate;
    uint64_t at = le(h + 20, 8);
    if (at && at < (uint64_t)1 << 48) id3(f, (int64_t)at, pic, t);
    return t->f.rate > 0;
}

/* ---- MP3 ---- */

static bool mp3(FILE *f, bool pic, tags *t)
{
    strcpy(t->f.kind, "MP3");
    int64_t at = id3(f, 0, pic, t);
    uint8_t *b = malloc(65536);
    if (!b || seek64(f, at, SEEK_SET)) { free(b); return false; }
    size_t n = fread(b, 1, 65536, f);
    bool ok = false;
    for (size_t i = 0; i + 200 < n && !ok; i++) {
        if (b[i] != 0xFF || (b[i + 1] & 0xE6) != 0xE2) continue;   /* layer III */
        int v = b[i + 1] >> 3 & 3, br = b[i + 2] >> 4, sr = b[i + 2] >> 2 & 3;
        if (v == 1 || !br || br == 15 || sr == 3) continue;
        static const int RATE[] = { 44100, 48000, 32000 }, K1[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 }, K2[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
        int rate = RATE[sr] >> (v == 3 ? 0 : v == 2 ? 1 : 2), kbps = v == 3 ? K1[br] : K2[br], per = v == 3 ? 1152 : 576;
        size_t len = (size_t)(per / 8 * kbps * 1000 / rate + (b[i + 2] >> 1 & 1));
        if (i + len + 1 < n && (b[i + len] != 0xFF || (b[i + len + 1] & 0xE6) != 0xE2)) continue;   /* no frame after it: chance */
        bool mono = b[i + 3] >> 6 == 3;
        t->f.rate = rate; t->f.channels = mono ? 1 : 2;
        size_t x = i + 4 + (v == 3 ? (mono ? 17 : 32) : mono ? 9 : 17);
        if (x + 12 <= n && (!memcmp(b + x, "Xing", 4) || !memcmp(b + x, "Info", 4)) && b[x + 7] & 1) t->seconds = (double)be(b + x + 8, 4) * per / rate;
        else if (!seek64(f, 0, SEEK_END)) t->seconds = (double)(tell64(f) - at - (int64_t)i) * 8 / (kbps * 1000.0);
        ok = true;
    }
    free(b);
    return ok;
}

/* ---- M4A: boxes ---- */

static void ilst(const uint8_t *b, size_t n, bool pic, tags *t)
{
    for (size_t i = 0; i + 8 <= n;) {
        uint64_t len = be(b + i, 4);
        if (len < 8 || len > n - i) return;
        const uint8_t *id = b + i + 4;
        for (size_t j = i + 8; j + 16 <= i + len;) {   /* its "data"; a free one ("----") has "mean" and "name" before */
            uint64_t l = be(b + j, 4);
            if (l < 8 || l > i + len - j) break;
            if (!memcmp(b + j + 4, "data", 4) && l >= 16) {
                const uint8_t *v = b + j + 16;
                size_t m = (size_t)l - 16;
                char *s = text(v, m, 3);
                char **to = !memcmp(id, "\251nam", 4) ? &t->title : !memcmp(id, "\251ART", 4) ? &t->artist : !memcmp(id, "\251alb", 4) ? &t->album : !memcmp(id, "aART", 4) ? &t->album_artist
                          : !memcmp(id, "\251gen", 4) ? &t->genre : !memcmp(id, "\251wrt", 4) ? &t->composer : NULL;
                if (to && s) set(to, s, strlen(s));
                if (!memcmp(id, "\251day", 4) && s) year(t, s);
                if (!memcmp(id, "trkn", 4) && m >= 4) t->track = (int)be(v + 2, 2);
                if (!memcmp(id, "tmpo", 4) && m >= 2 && m <= 4) { double d = (double)be(v, (int)m); if (d >= 20 && d <= 400) t->bpm = d; }
                if (!memcmp(id, "covr", 4) && pic) picture(t, v, m, true);
                free(s);
                break;
            }
            j += l;
        }
        i += len;
    }
}

static void boxes(const uint8_t *b, size_t n, int deep, bool pic, tags *t)
{
    for (size_t i = 0; i + 8 <= n;) {
        uint64_t len = be(b + i, 4);
        if (len < 8 || len > n - i) return;
        const uint8_t *id = b + i + 4, *in = b + i + 8;
        size_t m = (size_t)len - 8;
        if (!memcmp(id, "ilst", 4)) ilst(in, m, pic, t);
        else if (deep < 8 && !memcmp(id, "meta", 4) && m > 4) boxes(in + 4, m - 4, deep + 1, pic, t);
        else if (deep < 8 && (!memcmp(id, "trak", 4) || !memcmp(id, "mdia", 4) || !memcmp(id, "minf", 4) || !memcmp(id, "stbl", 4) || !memcmp(id, "udta", 4))) boxes(in, m, deep + 1, pic, t);
        else if (!memcmp(id, "mvhd", 4) && m >= 32) { bool w = in[0] == 1; double per = (double)be(in + (w ? 20 : 12), 4); if (per > 0) t->seconds = (double)be(in + (w ? 24 : 16), w ? 8 : 4) / per; }
        else if (!memcmp(id, "stsd", 4) && m >= 8 + 36) {
            const uint8_t *e = in + 8;   /* the first entry */
            if (!memcmp(e + 4, "alac", 4) || !memcmp(e + 4, "mp4a", 4)) {
                bool alac = e[4] == 'a';
                strcpy(t->f.kind, alac ? "ALAC" : "AAC");
                t->f.channels = (int)be(e + 24, 2); t->f.rate = (int)be(e + 32, 2); t->f.bits = 0;
                if (alac && m >= 8 + 36 + 36) { t->f.bits = e[36 + 12 + 5]; t->f.channels = e[36 + 12 + 9]; t->f.rate = (int)be(e + 36 + 12 + 20, 4); }   /* its own box says it better: above 65 kHz the entry can't */
            }
        }
        i += len;
    }
}

static bool m4a(FILE *f, bool pic, tags *t)
{
    uint8_t h[16];
    int64_t at = 0;
    for (int n = 0; n < 100 && get(f, at, h, 8); n++) {
        uint64_t len = be(h, 4);
        int head = 8;
        if (len == 1) { if (!get(f, at + 8, h + 8, 8)) return false; len = be(h + 8, 8); head = 16; }
        if (!n && memcmp(h + 4, "ftyp", 4)) return false;
        if (len < (uint64_t)head || len > (uint64_t)1 << 48) return false;
        if (!memcmp(h + 4, "moov", 4)) {
            uint8_t *b = part(f, at + head, len - (uint64_t)head);
            if (b) boxes(b, (size_t)len - (size_t)head, 0, pic, t);
            free(b);
            return t->f.rate > 0;
        }
        at += (int64_t)len;
    }
    return false;
}

bool tags_read(FILE *f, const char *ext, bool pic, tags *t)
{
    memset(t, 0, sizeof *t);
    uint8_t h[4];
    if (!get(f, 0, h, 4)) return false;
    if (!strcmp(ext, "flac")) { int64_t at = id3(f, 0, pic, t); return get(f, at, h, 4) && !memcmp(h, "fLaC", 4) && flac(f, at, pic, t); }
    if (!strcmp(ext, "dsf")) return dsf(f, pic, t);
    if (!strcmp(ext, "mp3")) return mp3(f, pic, t);
    if (!strcmp(ext, "m4a") || !strcmp(ext, "alac")) return m4a(f, pic, t);
    return chunks(f, pic, t, ext);
}

void tags_free(tags *t)
{
    free(t->title); free(t->artist); free(t->album); free(t->album_artist); free(t->genre); free(t->composer); free(t->pic);
    memset(t, 0, sizeof *t);
}

/* ---- names ---- */

/* Without rate labels ("(DSD256)", "[DSD64]", "_DSD128"), underscores and doubled spaces. */
static void clean(char *s)
{
    for (char *p = s; *p; p++) if (*p == '_') *p = ' ';
    for (char *p = s; *p;) {
        size_t cut = 0;
        if (*p == '(' || *p == '[') {
            char *e = p + strcspn(p, ")]");
            for (char *q = p; *e && q < e; q++) if (!_strnicmp(q, "DSD", 3) || !_strnicmp(q, "DSF", 3) || !_strnicmp(q, "DFF", 3) || !_strnicmp(q, "SACD", 4) || !_strnicmp(q, "DoP", 3)) cut = (size_t)(e + 1 - p);
        } else if ((p == s || p[-1] == ' ') && (!_strnicmp(p, "DSD", 3) || !_strnicmp(p, "DSF", 3) || !_strnicmp(p, "DFF", 3))) {
            size_t i = 3 + (p[3] == ' '), d = i;
            while (isdigit((unsigned char)p[i])) i++;
            if (i - d >= 2 && i - d <= 4 && !isalnum((unsigned char)p[i])) cut = i;
        }
        if (cut) memmove(p, p + cut, strlen(p + cut) + 1); else p++;
    }
    char *o = s;
    for (char *p = s; *p; p++) if (*p != ' ' || (o > s && o[-1] != ' ')) *o++ = *p;
    while (o > s && (o[-1] == ' ' || o[-1] == '-')) o--;
    *o = 0;
    size_t lead = strspn(s, " -");
    memmove(s, s + lead, strlen(s + lead) + 1);
}

/* "05 - ", "1-05 ", "05. " */
static char *after_number(char *s)
{
    char *p = s, *d = p;
    while (isdigit((unsigned char)*p)) p++;
    if (p == s || p - d > 3) return s;
    if ((*p == '-' || *p == '.') && isdigit((unsigned char)p[1]) && p - d < 3) { d = ++p; while (isdigit((unsigned char)*p)) p++; if (p - d > 3) return s; }
    while (*p == ' ') p++;
    bool sign = *p && strchr("-.)", *p);
    if (sign) p++;
    if (!*p || (!sign && p[-1] != ' ') || (sign && *p != ' ')) return s;
    return p + strspn(p, " ");
}

void tags_from_name(const char *path, tags *t)
{
    char *p = strdup(path), *name = p, *folder = p + strlen(p);
    if (!p) return;
    for (char *q = p; *q; q++) if (*q == '\\' || *q == '/') name = q + 1;
    if (name > p) { name[-1] = 0; folder = p; for (char *q = p; *q; q++) if (*q == '\\' || *q == '/') folder = q + 1; }
    char *dot = strrchr(name, '.');
    if (dot && dot > name) *dot = 0;
    char *whole = strdup(name);
    clean(name); clean(folder);
    static const char *const NONE[] = { "downloads", "desktop", "documents", "music", "dsd", "sacd" };   /* not an album */
    for (size_t i = 0; i < sizeof NONE / sizeof *NONE; i++) if (!_stricmp(folder, NONE[i])) folder[0] = 0;
    name = after_number(name);
    char *a = strstr(name, " - "), *b = a ? strstr(a + 3, " - ") : NULL, *f = strstr(folder, " - ");
    if (a) { set(&t->artist, name, (size_t)(a - name)); if (b) set(&t->album, a + 3, (size_t)(b - a - 3)); }
    const char *title = b ? b + 3 : a ? a + 3 : name;
    set(&t->title, title, strlen(title));
    if (whole) set(&t->title, whole, strlen(whole));
    if (f) { set(&t->artist, folder, (size_t)(f - folder)); set(&t->album, f + 3, strlen(f + 3)); }
    set(&t->album, folder, strlen(folder));
    free(whole); free(p);
}
