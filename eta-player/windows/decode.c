/* MP3, AAC, WMA and Apple Lossless: decoded by Windows (Media Foundation). SPDX-License-Identifier: MIT
 *
 * eta-send's player reads FLAC, WAV, AIFF, DSF and DFF itself. For these, ETA Player decodes with Media
 * Foundation to a 24-bit WAV in %LOCALAPPDATA%\ETA\decoded and queues that instead. eta-send reads the
 * track due and the next into RAM as soon as they are queued, so only a few need to exist: the track
 * before the playing one, it and the next three (the decoder thread keeps them, deleting the rest).
 * ALAC comes out bit-exact (16- and 24-bit samples survive float); MP3, AAC and WMA are lossy, and the
 * window says so. ponytail: skipping ahead faster than the decoder (about 1 s a track) skips a track. */
#include "app.h"
#include <shlwapi.h>
#include "modes.h"
#include "lossy.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propsys.h>
#include <propvarutil.h>

static CRITICAL_SECTION dec_mu, dec_one;   /* dec_one: one decode at a time, none twice */
static HANDLE dec_wake;
static volatile LONG dec_gen;   /* moves on when the wanted tracks change: a decode for the old ones stops */
static wchar_t *dec_want[8];   /* the sources to keep decoded (copies: the list may change meanwhile) */
static int dec_nwant;

static bool one_of(const char *path, const char *const *exts, size_t n)
{
    char e[12];
    ext_of(path, e, sizeof e);
    for (size_t i = 0; i < n; i++) if (!strcmp(e, exts[i])) return true;
    return false;
}
bool is_mf(const char *path) { return one_of(path, (const char *const[]){ "mp3", "m4a", "aac", "wma" }, 4); }
bool is_music(const char *path) { return is_mf(path) || one_of(path, (const char *const[]){ "flac", "wav", "wave", "aif", "aiff", "aifc", "dsf", "dff" }, 8); }   /* eta_decode.c */
/* What reaches the DAC is Windows' decode of it. An .m4a holds either: until its tags are read it counts as Apple Lossless. */
bool lossy(const song *s) { return is_mf(s->path) && !s->f.bits && (s->f.kind[0] || !strstr(s->path, ".m4a")); }
/* eta-send plays stereo; Windows makes that of anything it decodes. A song not read yet gets its chance. */
bool playable(const song *s) { return is_mf(s->path) || !s->f.kind[0] || (s->f.channels == 2 && s->f.rate > 0 && (s->f.bits == 1 || s->f.bits == 16 || s->f.bits == 24 || s->f.bits == 32)); }

static uint64_t fnv(const wchar_t *s)
{
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) { h ^= (uint64_t)towlower(*s); h *= 1099511628211ULL; }
    return h;
}

static wchar_t *decoded_dir(wchar_t *out)
{
    app_file(L"decoded", out);
    CreateDirectoryW(out, NULL);
    return out;
}

static bool needs_mf(const wchar_t *p) { char u[3 * LONG_PATH]; return is_mf(utf8(p, u, sizeof u)); }

/* What eta-send is given for a track: the file itself, or its decoded WAV. */
static void queued_path(const wchar_t *src, wchar_t *out)
{
    wchar_t d[LONG_PATH];
    if (needs_mf(src)) swprintf(out, LONG_PATH + 24, L"%ls\\%016llx.wav", decoded_dir(d), (unsigned long long)fnv(src));
    else swprintf(out, LONG_PATH, L"%ls", src);
}

bool plays_as(const char *path, const char *name)   /* whether eta-send, which names a song by its file, means this one */
{
    wchar_t w[LONG_PATH];
    char u[24];
    const char *f = path;
    for (const char *c = path; *c; c++) if (*c == '/' || *c == '\\') f = c + 1;
    if (is_mf(path)) snprintf(u, sizeof u, "%016llx.wav", (unsigned long long)fnv(wide(path, w, N(w))));
    return !strcmp(is_mf(path) ? u : f, name);
}

/* src to dst, a 24-bit stereo WAV (mono doubled; ponytail: more channels keep the first two). */
static bool mf_decode(const wchar_t *src, const wchar_t *dst, const volatile LONG *gen, LONG at)
{
    const DWORD S = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    IMFSourceReader *r = NULL;
    IMFMediaType *t = NULL;
    FILE *f = NULL;
    bool ok = false;
    uint64_t frames = 0;
    UINT32 rate = 0, ch = 0;
    bool exact = false;   /* not lossy: ALAC, WMA Lossless, FLAC, PCM, float */
    if (FAILED(MFCreateSourceReaderFromURL(src, NULL, &r))) return false;
    if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(r, S, 0, &t))) {
        GUID is = { 0 };
        IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &is);
        exact = is.Data1 == 0x6C61 || is.Data1 == 0x616C6163 || is.Data1 == 0x664C6143 /* "alac" and "fLaC", as MP4 has them */ || is.Data1 == 0x163 || is.Data1 == 0xF1AC || is.Data1 == 1 || is.Data1 == 3;
        if (!gen) printf("%08lx %s\n", (unsigned long)is.Data1, exact ? "lossless" : "lossy");   /* --decode */
        IMFMediaType_Release(t);
    }
    t = NULL;
    if (FAILED(MFCreateMediaType(&t))) goto out;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_Float);
    if (FAILED(IMFSourceReader_SetCurrentMediaType(r, S, NULL, t))) goto out;
    IMFMediaType_Release(t);
    t = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(r, S, &t))) goto out;
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
    if (!rate || !ch || !(f = _wfopen(dst, L"wb"))) goto out;
    uint8_t h[44] = { 0 };
    fwrite(h, 1, sizeof h, f);
    for (;;) {
        DWORD flags = 0;
        IMFSample *s = NULL;
        IMFMediaBuffer *b = NULL;
        if ((gen && *gen != at) || FAILED(IMFSourceReader_ReadSample(r, S, 0, NULL, &flags, NULL, &s))) break;
        if (s && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b))) {
            BYTE *p;
            DWORD len;
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                const float *x = (const float *)p;
                DWORD n = len / 4 / ch;
                uint8_t *o = malloc((size_t)n * 6 + 1);
                for (DWORD i = 0; o && i < n; i++)
                    for (UINT32 c = 0; c < 2; c++) {
                        float v = x[i * ch + (ch > 1 ? c : 0)] * 8388608.0f;
                        long q = v >= 8388607.0f ? 8388607 : v <= -8388608.0f ? -8388608   /* not lrintf: MinGW's */
                               : (long)(v + (v < 0 ? -0.5f : 0.5f));                        /* doubles the time */
                        uint8_t *d = o + i * 6 + c * 3;
                        d[0] = (uint8_t)q; d[1] = (uint8_t)(q >> 8); d[2] = (uint8_t)(q >> 16);
                    }
                if (o) { fwrite(o, 6, n, f); frames += n; }
                free(o);
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
        if (s) IMFSample_Release(s);
        if (flags & MF_SOURCE_READERF_ERROR) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { ok = frames > 0; break; }
    }
    if (ok && !exact) ok = fwrite(LOSSY_MARK, 1, 8, f) == 8;   /* output.c plays it at four times its rate */
    if (ok) {   /* the header, now the length is known: PCM, 2 channels, 24-bit */
        uint32_t data = (uint32_t)(frames * 6), v[] = { 36 + data + (exact ? 0 : 8), 16, 1 | 2 << 16, rate, rate * 6, 6 | 24 << 16, data };
        memcpy(h, "RIFF", 4); memcpy(h + 4, &v[0], 4); memcpy(h + 8, "WAVEfmt ", 8); memcpy(h + 16, &v[1], 20);
        memcpy(h + 36, "data", 4); memcpy(h + 40, &v[6], 4);
        ok = !fseek(f, 0, SEEK_SET) && fwrite(h, 1, sizeof h, f) == sizeof h && !ferror(f);
    }
out:
    if (f && fclose(f)) ok = false;
    if (t) IMFMediaType_Release(t);
    IMFSourceReader_Release(r);
    if (f && !ok) DeleteFileW(dst);
    return ok;
}

/* The decoded WAV for src, made if it isn't there yet (given up if gen moves on from at). */
static void ensure_decoded(const wchar_t *src, const volatile LONG *gen, LONG at)
{
    wchar_t dst[LONG_PATH + 24], tmp[LONG_PATH + 60];
    queued_path(src, dst);
    if (!needs_mf(src)) return;
    EnterCriticalSection(&dec_one);
    if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) { LeaveCriticalSection(&dec_one); return; }
    swprintf(tmp, N(tmp), L"%ls.%lu.tmp", dst, GetCurrentThreadId());   /* never half a file under dst */
    if (!mf_decode(src, tmp, gen, at) || !MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp);
    LeaveCriticalSection(&dec_one);
}

void decode_want(const char *const *paths, int n)
{
    wchar_t w[LONG_PATH];
    EnterCriticalSection(&dec_mu);
    while (dec_nwant) free(dec_want[--dec_nwant]);
    for (int i = 0; i < n && dec_nwant < (int)N(dec_want); i++) if (is_mf(paths[i]) && (dec_want[dec_nwant] = _wcsdup(wide(paths[i], w, N(w))))) dec_nwant++;
    InterlockedIncrement(&dec_gen);
    LeaveCriticalSection(&dec_mu);
    SetEvent(dec_wake);
}

static DWORD WINAPI decoder(void *arg)
{
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;) {
        WaitForSingleObject(dec_wake, INFINITE);
        wchar_t *want[N(dec_want)], d[LONG_PATH], pat[LONG_PATH + 8], p[2 * LONG_PATH];
        static wchar_t keep[N(dec_want)][LONG_PATH + 24];
        int n;
        EnterCriticalSection(&dec_mu);
        LONG at = dec_gen;
        for (n = 0; n < dec_nwant; n++) want[n] = _wcsdup(dec_want[n]);
        LeaveCriticalSection(&dec_mu);
        for (int i = 0; i < n; i++) { if (want[i] && dec_gen == at) ensure_decoded(want[i], &dec_gen, at); free(want[i]); }
        EnterCriticalSection(&dec_mu);   /* delete what is wanted no longer, as of now */
        for (n = 0; n < dec_nwant; n++) queued_path(dec_want[n], keep[n]);
        swprintf(pat, N(pat), L"%ls\\*.wav", decoded_dir(d));
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                bool kept = false;
                swprintf(p, N(p), L"%ls\\%ls", d, fd.cFileName);
                for (int i = 0; i < n; i++) kept |= !_wcsicmp(p, keep[i]);
                if (!kept) DeleteFileW(p);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        LeaveCriticalSection(&dec_mu);
    }
    return 0;
}

typedef struct { char *cmd; wchar_t *first; LONG turn, at; double from; } play_job;
static volatile LONG first_gen;   /* moves on when another song is to play first */

/* `play files`, once the first track exists. eta-send waits for the next one's file (the decoder
 * thread makes it), so playing starts after one track's decode, not two. */
static DWORD WINAPI play_thread(void *arg)
{
    play_job *j = arg;
    if (GetFileAttributesW(j->first) == INVALID_FILE_ATTRIBUTES) {   /* eta-send would pass over it and say nothing */
        wchar_t root[LONG_PATH];
        lstrcpynW(root, j->first, LONG_PATH);
        bool away = !PathStripToRootW(root) || (PathAddBackslashW(root), GetFileAttributesW(root) == INVALID_FILE_ATTRIBUTES);
        PostMessageW(win, WM_APP_GONE, (WPARAM)j->turn, away ? DRIVE_AWAY : FILE_GONE);
        turn_done(j->turn);
        free(j->first); free(j->cmd); free(j);
        return 0;
    }
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ensure_decoded(j->first, &first_gen, j->at);
    if (j->from > 0) {   /* the file as it is now: the list may not know its length yet, or an old one */
        char u[3 * LONG_PATH];
        song *s = read_song(utf8(j->first, u, sizeof u), 0);
        j->from = place_start(j->from, s->seconds);
        song_drop(s);
    }
    free(j->first);
    run_turn(j->cmd, j->turn, j->from);
    free(j);
    return 0;
}

/* `play files` with these, starting with number `start`, `from` seconds into it. */
LONG play_files(const char *const *paths, int n, int start, double from)
{
    size_t cap = 32, at;
    wchar_t w[LONG_PATH], q[LONG_PATH + 24];
    for (int i = 0; i < n; i++) cap += strlen(paths[i]) + 3 * MAX_PATH;
    char *c = malloc(cap);
    play_job *j = calloc(1, sizeof *j);
    if (!c || !j) { free(c); free(j); return 0; }
    at = (size_t)snprintf(c, cap, "play files %d", start);
    for (int i = 0; i < n; i++) {
        c[at++] = '\t';
        if (is_mf(paths[i])) { queued_path(wide(paths[i], w, N(w)), q); utf8(q, c + at, cap - at); } else strcpy(c + at, paths[i]);
        at += strlen(c + at);
    }
    j->cmd = c;
    j->from = from;
    j->first = _wcsdup(wide(paths[start], w, N(w)));
    static uint64_t last;
    uint64_t this = j->first ? fnv(j->first) : 0;
    if (this != last) InterlockedIncrement(&first_gen);
    last = this;
    j->at = first_gen;
    j->turn = turn_take();
    LONG turn = j->turn;
    HANDLE t = j->first ? CreateThread(NULL, 0, play_thread, j, 0, NULL) : NULL;
    if (t) CloseHandle(t); else { turn_done(turn); free(j->first); free(j); free(c); }
    return turn;
}

void decode_start(void)
{
    InitializeCriticalSection(&dec_mu);
    InitializeCriticalSection(&dec_one);
    dec_wake = CreateEventW(NULL, FALSE, TRUE, NULL);   /* set: it clears what an earlier run left */
    wchar_t d[LONG_PATH], p[2 * LONG_PATH];
    WIN32_FIND_DATAW fd;
    swprintf(p, N(p), L"%ls\\*.tmp", decoded_dir(d));   /* and here what it was in the middle of, while no thread writes one */
    HANDLE h = FindFirstFileW(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { swprintf(p, N(p), L"%ls\\%ls", d, fd.cFileName); DeleteFileW(p); } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    HANDLE t = CreateThread(NULL, 0, decoder, NULL, 0, NULL);
    if (t) CloseHandle(t);
}

int decode_check(const wchar_t *from, const wchar_t *to)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    return mf_decode(from, to, NULL, 0) ? 0 : 1;
}

/* ---- what Windows knows of a file ---- */

/* PKEY_...: their names are only in some versions of MinGW's libraries. */
#define MUSIC { 0x56A3372E, 0xCE9C, 0x11D2, { 0x9F, 0x0E, 0x00, 0x60, 0x97, 0xC6, 0x86, 0xF6 } }
static const PROPERTYKEY TITLE = { { 0xF29F85E0, 0x4FF9, 0x1068, { 0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9 } }, 2 }, ARTIST = { MUSIC, 2 }, ALBUM = { MUSIC, 4 }, YEAR = { MUSIC, 5 }, TRACK = { MUSIC, 7 }, GENRE = { MUSIC, 11 },
    ALBUM_ARTIST = { MUSIC, 13 }, COMPOSER = { { 0x64440492, 0x4C8B, 0x11D1, { 0x8B, 0x70, 0x08, 0x00, 0x36, 0xB1, 0x1A, 0x03 } }, 19 }, TEMPO = { MUSIC, 35 };
#undef MUSIC
/* Several values stand as "Jazz; Fusion". Without tabs and line breaks: library.txt has one line for each song. False: it has none. */
static bool property(IPropertyStore *p, const PROPERTYKEY *k, char *out, size_t cap)
{
    PROPVARIANT v = { 0 };
    wchar_t w[500] = L"";
    out[0] = 0;
    if (FAILED(IPropertyStore_GetValue(p, k, &v))) return false;
    if (v.vt == VT_LPWSTR && v.pwszVal) swprintf(w, N(w), L"%.490ls", v.pwszVal);
    else if (v.vt == VT_UI4) swprintf(w, N(w), L"%lu", v.ulVal);
    else if (v.vt == (VT_VECTOR | VT_LPWSTR)) for (ULONG i = 0; i < v.calpwstr.cElems; i++) {
        size_t n = wcslen(w), l = wcslen(v.calpwstr.pElems[i]);
        if (n + l + 3 > N(w)) break;
        bool twice = false;   /* a file may have the artist in two places */
        for (ULONG k = 0; k < i; k++) twice |= !wcscmp(v.calpwstr.pElems[k], v.calpwstr.pElems[i]);
        if (twice) continue;
        swprintf(w + n, N(w) - n, L"%ls%ls", n ? L"; " : L"", v.calpwstr.pElems[i]);
    }
    PropVariantClear(&v);
    wchar_t *s = w, *e = w + wcslen(w);
    for (wchar_t *c = w; *c; c++) if (*c < L' ') *c = L' ';
    while (*s == L' ') s++;
    while (e > s && e[-1] == L' ') *--e = 0;
    return *utf8(s, out, cap);
}
static void fill_in(IPropertyStore *p, const PROPERTYKEY *k, char **to) { char u[1600]; if (!*to && property(p, k, u, sizeof u)) *to = _strdup(u); }

/* For what eta_tags_read can't read, as WMA and AAC: format, length and the tags that are missing. False: Windows can't read it either. */
bool ask_windows(const char *path, tags *t)
{
    static const struct { const GUID *is; const char *kind; bool lossless; } KINDS[] = { { &MFAudioFormat_MP3, "MP3", false }, { &MFAudioFormat_AAC, "AAC", false }, { &MFAudioFormat_WMAudioV8, "WMA", false },
        { &MFAudioFormat_WMAudioV9, "WMA", false }, { &MFAudioFormat_WMAudio_Lossless, "WMA", true }, { &MFAudioFormat_ALAC, "ALAC", true }, { &MFAudioFormat_FLAC, "FLAC", true } };
    const DWORD S = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, ALL = (DWORD)MF_SOURCE_READER_MEDIASOURCE;
    wchar_t w[LONG_PATH];
    IMFSourceReader *r = NULL;
    IMFMediaType *m = NULL;
    IPropertyStore *p = NULL;
    PROPVARIANT v = { 0 };
    GUID is;
    UINT32 rate = 0, ch = 0, bits = 0, bytes = 0;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(MFCreateSourceReaderFromURL(wide(path, w, N(w)), NULL, &r))) goto out;
    if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(r, S, 0, &m))) {
        IMFMediaType_GetUINT32(m, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        IMFMediaType_GetUINT32(m, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
        IMFMediaType_GetUINT32(m, &MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
        IMFMediaType_GetUINT32(m, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bytes);
        if (rate && SUCCEEDED(IMFMediaType_GetGUID(m, &MF_MT_SUBTYPE, &is)))
            for (size_t i = 0; i < N(KINDS); i++) if (IsEqualGUID(&is, KINDS[i].is)) { strcpy(t->f.kind, KINDS[i].kind); t->f.bits = KINDS[i].lossless ? (int)bits : 0; }
        IMFMediaType_Release(m);
    }
    if (!rate) goto out;
    t->f.rate = (int)rate; t->f.channels = (int)ch;
    if (!t->f.bits && !t->kbps && bytes < 1250000) t->kbps = (int)(bytes * 8 / 1000);   /* to know the better of two copies */
    if (SUCCEEDED(IMFSourceReader_GetPresentationAttribute(r, ALL, &MF_PD_DURATION, &v)) && v.vt == VT_UI8) t->seconds = (double)v.uhVal.QuadPart / 1e7;
    PropVariantClear(&v);
    if (SUCCEEDED(IMFSourceReader_GetServiceForStream(r, ALL, &MF_PROPERTY_HANDLER_SERVICE, &IID_IPropertyStore, (void **)&p)) && p) {
        char u[1600];
        fill_in(p, &TITLE, &t->title); fill_in(p, &ARTIST, &t->artist); fill_in(p, &ALBUM, &t->album); fill_in(p, &ALBUM_ARTIST, &t->album_artist); fill_in(p, &GENRE, &t->genre); fill_in(p, &COMPOSER, &t->composer);
        if (!t->year && property(p, &YEAR, u, sizeof u)) { int d = eta_date(u); t->year = d / 10000; t->day = d % 10000; }
        if (!t->track && property(p, &TRACK, u, sizeof u)) t->track = atoi(u);
        if (!t->bpm && property(p, &TEMPO, u, sizeof u)) { double b = atof(u); if (b >= 20 && b <= 400) t->bpm = b; }
        IPropertyStore_Release(p);
    }
out:
    if (r) IMFSourceReader_Release(r);
    if (SUCCEEDED(com)) CoUninitialize();
    return rate > 0;
}

/* Reads the part of the file with that minute, only so that Windows has it in memory: one file after the other, in one go, so that a hard disk need not jump between the songs that are heard side by side. */
static void fetch(const wchar_t *path, double seconds)
{
    static SRWLOCK disk = SRWLOCK_INIT;
    enum { PIECE = 1 << 20 };
    LARGE_INTEGER size, at;
    DWORD got;
    char *b = malloc(PIECE);
    AcquireSRWLockExclusive(&disk);
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (b && h != INVALID_HANDLE_VALUE && seconds > 0 && GetFileSizeEx(h, &size)) {
        double left = fmin((double)size.QuadPart * fmin(1, 62 / seconds), 1e8);
        at.QuadPart = (LONGLONG)((double)size.QuadPart * fmax(0, fmin(seconds / 4, seconds - 60)) / seconds);
        if (SetFilePointerEx(h, at, NULL, FILE_BEGIN)) while (left > 0 && ReadFile(h, b, (DWORD)fmin(left, PIECE), &got, NULL) && got) left -= got;
    }
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    ReleaseSRWLockExclusive(&disk);
    free(b);
}

/* A minute of the song from its first quarter on, mono at 22050 Hz, for its tempo and its key. Windows can't read DSF, DFF and AIFF. */
void listen_to(const char *path, double seconds, double *bpm, int *key)
{
    *bpm = 0; *key = NO_KEY;
    const DWORD S = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    enum { MOST = 60 * 22050 };
    wchar_t w[LONG_PATH];
    IMFSourceReader *r = NULL;
    IMFMediaType *t = NULL;
    UINT32 rate = 0, ch = 0;
    double sum = 0, part = 0;
    int n = 0, in = 0;
    float *x = malloc(MOST * sizeof *x);
    if (x) fetch(wide(path, w, N(w)), seconds);
    if (!x || FAILED(MFCreateSourceReaderFromURL(wide(path, w, N(w)), NULL, &r))) { free(x); return; }
    if (FAILED(MFCreateMediaType(&t))) goto out;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_Float);
    if (FAILED(IMFSourceReader_SetCurrentMediaType(r, S, NULL, t))) goto out;
    IMFMediaType_Release(t);
    t = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(r, S, &t))) goto out;
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
    if (rate < 22050 || !ch) goto out;
    double from = fmin(seconds / 4, seconds - 60);
    if (from > 0) {
        PROPVARIANT p = { .vt = VT_I8 };
        p.hVal.QuadPart = (LONGLONG)(from * 1e7);
        IMFSourceReader_SetCurrentPosition(r, &GUID_NULL, &p);
    }
    while (n < MOST) {
        DWORD flags = 0, len;
        IMFSample *s = NULL;
        IMFMediaBuffer *b = NULL;
        BYTE *p;
        if (FAILED(IMFSourceReader_ReadSample(r, S, 0, NULL, &flags, NULL, &s))) break;
        if (s && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b))) {
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                const float *f = (const float *)p;
                for (DWORD i = 0; i < len / 4 / ch && n < MOST; i++) {   /* the mean of what falls into each new sample: good enough for a beat */
                    for (UINT32 c = 0; c < ch; c++) sum += f[i * ch + c];
                    in++;
                    if ((part += 22050) >= rate) { x[n++] = (float)(sum / in / ch); sum = 0; in = 0; part -= rate; }
                }
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
        if (s) IMFSample_Release(s);
        if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) break;
    }
    *bpm = tempo_of(x, n);
    *key = eta_key(x, n);
out:
    if (t) IMFMediaType_Release(t);
    IMFSourceReader_Release(r);
    free(x);
}
