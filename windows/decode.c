/* MP3, AAC, WMA and Apple Lossless: decoded by Windows (Media Foundation). SPDX-License-Identifier: MIT
 *
 * eta-send's player reads FLAC, WAV, AIFF, DSF and DFF itself. For these, ETA Player decodes with Media
 * Foundation to a 24-bit WAV in %LOCALAPPDATA%\ETA\decoded and queues that instead. eta-send reads the
 * track due and the next into RAM as soon as they are queued, so only a few need to exist: the track
 * before the playing one, it and the next three (the decoder thread keeps them, deleting the rest).
 * ALAC comes out bit-exact (16- and 24-bit samples survive float); MP3, AAC and WMA are lossy, and the
 * window says so. ponytail: skipping ahead faster than the decoder (about 1 s a track) skips a track. */
#include "app.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>

static CRITICAL_SECTION dec_mu, dec_one;   /* dec_one: one decode at a time, none twice */
static HANDLE dec_wake;
static volatile LONG dec_gen;   /* moves on when the wanted tracks change: a decode for the old ones stops */
static wchar_t *dec_want[8];   /* the sources to keep decoded (copies: the playlist may change meanwhile) */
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
    if (FAILED(MFCreateSourceReaderFromURL(src, NULL, &r))) return false;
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
    if (ok) {   /* the header, now the length is known: PCM, 2 channels, 24-bit */
        uint32_t data = (uint32_t)(frames * 6), v[] = { 36 + data, 16, 1 | 2 << 16, rate, rate * 6, 6 | 24 << 16, data };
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

typedef struct { char *cmd; wchar_t *first; } play_job;

/* `play files`, once the first track exists. eta-send waits for the next one's file (the decoder
 * thread makes it), so playing starts after one track's decode, not two. */
static DWORD WINAPI play_thread(void *arg)
{
    play_job *j = arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ensure_decoded(j->first, NULL, 0);
    free(j->first);
    run_now(j->cmd);
    free(j);
    return 0;
}

/* `play files` with these, starting with number `start`. */
void play_files(const char *const *paths, int n, int start)
{
    size_t cap = 32, at;
    wchar_t w[LONG_PATH], q[LONG_PATH + 24];
    for (int i = 0; i < n; i++) cap += strlen(paths[i]) + 3 * MAX_PATH;
    char *c = malloc(cap);
    play_job *j = calloc(1, sizeof *j);
    if (!c || !j) { free(c); free(j); return; }
    at = (size_t)snprintf(c, cap, "play files %d", start);
    for (int i = 0; i < n; i++) {
        c[at++] = '\t';
        if (is_mf(paths[i])) { queued_path(wide(paths[i], w, N(w)), q); utf8(q, c + at, cap - at); } else strcpy(c + at, paths[i]);
        at += strlen(c + at);
    }
    j->cmd = c;
    j->first = _wcsdup(wide(paths[start], w, N(w)));
    HANDLE t = j->first ? CreateThread(NULL, 0, play_thread, j, 0, NULL) : NULL;
    if (t) CloseHandle(t); else { free(j->first); free(j); free(c); }
}

void decode_start(void)
{
    InitializeCriticalSection(&dec_mu);
    InitializeCriticalSection(&dec_one);
    dec_wake = CreateEventW(NULL, FALSE, TRUE, NULL);   /* set: it clears what an earlier run left */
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
    *key = key_of(x, n);
out:
    if (t) IMFMediaType_Release(t);
    IMFSourceReader_Release(r);
    free(x);
}
