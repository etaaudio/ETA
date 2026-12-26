/* Direct2D, DirectWrite and WIC: see draw.h. SPDX-License-Identifier: MIT */
#include "draw.h"
static const IID DWRITE_FACTORY = { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } };   /* mingw's libraries have none */
#include "tags.h"
#include "library.h"
#include "util.h"
#include <math.h>
#include <stdlib.h>
#include <wchar.h>
#include <wincodec.h>

static ID2D1Factory *d2d;
static IDWriteFactory *dw;
static struct { float size; int weight, align; bool wrap, icon; IDWriteTextFormat *f; } formats[96];
static int nformats;
static unsigned targets;
static const wchar_t *face = L"Segoe UI", *icons = L"Segoe MDL2 Assets";

static bool has_font(const wchar_t *name)
{
    IDWriteFontCollection *c = NULL;
    UINT32 i;
    BOOL there = FALSE;
    if (SUCCEEDED(IDWriteFactory_GetSystemFontCollection(dw, &c, FALSE))) { IDWriteFontCollection_FindFamilyName(c, name, &i, &there); IDWriteFontCollection_Release(c); }
    return there;
}

bool draw_start(void)
{
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&d2d)) || FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &DWRITE_FACTORY, (IUnknown **)&dw))) return false;
    if (has_font(L"Segoe UI Variable Text")) face = L"Segoe UI Variable Text";   /* Windows 11's */
    if (has_font(L"Segoe Fluent Icons")) icons = L"Segoe Fluent Icons";
    return true;
}

bool view_begin(view *v, ink back)
{
    RECT r;
    GetClientRect(v->h, &r);
    UINT dpi = GetDpiForWindow(v->h);
    D2D1_SIZE_U px = { (UINT32)(r.right > 0 ? r.right : 1), (UINT32)(r.bottom > 0 ? r.bottom : 1) };
    if (!v->hwnd) {
        D2D1_RENDER_TARGET_PROPERTIES p = { 0 };
        D2D1_HWND_RENDER_TARGET_PROPERTIES q = { v->h, px, D2D1_PRESENT_OPTIONS_NONE };
        if (FAILED(ID2D1Factory_CreateHwndRenderTarget(d2d, &p, &q, &v->hwnd))) return false;
        v->t = (ID2D1RenderTarget *)v->hwnd;
        v->target = ++targets;
        if (FAILED(ID2D1RenderTarget_CreateSolidColorBrush(v->t, &back, NULL, &v->b))) { view_free(v); return false; }
        ID2D1RenderTarget_SetTextAntialiasMode(v->t, D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   /* on changing colours, coloured edges would show */
    }
    ID2D1HwndRenderTarget_Resize(v->hwnd, &px);
    ID2D1RenderTarget_SetDpi(v->t, (float)dpi, (float)dpi);
    v->dpi = (float)dpi; v->w = (float)px.width * 96 / (float)dpi; v->h_ = (float)px.height * 96 / (float)dpi;
    v->nspots = v->nclip = 0;
    ID2D1RenderTarget_BeginDraw(v->t);
    ID2D1RenderTarget_Clear(v->t, &back);
    return true;
}

void view_free(view *v)
{
    if (v->b) ID2D1SolidColorBrush_Release(v->b);
    if (v->hwnd) ID2D1HwndRenderTarget_Release(v->hwnd);
    v->b = NULL; v->hwnd = NULL; v->t = NULL;
}

void view_end(view *v)
{
    if (v->ring && v->focus_id)
        for (int i = 0; i < v->nspots; i++) {
            const spot *s = &v->spots[i];
            if (s->id != v->focus_id || s->arg != v->focus_arg || s->role == ROLE_AREA) continue;
            round_line(v, inset(s->b, 0), 6, 2, rgba(0.35f, 0.65f, 1, 1));
            break;
        }
    if (ID2D1RenderTarget_EndDraw(v->t, NULL, NULL) == (HRESULT)D2DERR_RECREATE_TARGET) { view_free(v); InvalidateRect(v->h, NULL, FALSE); }   /* the graphics card was reset */
}

spot *spot_add(view *v, box b, int id, int arg, int role, const wchar_t *name)
{
    static spot none;
    for (int i = 0; i < v->nclip; i++) {   /* what is scrolled away can't be clicked */
        box c = v->clip[i];
        float r = fminf(b.x + b.w, c.x + c.w), d = fminf(b.y + b.h, c.y + c.h);
        b.x = fmaxf(b.x, c.x); b.y = fmaxf(b.y, c.y); b.w = r - b.x; b.h = d - b.y;
    }
    if (b.w <= 0 || b.h <= 0) return &none;
    if (v->nspots == v->cap) {
        spot *s = realloc(v->spots, (size_t)(v->cap ? 2 * v->cap : 128) * sizeof *s);
        if (!s) return &none;
        v->spots = s;
        v->cap = v->cap ? 2 * v->cap : 128;
    }
    spot *s = &v->spots[v->nspots++];
    memset(s, 0, sizeof *s);
    s->b = b; s->id = id; s->arg = arg; s->role = role;
    lstrcpynW(s->name, name ? name : L"", N(s->name));
    return s;
}
spot *spot_at(view *v, float x, float y) { for (int i = v->nspots; i-- > 0;) if (in_box(v->spots[i].b, x, y)) return &v->spots[i]; return NULL; }
bool is_hot(const view *v, int id, int arg) { return v->hot_id == id && v->hot_arg == arg && (!v->down_id || is_down(v, id, arg)); }
bool is_down(const view *v, int id, int arg) { return v->down_id == id && v->down_arg == arg; }

/* ---- shapes ---- */

ink hsv(double h, double s, double b)
{
    double i = floor(h * 6), f = h * 6 - i, p = b * (1 - s), q = b * (1 - f * s), t = b * (1 - (1 - f) * s);
    double c[6][3] = { { b, t, p }, { q, b, p }, { p, b, t }, { p, q, b }, { t, p, b }, { b, p, q } }, *k = c[((int)i % 6 + 6) % 6];
    return (ink){ (float)k[0], (float)k[1], (float)k[2], 1 };
}
ink mix(ink a, ink b, float t) { return (ink){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t }; }

static D2D1_RECT_F rect(box b) { return (D2D1_RECT_F){ b.x, b.y, b.x + b.w, b.y + b.h }; }
static ID2D1Brush *with(view *v, ink c) { ID2D1SolidColorBrush_SetColor(v->b, &c); return (ID2D1Brush *)v->b; }
static D2D1_ROUNDED_RECT rounded(box b, float r) { float m = fminf(b.w, b.h) / 2; if (r > m) r = m; return (D2D1_ROUNDED_RECT){ rect(b), r, r }; }

void fill(view *v, box b, ink c) { D2D1_RECT_F r = rect(b); ID2D1RenderTarget_FillRectangle(v->t, &r, with(v, c)); }
void round_box(view *v, box b, float r, ink c) { if (b.w > 0 && b.h > 0) { D2D1_ROUNDED_RECT q = rounded(b, r); ID2D1RenderTarget_FillRoundedRectangle(v->t, &q, with(v, c)); } }
void round_line(view *v, box b, float r, float w, ink c) { D2D1_ROUNDED_RECT q = rounded(inset(b, w / 2), r); ID2D1RenderTarget_DrawRoundedRectangle(v->t, &q, with(v, c), w, NULL); }
static void gradient(view *v, box b, float r, const D2D1_GRADIENT_STOP *s, int n, bool across)
{
    ID2D1GradientStopCollection *c = NULL;
    ID2D1LinearGradientBrush *g = NULL;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES p = { { b.x, b.y }, { across ? b.x + b.w : b.x, across ? b.y : b.y + b.h } };
    D2D1_ROUNDED_RECT q = rounded(b, r);
    if (SUCCEEDED(v->t->lpVtbl->CreateGradientStopCollection(v->t, s, (UINT32)n, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) {
        if (SUCCEEDED(ID2D1RenderTarget_CreateLinearGradientBrush(v->t, &p, NULL, c, &g))) { ID2D1RenderTarget_FillRoundedRectangle(v->t, &q, (ID2D1Brush *)g); ID2D1LinearGradientBrush_Release(g); }
        ID2D1GradientStopCollection_Release(c);
    }
}
void round_down(view *v, box b, float r, ink top, ink bottom) { D2D1_GRADIENT_STOP s[] = { { 0, top }, { 1, bottom } }; gradient(v, b, r, s, 2, false); }
void round_across(view *v, box b, float r, const D2D1_GRADIENT_STOP *s, int n) { gradient(v, b, r, s, n, true); }
void circle(view *v, float x, float y, float r, ink c) { D2D1_ELLIPSE e = { { x, y }, r, r }; ID2D1RenderTarget_FillEllipse(v->t, &e, with(v, c)); }
void ring(view *v, float x, float y, float r, float w, ink c) { D2D1_ELLIPSE e = { { x, y }, r - w / 2, r - w / 2 }; ID2D1RenderTarget_DrawEllipse(v->t, &e, with(v, c), w, NULL); }
/* Layers of a little black each: Direct2D's blur needs a newer kind of target. */
void shadow(view *v, box b, float r, float size, float down, float dark)
{
    enum { LAYERS = 10 };
    b.y += down;
    for (int i = 0; i < LAYERS; i++) { float d = size * (1 - (float)i / LAYERS); round_box(v, inset(b, -d), r + d, grey(0, dark * 2 * (float)(i + 1) / (LAYERS * (LAYERS + 1)))); }
}
void clip_push(view *v, box b) { D2D1_RECT_F r = rect(b); ID2D1RenderTarget_PushAxisAlignedClip(v->t, &r, D2D1_ANTIALIAS_MODE_ALIASED); if (v->nclip < (int)N(v->clip)) v->clip[v->nclip++] = b; }
void clip_pop(view *v) { ID2D1RenderTarget_PopAxisAlignedClip(v->t); if (v->nclip) v->nclip--; }

/* ---- text ---- */

static IDWriteTextFormat *format(float size, int weight, int align, bool wrap, bool icon)
{
    for (int i = 0; i < nformats; i++) if (formats[i].size == size && formats[i].weight == weight && formats[i].align == align && formats[i].wrap == wrap && formats[i].icon == icon) return formats[i].f;
    IDWriteTextFormat *f = NULL;
    if (nformats == (int)N(formats)) { nformats--; IDWriteTextFormat_Release(formats[nformats].f); }
    if (FAILED(IDWriteFactory_CreateTextFormat(dw, icon ? icons : face, NULL, (DWRITE_FONT_WEIGHT)weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f))) return NULL;
    IDWriteTextFormat_SetTextAlignment(f, align == LEFT ? DWRITE_TEXT_ALIGNMENT_LEADING : align == RIGHT ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_CENTER);
    IDWriteTextFormat_SetParagraphAlignment(f, wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    IDWriteTextFormat_SetWordWrapping(f, wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (!icon) {
        IDWriteInlineObject *dots = NULL;
        DWRITE_TRIMMING t = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        if (SUCCEEDED(IDWriteFactory_CreateEllipsisTrimmingSign(dw, f, &dots))) { IDWriteTextFormat_SetTrimming(f, &t, dots); IDWriteInlineObject_Release(dots); }
    }
    formats[nformats].size = size; formats[nformats].weight = weight; formats[nformats].align = align; formats[nformats].wrap = wrap; formats[nformats].icon = icon;
    return formats[nformats++].f = f;
}
static IDWriteTextLayout *layout(const wchar_t *s, float w, float h, float size, int weight, int align, bool wrap)
{
    IDWriteTextLayout *l = NULL;
    IDWriteTextFormat *f = format(size, weight, align, wrap, false);
    return f && SUCCEEDED(IDWriteFactory_CreateTextLayout(dw, s, (UINT32)wcslen(s), f, w, h, &l)) ? l : NULL;
}
float text_width(const wchar_t *s, float size, int weight)
{
    DWRITE_TEXT_METRICS m = { 0 };
    IDWriteTextLayout *l = layout(s, 4000, 100, size, weight, LEFT, false);
    if (l) { IDWriteTextLayout_GetMetrics(l, &m); IDWriteTextLayout_Release(l); }
    return m.widthIncludingTrailingWhitespace;
}
float text(view *v, box b, const wchar_t *s, float size, int weight, int align, ink c)
{
    if (!s[0] || b.w <= 0) return 0;
    DWRITE_TEXT_METRICS m = { 0 };
    IDWriteTextLayout *l = layout(s, b.w, b.h, size, weight, align, false);
    if (!l) return 0;
    ID2D1RenderTarget_DrawTextLayout(v->t, ((D2D1_POINT_2F){ b.x, b.y }), l, with(v, c), D2D1_DRAW_TEXT_OPTIONS_NONE);
    IDWriteTextLayout_GetMetrics(l, &m);
    IDWriteTextLayout_Release(l);
    return m.width;
}
float para(view *v, float x, float y, float w, const wchar_t *s, float size, int weight, int align, int most, ink c)
{
    if (!s[0]) return 0;
    IDWriteTextLayout *l = layout(s, w, 4000, size, weight, align, true);
    DWRITE_TEXT_METRICS m = { 0 };
    if (!l) return 0;
    IDWriteTextLayout_GetMetrics(l, &m);
    if (most && (int)m.lineCount > most) {
        IDWriteTextLayout_SetMaxHeight(l, m.height = m.height / (float)m.lineCount * (float)most + 1);
    }
    if (v) ID2D1RenderTarget_DrawTextLayout(v->t, ((D2D1_POINT_2F){ x, y }), l, with(v, c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    IDWriteTextLayout_Release(l);
    return m.height;
}
void icon(view *v, float x, float y, wchar_t code, float size, ink c)
{
    IDWriteTextFormat *f = format(size, REGULAR, CENTRE, false, true);
    D2D1_RECT_F r = { x - size, y - size, x + size, y + size };
    if (f) ID2D1RenderTarget_DrawText(v->t, &code, 1, f, &r, with(v, c), D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
}

/* ---- pictures ---- */

enum { SMALL = 160, LARGE = 700, WAITING = 0, BUSY, THERE, NONE };
struct picture {
    char *song;
    double changed, hue;
    int side, state, w, h;
    unsigned used;
    uint8_t *px;   /* premultiplied BGRA */
    struct { unsigned target; ID2D1Bitmap *b; } on[2];   /* the large window's and the small player's */
};
static picture *pics[720];
static int npics;
static unsigned tick;
static CRITICAL_SECTION mu;   /* for pics, between the window's thread and those that read */
static HANDLE wake;
static HWND tell_wnd;
static UINT tell_msg;

uint8_t *cover_file(const char *song, size_t *n)
{
    static const wchar_t *const NAMES[] = { L"cover.jpg", L"cover.png", L"folder.jpg", L"folder.png", L"front.jpg" };
    wchar_t p[LONG_PATH], q[LONG_PATH + 20];
    char ext[12];
    wide(song, p, N(p));
    ext_of(song, ext, sizeof ext);
    FILE *f = _wfopen(p, L"rb");
    if (f) {
        tags t;
        tags_read(f, ext, true, &t);
        fclose(f);
        if (t.npic) { uint8_t *b = t.pic; *n = t.npic; t.pic = NULL; tags_free(&t); return b; }
        tags_free(&t);
    }
    wchar_t *cut = wcsrchr(p, L'\\');
    if (!cut) return NULL;
    cut[1] = 0;
    for (size_t i = 0; i < N(NAMES); i++) {
        swprintf(q, N(q), L"%ls%ls", p, NAMES[i]);
        if (!(f = _wfopen(q, L"rb"))) continue;
        fseek(f, 0, SEEK_END);
        long l = ftell(f);
        uint8_t *b = l > 0 && l < 64 << 20 ? malloc((size_t)l) : NULL;
        rewind(f);
        bool ok = b && fread(b, 1, (size_t)l, f) == (size_t)l;
        fclose(f);
        if (ok) { *n = (size_t)l; return b; }
        free(b);
    }
    return NULL;
}

/* A square of the picture's middle, `side` wide at most (exactly for `exact`), as premultiplied BGRA. NULL: it can't be opened, or has more than 50 million pixels, which
 * would need gigabytes. */
static uint8_t *shrink(const uint8_t *file, size_t n, int side, bool exact, int *w, int *h)
{
    IWICImagingFactory *f = NULL;
    IWICStream *s = NULL;
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICBitmapScaler *sc = NULL;
    IWICFormatConverter *cv = NULL;
    UINT W = 0, H = 0;
    uint8_t *px = NULL;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))) return NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateStream(f, &s)) && SUCCEEDED(IWICStream_InitializeFromMemory(s, (BYTE *)file, (DWORD)n))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)s, NULL, WICDecodeMetadataCacheOnDemand, &d)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr))
        && SUCCEEDED(IWICBitmapFrameDecode_GetSize(fr, &W, &H)) && W && H && (double)W * H <= 50e6) {
        double k = exact ? 1 : fmin(1, (double)side / (W < H ? W : H));
        *w = exact ? side : (int)fmax(1, W * k + 0.5); *h = exact ? side : (int)fmax(1, H * k + 0.5);
        if (!exact && (*w > 4 * side || *h > 4 * side)) { *w = *w > 4 * side ? 4 * side : *w; *h = *h > 4 * side ? 4 * side : *h; }   /* a ribbon */
        px = malloc((size_t)*w * (size_t)*h * 4);
        if (px && !(SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv))
                    && SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))
                    && SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &sc)) && SUCCEEDED(IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)cv, (UINT)*w, (UINT)*h, WICBitmapInterpolationModeFant))
                    && SUCCEEDED(IWICBitmapScaler_CopyPixels(sc, NULL, (UINT)*w * 4, (UINT)*w * (UINT)*h * 4, px)))) { free(px); px = NULL; }
    }
    if (sc) IWICBitmapScaler_Release(sc);
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (d) IWICBitmapDecoder_Release(d);
    if (s) IWICStream_Release(s);
    IWICImagingFactory_Release(f);
    return px;
}

bool cover_look(const char *song, uint8_t out[24 * 24 * 4])
{
    size_t n;
    int w, h;
    uint8_t *f = cover_file(song, &n), *px = f ? shrink(f, n, 24, true, &w, &h) : NULL;
    if (px) memcpy(out, px, 24 * 24 * 4);
    free(f); free(px);
    return px != NULL;
}

static DWORD WINAPI reader(void *arg)
{
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        char *song = NULL;
        picture *p = NULL;
        EnterCriticalSection(&mu);
        for (int i = 0; i < npics; i++) if (pics[i]->state == WAITING && (!p || pics[i]->used > p->used)) p = pics[i];   /* what was asked for last is on screen */
        if (p) { p->state = BUSY; song = _strdup(p->song); }
        LeaveCriticalSection(&mu);
        if (!p) { WaitForSingleObject(wake, INFINITE); continue; }
        size_t n;
        int w = 0, h = 0, tw, th;
        uint8_t *f = song ? cover_file(song, &n) : NULL, *px = f ? shrink(f, n, p->side, false, &w, &h) : NULL, *tiny = px ? shrink(f, n, 24, true, &tw, &th) : NULL;
        EnterCriticalSection(&mu);
        p->px = px; p->w = w; p->h = h; p->hue = !px ? 2 : tiny ? hue_of(tiny, 24 * 24) : -1; p->state = px ? THERE : NONE;
        LeaveCriticalSection(&mu);
        free(tiny); free(f); free(song);
        PostMessageW(tell_wnd, tell_msg, 0, 0);
    }
    return 0;
}
void covers_start(HWND h, UINT msg)
{
    tell_wnd = h; tell_msg = msg;
    InitializeCriticalSection(&mu);
    wake = CreateSemaphoreW(NULL, 0, 1 << 20, NULL);
    for (int i = 0; i < 3; i++) { HANDLE t = CreateThread(NULL, 0, reader, NULL, 0, NULL); if (t) CloseHandle(t); }
}

static void drop(picture *p) { for (size_t i = 0; i < N(p->on); i++) if (p->on[i].b) ID2D1Bitmap_Release(p->on[i].b); free(p->px); free(p->song); free(p); }

static picture *find(const char *song, double changed, bool large)
{
    int side = large ? LARGE : SMALL, most = large ? 60 : 600, have = 0, old = -1;
    picture *p = NULL;
    EnterCriticalSection(&mu);
    for (int i = 0; i < npics && !p; i++) {
        if (pics[i]->side != side) continue;
        if (pics[i]->changed == changed && !strcmp(pics[i]->song, song)) p = pics[i];
        else { have++; if (pics[i]->state != BUSY && (old < 0 || pics[i]->used < pics[old]->used)) old = i; }
    }
    if (!p) {
        if ((have >= most || npics == (int)N(pics)) && old >= 0) { drop(pics[old]); pics[old] = pics[--npics]; }
        if (npics < (int)N(pics) && (p = calloc(1, sizeof *p)) && (p->song = _strdup(song))) { p->changed = changed; p->side = side; pics[npics++] = p; ReleaseSemaphore(wake, 1, NULL); } else { free(p); p = NULL; }
    }
    if (p) p->used = ++tick;
    LeaveCriticalSection(&mu);
    return p;
}
picture *cover(const char *song, double changed, bool large, bool *none)
{
    picture *p = song && song[0] ? find(song, changed, large) : NULL;
    int s = NONE;
    if (p) { EnterCriticalSection(&mu); s = p->state; LeaveCriticalSection(&mu); }
    if (none) *none = s == NONE;
    if (s == THERE) return p;
    if (!large || !p || s == NONE) return NULL;
    p = find(song, changed, false);   /* the small one until the large one is there */
    if (p) { EnterCriticalSection(&mu); s = p->state; LeaveCriticalSection(&mu); }
    return p && s == THERE ? p : NULL;
}
bool cover_hue(const char *song, double changed, double *hue)
{
    picture *p = find(song, changed, false);
    bool ok = false;
    if (p) { EnterCriticalSection(&mu); ok = p->state >= THERE; *hue = p->hue; LeaveCriticalSection(&mu); }
    return ok;
}

static ID2D1Bitmap *bitmap(view *v, picture *p)
{
    int at = 0;
    for (size_t i = 0; i < N(p->on); i++) { if (p->on[i].target == v->target) return p->on[i].b; if (p->on[i].target < p->on[at].target) at = (int)i; }
    if (p->on[at].b) ID2D1Bitmap_Release(p->on[at].b);
    p->on[at].b = NULL;
    D2D1_BITMAP_PROPERTIES q = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96 };
    if (FAILED(ID2D1RenderTarget_CreateBitmap(v->t, ((D2D1_SIZE_U){ (UINT32)p->w, (UINT32)p->h }), p->px, (UINT32)p->w * 4, &q, &p->on[at].b))) return NULL;
    p->on[at].target = v->target;
    return p->on[at].b;
}
void draw_strip(view *v, picture *p, box to, float left, float right, bool upside, float alpha)
{
    ID2D1Bitmap *b = bitmap(v, p);
    float side = (float)(p->w < p->h ? p->w : p->h), x = ((float)p->w - side) / 2, y = ((float)p->h - side) / 2;
    if (!b) return;
    D2D1_RECT_F s = { x + side * left, y, x + side * right, y + side }, d = rect(to);
    if (upside) {
        D2D1_MATRIX_3X2_F m = { ._11 = 1, ._22 = -1, ._32 = 2 * to.y + to.h }, one = { ._11 = 1, ._22 = 1 };
        ID2D1RenderTarget_SetTransform(v->t, &m);
        ID2D1RenderTarget_DrawBitmap(v->t, b, &d, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &s);
        ID2D1RenderTarget_SetTransform(v->t, &one);
    } else ID2D1RenderTarget_DrawBitmap(v->t, b, &d, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &s);
}
void draw_picture(view *v, picture *p, box to, float alpha) { draw_strip(v, p, to, 0, 1, false, alpha); }
