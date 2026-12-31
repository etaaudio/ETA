/* A music file's tags, length, format and cover, from its own bytes: FLAC, WAV, AIFF, DSF, DFF, MP3, M4A and WMA. Part of LibraryCore.c.
 * Every size in a file is checked against what was read, as files come from anywhere. SPDX-License-Identifier: MIT */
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

typedef eta_tags tags;
typedef struct { FILE *f; int64_t at; size_t n; uint8_t b[32 << 10]; } source;   /* b: the last 32 KB asked for. On a NAS every read is a way there and back, and most files need only one or two */

enum { MOST_TAG = 24 << 20 };   /* a cover of more is none */

static uint64_t be(const uint8_t *p, int n) { uint64_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static uint64_t le(const uint8_t *p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; }

static bool get(source *f, int64_t at, void *to, size_t n)
{
    if (at < 0) return false;
    if (at < f->at || (uint64_t)(at - f->at) + n > f->n) {
        if (seek64(f->f, at, SEEK_SET)) return false;
        if (n > sizeof f->b) return fread(to, 1, n, f->f) == n;
        f->at = at; f->n = fread(f->b, 1, sizeof f->b, f->f);
        if (n > f->n) return false;
    }
    memcpy(to, f->b + (at - f->at), n);
    return true;
}

/* n bytes from the file, with a 0 after them; NULL if they aren't there. */
static uint8_t *part(source *f, int64_t at, uint64_t n)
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

/* Two digits from 1 to `most`, after a separator or none; 0: something else. */
static int two(const char **s, int most)
{
    const char *p = *s;
    if (*p == '-' || *p == '/' || *p == '.') p++;
    if (!isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1])) return 0;
    int n = (p[0] - '0') * 10 + p[1] - '0';
    *s = p + 2;
    return n <= most ? n : 0;
}
int eta_date(const char *s)
{
    int y = 0, i = 0;
    for (; i < 4 && isdigit((unsigned char)s[i]); i++) y = y * 10 + s[i] - '0';
    if (y < 1000) return 0;   /* "77" or "unknown" is as if it weren't there */
    s += 4;
    int m = two(&s, 12), d = m ? two(&s, 31) : 0;
    return y * 10000 + (m == 1 && d == 1 ? 0 : m * 100 + d);
}
void eta_date_name(int y, int day, char *out)
{
    static const char M[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int m = day / 100, d = day % 100;
    if (m < 1 || m > 12) snprintf(out, 24, "%d", y); else if (!d) snprintf(out, 24, "%.3s %d", M + 3 * (m - 1), y); else snprintf(out, 24, "%.3s %d, %d", M + 3 * (m - 1), d, y);
}
static void year(tags *t, const char *s) { int d = eta_date(s); if (!t->year) { t->year = d / 10000; t->day = d % 10000; } else if (!t->day && d / 10000 == t->year) t->day = d % 10000; }
static void other(tags *t, int which, int date) { if (t->others[which] % 10000 == 0) t->others[which] = date; }
static void original(tags *t, const char *s)
{
    int d = eta_date(s);
    if (!d) return;
    other(t, 0, d);
    if (!t->original || (t->original % 10000 == 0 && t->original / 10000 == d / 10000)) t->original = d;
}
bool eta_chosen_cover(const uint8_t *b, size_t n)   /* a comment right at the start: in JPEG a segment, in PNG a chunk behind the first one */
{
    static const char MARK[] = "ETA chosen cover";
    return (n >= 22 && !memcmp(b, "\xFF\xD8\xFF\xFE\0\x12", 6) && !memcmp(b + 6, MARK, 16)) || (n >= 65 && !memcmp(b, "\x89PNG", 4) && !memcmp(b + 37, "tEXtComment", 12) && !memcmp(b + 49, MARK, 16));
}
int eta_first_out(const tags *t) { int own = t->year * 10000 + t->day; return !t->original || (t->original % 10000 == 0 && t->original / 10000 == t->year) ? own : t->original; }
static void dates(tags *t)   /* the year stays the main one's; another date of that year may know the day */
{
    for (int i = 0; i < 2; i++) {
        int y = t->others[i] / 10000, d = t->others[i] % 10000;
        if (!t->year) t->year = y;
        if (t->year == y && !t->day) t->day = d;
    }
    if (t->year && !t->day && t->others[2] != 101) t->day = t->others[2];
}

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
    else if (k == 12 && (!_strnicmp(s, "ORIGINALDATE", 12) || !_strnicmp(s, "ORIGINALYEAR", 12))) original(t, w);
    else if (k == 11 && !_strnicmp(s, "RELEASEDATE", 11)) other(t, 1, eta_date(w));
    else if (k == 11 && !_strnicmp(s, "TRACKNUMBER", 11)) t->track = atoi(w);
    else if ((k == 3 && !_strnicmp(s, "BPM", 3)) || (k == 5 && !_strnicmp(s, "TEMPO", 5))) tempo(t, w);
}

static bool flac(source *f, int64_t at, bool pic, tags *t)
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

/* The genres that old programs write as a number, from 0: 80 in ID3, and those Winamp added. */
static const char *numbered(int n)
{
    static const char *const G[] = { "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop", "Jazz", "Metal", "New Age", "Oldies", "Other", "Pop", "R&B", "Rap", "Reggae", "Rock", "Techno", "Industrial",
        "Alternative", "Ska", "Death Metal", "Pranks", "Soundtrack", "Euro-Techno", "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk", "Fusion", "Trance", "Classical", "Instrumental", "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise",
        "Alternative Rock", "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop", "Instrumental Rock", "Ethnic", "Gothic", "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance", "Dream", "Southern Rock", "Comedy",
        "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk", "Jungle", "Native US", "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi", "Tribal", "Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock",
        "Folk", "Folk-Rock", "National Folk", "Swing", "Fast Fusion", "Bebop", "Latin", "Revival", "Celtic", "Bluegrass", "Avantgarde", "Gothic Rock", "Progressive Rock", "Psychedelic Rock", "Symphonic Rock", "Slow Rock", "Big Band", "Chorus", "Easy Listening", "Acoustic",
        "Humour", "Speech", "Chanson", "Opera", "Chamber Music", "Sonata", "Symphony", "Booty Bass", "Primus", "Porn Groove", "Satire", "Slow Jam", "Club", "Tango", "Samba", "Folklore", "Ballad", "Power Ballad", "Rhythmic Soul", "Freestyle",
        "Duet", "Punk Rock", "Drum Solo", "A Cappella", "Euro-House", "Dance Hall", "Goa", "Drum & Bass", "Club-House", "Hardcore Techno", "Terror", "Indie", "BritPop", "Afro-Punk", "Polsk Punk", "Beat", "Christian Gangsta Rap", "Heavy Metal", "Black Metal", "Crossover",
        "Contemporary Christian", "Christian Rock", "Merengue", "Salsa", "Thrash Metal", "Anime", "JPop", "Synthpop", "Abstract", "Art Rock", "Baroque", "Bhangra", "Big Beat", "Breakbeat", "Chillout", "Downtempo", "Dub", "EBM", "Eclectic", "Electro",
        "Electroclash", "Emo", "Experimental", "Garage", "Global", "IDM", "Illbient", "Industro-Goth", "Jam Band", "Krautrock", "Leftfield", "Lounge", "Math Rock", "New Romantic", "Nu-Breakz", "Post-Punk", "Post-Rock", "Psytrance", "Shoegaze", "Space Rock",
        "Trop Rock", "World Music", "Neoclassical", "Audiobook", "Audio Theatre", "Neue Deutsche Welle", "Podcast", "Indie Rock", "G-Funk", "Dubstep", "Garage Rock", "Psybient" };
    return n >= 0 && n < (int)(sizeof G / sizeof *G) ? G[n] : NULL;
}
static void genre(tags *t, const char *s)   /* "(17)Rock", "(17)", "17" or "Rock" */
{
    const char *n = s + (*s == '('), *e = n + strspn(n, "0123456789"), *v = s;
    if (e > n && e - n < 4 && (*s == '(' ? *e == ')' : !*e)) v = *s == '(' && e[1] ? e + 1 : numbered(atoi(n));
    if (v) set(&t->genre, v, strlen(v));
}

/* A text frame as UTF-8: enc 0 Latin-1, 1 UTF-16 with a mark, 2 UTF-16BE, 3 UTF-8, 4 UTF-16LE (WMA: its first letter is no mark). The first of several values. */
static char *text(const uint8_t *b, size_t n, int enc)
{
    char *o = malloc(3 * n + 1), *p = o;
    if (!o) return NULL;
    if (enc == 3) { size_t l = 0; while (l < n && b[l]) l++; memcpy(o, b, l); o[l] = 0; return o; }
    bool big = enc == 2;
    if (enc == 1 && n >= 2 && (b[0] | b[1] << 8) != 0xFEFF && b[0] == 0xFE) big = true;
    size_t i = n >= 2 && (((enc == 1 || enc == 4) && b[0] == 0xFF && b[1] == 0xFE) || (enc == 1 && b[0] == 0xFE && b[1] == 0xFF)) ? 2 : 0;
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
                if (i == 4) genre(t, s); else set((char **)((char *)t + TEXT[i].at), s, strlen(s));
            }
        if (!strcmp(id, "TRCK") || !strcmp(id, "TRK")) { if (!t->track) t->track = atoi(s); }
        if (!strcmp(id, "TBPM") || !strcmp(id, "TBP")) tempo(t, s);
        if (!strcmp(id, "TYER") || !strcmp(id, "TDRC") || !strcmp(id, "TYE")) year(t, s);
        if (!strcmp(id, "TDOR") || !strcmp(id, "TORY") || !strcmp(id, "TOR")) original(t, s);
        if (!strcmp(id, "TDRL")) other(t, 1, eta_date(s));
        if (!strcmp(id, "TDAT") || !strcmp(id, "TDA")) { const char *p = s; int d = two(&p, 31), m = two(&p, 12); if (d && m) other(t, 2, m * 100 + d); }   /* 1708: August 17 */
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
static int64_t id3(source *f, int64_t at, bool pic, tags *t)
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

static bool chunks(source *f, bool pic, tags *t)
{
    uint8_t h[64];
    if (!get(f, 0, h, 16)) return false;
    bool dff = !memcmp(h, "FRM8", 4), wav = !memcmp(h, "RIFF", 4) || !memcmp(h, "RF64", 4), aif = !memcmp(h, "FORM", 4);
    if (!dff && !wav && !aif) return false;
    strcpy(t->f.kind, dff ? "DFF" : wav ? "WAV" : "AIFF");
    int head = dff ? 12 : 8;
    int64_t at = dff ? 16 : 12;
    uint64_t data = 0;
    int align = 0;
    char *own[2] = { NULL, NULL };   /* a DFF's title and artist, for one without the other tag: that has them better, and may come later */
    for (int n = 0; n < 200 && get(f, at, h, (size_t)head); n++) {
        uint64_t len = dff ? be(h + 4, 8) : wav ? le(h + 4, 4) : be(h + 4, 4);
        char id[5] = "";
        memcpy(id, h, 4);
        int64_t in = at + head;
        if (dff && !strcmp(id, "PROP")) { at = in + 4; continue; }   /* step into it: "SND " then its own chunks */
        if (dff && !strcmp(id, "FS  ") && get(f, in, h, 4)) { t->f.rate = (int)be(h, 4); t->f.bits = 1; }
        if (dff && !strcmp(id, "CHNL") && get(f, in, h, 2)) t->f.channels = (int)be(h, 2);
        if (dff && !strcmp(id, "DSD ") && t->f.rate) t->seconds = (double)len * 8 / (t->f.channels ? t->f.channels : 2) / t->f.rate;
        if (wav && !strcmp(id, "fmt ") && len >= 16 && get(f, in, h, 16)) { t->f.channels = (int)le(h + 2, 2); t->f.rate = (int)le(h + 4, 4); align = (int)le(h + 12, 2); t->f.bits = (int)le(h + 14, 2); }
        if (wav && !strcmp(id, "data")) data = len;
        if (aif && !strcmp(id, "COMM") && len >= 18 && get(f, in, h, 18)) {
            t->f.channels = (int)be(h, 2); t->f.bits = (int)be(h + 6, 2);
            int e = (int)(be(h + 8, 2) & 0x7FFF) - 16383;   /* an 80-bit float */
            t->f.rate = e >= 0 && e < 31 ? (int)(be(h + 10, 8) >> (63 - e)) : 0;
            if (t->f.rate) t->seconds = (double)be(h + 2, 4) / t->f.rate;
        }
        if (!_stricmp(id, "ID3 ")) id3(f, in, pic, t);
        if (dff && !strcmp(id, "DIIN")) { at = in; continue; }   /* step into it too: DITI is a title, DIAR an artist, after their length */
        if (dff && len > 4 && len < 4096 && (!strcmp(id, "DITI") || !strcmp(id, "DIAR"))) {
            uint8_t *b = part(f, in, len);
            uint64_t l = b ? be(b, 4) : 0;
            char *s = b ? text(b + 4, (size_t)(l < len - 4 ? l : len - 4), 0) : NULL;
            if (s) set(&own[id[2] == 'A'], s, strlen(s));
            free(s); free(b);
        }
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
    for (int i = 0; i < 2; i++) if (own[i]) { set(i ? &t->artist : &t->title, own[i], strlen(own[i])); free(own[i]); }
    if (wav && align && t->f.rate) t->seconds = (double)data / align / t->f.rate;
    return t->f.rate > 0;
}

static bool dsf(source *f, bool pic, tags *t)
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

static int average(int64_t bytes, double seconds) { double k = (double)bytes * 8 / seconds / 1000; return k > 0 && k < 1e6 ? (int)(k + .5) : 0; }

static bool mp3(source *f, bool pic, tags *t)
{
    strcpy(t->f.kind, "MP3");
    int64_t at = id3(f, 0, pic, t);
    uint8_t *b = malloc(65536);
    if (!b || seek64(f->f, at, SEEK_SET)) { free(b); return false; }
    size_t n = fread(b, 1, 65536, f->f);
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
        else if (!seek64(f->f, 0, SEEK_END)) t->seconds = (double)(tell64(f->f) - at - (int64_t)i) * 8 / (kbps * 1000.0);
        if (t->seconds > 0 && !seek64(f->f, 0, SEEK_END)) t->kbps = average(tell64(f->f) - at - (int64_t)i, t->seconds);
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
                if (!memcmp(id, "gnre", 4) && m >= 2 && numbered((int)be(v, 2) - 1)) set(&t->genre, numbered((int)be(v, 2) - 1), strlen(numbered((int)be(v, 2) - 1)));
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

static bool m4a(source *f, bool pic, tags *t)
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
            if (!t->f.bits && t->seconds > 0 && !seek64(f->f, 0, SEEK_END)) t->kbps = average(tell64(f->f) - (int64_t)len, t->seconds);   /* the picture is in this box, too */
            return t->f.rate > 0;
        }
        at += (int64_t)len;
    }
    return false;
}

/* ---- WMA (ASF): objects of a GUID, a size and what is in them; numbers are little-endian, text is UTF-16 ---- */

static bool is_guid(const uint8_t *b, const char *g) { return !memcmp(b, g, 16); }
static int64_t least64(int64_t a, int64_t b) { return a < b ? a : b; }

/* One entry: type 0 text, 1 bytes, 2 yes or no, 3 to 5 numbers of 4, 8 and 2 bytes. */
static void asf_entry(source *f, const char *name, int type, int64_t at, uint64_t n, bool pic, tags *t)
{
    static const struct { const char *name, *as; } AS[] = { { "WM/AlbumTitle", "ALBUM" }, { "WM/AlbumArtist", "ALBUMARTIST" }, { "WM/Composer", "COMPOSER" }, { "WM/Year", "DATE" }, { "WM/OriginalReleaseYear", "ORIGINALYEAR" },
        { "WM/OriginalReleaseTime", "ORIGINALDATE" }, { "WM/TrackNumber", "TRACKNUMBER" }, { "WM/BeatsPerMinute", "BPM" }, { "Title", "TITLE" }, { "Author", "ARTIST" }, { "WM/Genre", "GENRE" } };
    if (!_stricmp(name, "WM/Picture")) {
        uint8_t *b = pic && type == 1 && n > 9 ? part(f, at, n) : NULL;
        size_t i = 5;
        for (int k = 0; b && k < 2; k++, i += 2) while (i + 2 <= n && (b[i] || b[i + 1])) i += 2;   /* its type and a remark */
        if (b && i < n && le(b + 1, 4) <= n - i) picture(t, b + i, (size_t)le(b + 1, 4), b[0] == 3);
        free(b);
        return;
    }
    for (size_t k = 0; k < sizeof AS / sizeof *AS; k++) if (!_stricmp(name, AS[k].name)) {
        uint8_t *b = n && n <= 65536 ? part(f, at, n) : NULL;
        char num[24], *v = NULL;
        if (b && type == 0) v = text(b, (size_t)n, 4);
        else if (b && type >= 3 && type <= 5) { snprintf(num, sizeof num, "%llu", (unsigned long long)le(b, n > 8 ? 8 : (int)n)); v = strdup(num); }
        if (v && !strcmp(AS[k].as, "GENRE")) genre(t, v);
        else if (v) {
            size_t a = strlen(AS[k].as), l = strlen(v);
            char *c = malloc(a + l + 2);
            if (c) { memcpy(c, AS[k].as, a); c[a] = '='; memcpy(c + a + 1, v, l + 1); comment(t, c, a + 1 + l); free(c); }
        }
        free(v); free(b);
        return;
    }
}
/* The objects from at to end. deep: within the extension. */
static void asf_objects(source *f, int64_t at, int64_t end, bool deep, bool pic, tags *t)
{
    uint8_t h[24], b[80];
    for (int many = 0; many < 1000 && end - at >= 24 && get(f, at, h, 24); many++) {
        uint64_t size = le(h + 16, 8);
        if (size < 24 || size > (uint64_t)(end - at)) return;
        int64_t in = at + 24, to = at + (int64_t)size;
        at = to;
        if (is_guid(h, "\xA1\xDC\xAB\x8C\x47\xA9\xCF\x11\x8E\xE4\x00\xC0\x0C\x20\x53\x65")) {   /* the file */
            if (to - in >= 64 && get(f, in, b, 64)) { t->seconds = (double)le(b + 40, 8) / 1e7 - (double)le(b + 56, 8) / 1e3; if (!(t->seconds > 0 && t->seconds < 1e7)) t->seconds = 0; }
        } else if (is_guid(h, "\x91\x07\xDC\xB7\xB7\xA9\xCF\x11\x8E\xE6\x00\xC0\x0C\x20\x53\x65")) {   /* a stream: the sound */
            if (to - in < 70 || !get(f, in, b, 70) || !is_guid(b, "\x40\x9E\x69\xF8\x4D\x5B\xCF\x11\xA8\xFD\x00\x80\x5F\x5C\x44\x2B") || t->f.rate) continue;
            uint64_t rate = le(b + 58, 4);
            if (!rate || rate > 1000000) continue;
            strcpy(t->f.kind, "WMA");
            t->f.rate = (int)rate; t->f.channels = (int)le(b + 56, 2); t->f.bits = le(b + 54, 2) == 0x163 ? (int)le(b + 68, 2) : 0;   /* WMA Lossless has bits */
            if (!t->f.bits) t->kbps = (int)((le(b + 62, 4) + 62) / 125 % 100000);
        } else if (is_guid(h, "\x33\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C")) {   /* title and artist */
            if (to - in < 10 || !get(f, in, b, 10)) continue;
            int64_t a = in + 10, n = (int64_t)le(b, 2), m = (int64_t)le(b + 2, 2);
            if (n + m > to - a) continue;
            asf_entry(f, "Title", 0, a, (uint64_t)n, pic, t);
            asf_entry(f, "Author", 0, a + n, (uint64_t)m, pic, t);
        } else if (!deep && is_guid(h, "\xB5\x03\xBF\x5F\x2E\xA9\xCF\x11\x8E\xE3\x00\xC0\x0C\x20\x53\x65")) {   /* the extension: more objects */
            if (to - in > 22) asf_objects(f, in + 22, to, true, pic, t);
        } else {   /* names and values; in the library (big pictures) also the language and the stream */
            bool lib = is_guid(h, "\xEA\xCB\xF8\xC5\xAF\x5B\x77\x48\x84\x67\xAA\x8C\x44\xFA\x4C\xCA");
            if ((!lib && !is_guid(h, "\x40\xA4\xD0\xD2\x07\xE3\xD2\x11\x97\xF0\x00\xA0\xC9\x5E\xA8\x50")) || !get(f, in, b, 2)) continue;
            int64_t a = in + 2;
            for (int k = (int)le(b, 2); k > 0; k--) {
                uint8_t e[12], w[80] = { 0 };
                if (!get(f, a, e, lib ? 12 : 2)) break;
                int64_t l = (int64_t)le(e + (lib ? 4 : 0), 2), name = a + (lib ? 12 : 2), v = name + l + (lib ? 0 : 4);
                if (v > to || !get(f, name, w, (size_t)least64(l, 78)) || (!lib && !get(f, name + l, e, 4))) break;
                int type = (int)le(e + (lib ? 6 : 0), 2);
                uint64_t n = lib ? le(e + 8, 4) : le(e + 2, 2);
                if (n > (uint64_t)(to - v)) break;
                char *s = text(w, 78, 4);
                if (s) asf_entry(f, s, type, v, n, pic, t);
                free(s);
                a = v + (int64_t)n;
            }
        }
    }
}
static bool wma(source *f, bool pic, tags *t)
{
    uint8_t h[30];
    if (!get(f, 0, h, 30) || !is_guid(h, "\x30\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C")) return false;
    uint64_t size = le(h + 16, 8);
    asf_objects(f, 30, size < (uint64_t)1 << 40 ? (int64_t)size : (int64_t)1 << 40, false, pic, t);
    return t->f.rate > 0;
}

static bool read_as(source *f, const char *ext, bool pic, tags *t)
{
    uint8_t h[4];
    if (!get(f, 0, h, 4)) return false;
    if (!strcmp(ext, "flac")) {   /* some have the other tag in front: its own counts, that has what is missing */
        tags none = { 0 };
        int64_t at = memcmp(h, "ID3", 3) ? 0 : id3(f, 0, false, &none);
        eta_tags_free(&none);
        bool ok = get(f, at, h, 4) && !memcmp(h, "fLaC", 4) && flac(f, at, pic, t);
        if (at) id3(f, 0, pic, t);
        return ok;
    }
    if (!strcmp(ext, "dsf")) return dsf(f, pic, t);
    if (!strcmp(ext, "mp3")) return mp3(f, pic, t);
    if (!strcmp(ext, "m4a") || !strcmp(ext, "alac")) return m4a(f, pic, t);
    if (!strcmp(ext, "wma")) return wma(f, pic, t);
    return chunks(f, pic, t);
}
bool eta_tags_read(FILE *file, const char *ext, bool pic, tags *t)
{
    memset(t, 0, sizeof *t);
    source *f = malloc(sizeof *f);
    if (!f) return false;
    f->f = file; f->at = 0; f->n = 0;
    setvbuf(file, NULL, _IONBF, 0);   /* `source` does that */
    bool ok = read_as(f, ext, pic, t);
    dates(t);
    free(f);
    return ok;
}
void eta_tags_free(tags *t)
{
    free(t->title); free(t->artist); free(t->album); free(t->album_artist); free(t->genre); free(t->composer); free(t->pic);
    memset(t, 0, sizeof *t);
}

/* ---- names ---- */

/* Without rate labels ("(DSD256)", "[DSD64]", "_DSD128"), underscores and doubled spaces. */
void eta_clean(char *s)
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

void eta_tags_from_name(const char *path, tags *t)
{
    char *p = strdup(path), *name = p, *folder = p + strlen(p);
    if (!p) return;
    for (char *q = p; *q; q++) if (*q == '\\' || *q == '/') name = q + 1;
    if (name > p) { name[-1] = 0; folder = p; for (char *q = p; *q; q++) if (*q == '\\' || *q == '/') folder = q + 1; }
    char *dot = strrchr(name, '.');
    if (dot && dot > name) *dot = 0;
    char *whole = strdup(name);
    eta_clean(name); eta_clean(folder);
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
