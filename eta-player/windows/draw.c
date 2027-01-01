/* Direct2D, DirectWrite and WIC: see draw.h. SPDX-License-Identifier: MIT */
#include "draw.h"
static const IID DWRITE_FACTORY = { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } };   /* mingw's libraries have none */
#include "LibraryCore.h"
#include "library.h"
#include "util.h"
#include <math.h>
#include <stdlib.h>
#include <wchar.h>
#include <wincodec.h>
#include <winioctl.h>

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
        if (v->clear) p.pixelFormat = (D2D1_PIXEL_FORMAT){ DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED };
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
/* Direct2D has no gradient that goes round: a picture of it, made once for each size and window. */
static float along(const float (*s)[2], double p) { while (s[1][0] < p) s++; return s[0][1] + (s[1][1] - s[0][1]) * (float)((p - s[0][0]) / (s[1][0] - s[0][0])); }
void wheel_pixels(uint8_t *px, int side)
{
    static const struct { int at; uint32_t c; } S[] = { { 0, 0xb9e27c }, { 20, 0x45cd9c }, { 50, 0x43c0c4 }, { 82, 0x2f8cff }, { 112, 0x5a66ee }, { 138, 0x7d4fc4 }, { 168, 0xff2f9c }, { 204, 0xff3030 }, { 248, 0xff7a2a }, { 280, 0xffb02e }, { 314, 0xffe92e }, { 360, 0xb9e27c } };
    static const float LIGHT[][2] = { { 0, 1 }, { 0.09f, 0.82f }, { 0.34f, 0.42f }, { 0.64f, 0.08f }, { 0.82f, 0 }, { 1, 0.28f }, { 9, 0.28f } };
    double r = side / 2.0;
    for (int i = 0; i < side * side; i++) {
        double x = i % side + 0.5 - r, y = i / side + 0.5 - r, d = sqrt(x * x + y * y), a = atan2(x, -y) * 57.29577951308232, in = fmin(fmax(r - d + 0.5, 0), 1);
        int k = 0;
        if (a < 0) a += 360;
        while (k < (int)N(S) - 2 && S[k + 1].at < a) k++;
        double f = (a - S[k].at) / (S[k + 1].at - S[k].at), w = along(LIGHT, d / r);
        for (int c = 0; c < 3; c++) { double p = (S[k].c >> 8 * c) & 255, q = (S[k + 1].c >> 8 * c) & 255, m = p + (q - p) * f; px[4 * i + c] = (uint8_t)((m + (255 - m) * w) * in + 0.5); }
        px[4 * i + 3] = (uint8_t)(255 * in + 0.5);
    }
}
void wheel(view *v, float x, float y, float r)
{
    static ID2D1Bitmap *b;
    static unsigned on;
    static int had;
    int side = (int)(2 * r * v->dpi / 96 + 0.5f);
    if (!b || on != v->target || had != side) {
        uint8_t *px = malloc((size_t)side * (size_t)side * 4);
        if (b) { ID2D1Bitmap_Release(b); b = NULL; }
        if (!px) return;
        wheel_pixels(px, side);
        D2D1_BITMAP_PROPERTIES q = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96 };
        if (FAILED(ID2D1RenderTarget_CreateBitmap(v->t, ((D2D1_SIZE_U){ (UINT32)side, (UINT32)side }), px, (UINT32)side * 4, &q, &b))) b = NULL;
        free(px);
        on = v->target; had = side;
        if (!b) return;
    }
    D2D1_RECT_F d = { x - r, y - r, x + r, y + r };
    ID2D1RenderTarget_DrawBitmap(v->t, b, &d, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL);
}
void ring(view *v, float x, float y, float r, float w, ink c) { D2D1_ELLIPSE e = { { x, y }, r - w / 2, r - w / 2 }; ID2D1RenderTarget_DrawEllipse(v->t, &e, with(v, c), w, NULL); }
/* Layers of a little black each: Direct2D's blur needs a newer kind of target. */
void shadow(view *v, box b, float r, float size, float down, float dark)
{
    enum { LAYERS = 10 };
    b.y += down;
    for (int i = 0; i < LAYERS; i++) { float d = size * (1 - (float)i / LAYERS); round_box(v, inset(b, -d), r + d, grey(0, dark * 2 * (float)(i + 1) / (LAYERS * (LAYERS + 1)))); }
}
void glass_box(view *v, box b, float r, ink c, bool dark, float a)
{
    ID2D1GradientStopCollection *g = NULL;
    ID2D1LinearGradientBrush *l = NULL;
    shadow(v, b, r, 7, 2, (dark ? 0.3f : 0.16f) * a);
#define LIT(t) fade(mix(c, grey(1, 1), t), a)
    gradient(v, b, r, (D2D1_GRADIENT_STOP[]){ { 0, LIT(dark ? 0.16f : 0.7f) }, { 0.19f, LIT(0) }, { 0.84f, LIT(0) }, { 1, LIT(dark ? 0.07f : 0.4f) } }, 4, false);
    /* The edge: bright where the light comes from, and again a little at the other end. */
    D2D1_GRADIENT_STOP s[] = { { 0, LIT(dark ? 0.55f : 1) }, { 0.5f, LIT(dark ? 0.16f : 0.5f) }, { 1, LIT(dark ? 0.36f : 0.9f) } };
#undef LIT
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES p = { { b.x, b.y }, { b.x + b.h, b.y + b.h } };
    D2D1_ROUNDED_RECT q = rounded(inset(b, 0.5f), r);
    if (FAILED(v->t->lpVtbl->CreateGradientStopCollection(v->t, s, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &g))) return;
    if (SUCCEEDED(ID2D1RenderTarget_CreateLinearGradientBrush(v->t, &p, NULL, g, &l))) { ID2D1RenderTarget_DrawRoundedRectangle(v->t, &q, (ID2D1Brush *)l, 1, NULL); ID2D1LinearGradientBrush_Release(l); }
    ID2D1GradientStopCollection_Release(g);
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
    bool nas;              /* to be read from the music folder: it has no sample */
    bool row; unsigned frame;   /* only the row of covers asked for it, and in which of its pictures last */
    double came;
    uint64_t of;           /* the sum of the file it was made from; 0: no cover */
    ULONGLONG away;        /* when its folder wasn't there */
    unsigned used;
    uint8_t *px;   /* premultiplied BGRA */
    struct { unsigned target; ID2D1Bitmap *b; } on[3];   /* the large window's, the small player's and Tidy Up's */
};
static picture *pics[720];
static int npics;
static unsigned tick, row_frame;   /* row_frame: how often the row was drawn */
static CRITICAL_SECTION mu;   /* for pics, between the window's thread and those that read */
static HANDLE wake[2];        /* for samples; for the music folders */
static HWND tell_wnd;
static UINT tell_msg;

const wchar_t *const COVER_FILES[5] = { L"cover.jpg", L"cover.png", L"folder.jpg", L"folder.png", L"front.jpg" };

/* chosen: only if it was chosen in Album Art. there: whether there is such a file. */
static uint8_t *whole_file(const wchar_t *p, bool chosen, size_t *n, bool *there)
{
    uint8_t mark[65], *b = NULL;
    FILE *f = _wfopen(p, L"rb");
    if (!(*there = f)) return NULL;
    if (!chosen || eta_chosen_cover(mark, fread(mark, 1, sizeof mark, f))) {
        fseek(f, 0, SEEK_END);
        long l = ftell(f);
        rewind(f);
        b = l > 0 && l < 64 << 20 ? malloc((size_t)l) : NULL;
        if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
        *n = (size_t)l;
    }
    fclose(f);
    return b;
}
static map several;   /* covers_shared */
static SRWLOCK several_lock = SRWLOCK_INIT;
void covers_shared(map folders)
{
    AcquireSRWLockExclusive(&several_lock);
    map was = several;
    several = folders;
    ReleaseSRWLockExclusive(&several_lock);
    map_free(&was);
}
bool cover_alone(const char *song)
{
    char dir[3 * LONG_PATH];
    snprintf(dir, sizeof dir, "%s", song);
    char *cut = strrchr(dir, '\\');
    if (cut) *cut = 0;
    AcquireSRWLockShared(&several_lock);
    bool is = !map_at(&several, dir, false);
    ReleaseSRWLockShared(&several_lock);
    return is;
}
/* Is it a picture that shrink takes? Reads only its start. */
static bool opens(const uint8_t *file, size_t n)
{
    bool own = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IWICImagingFactory *f = NULL;
    IStream *s = SHCreateMemStream(file, (UINT)n);
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    UINT W = 0, H = 0;
    bool is = s && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f)) && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, s, NULL, WICDecodeMetadataCacheOnDemand, &d))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr)) && SUCCEEDED(IWICBitmapFrameDecode_GetSize(fr, &W, &H)) && W && H && (double)W * H <= 50e6;
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (d) IWICBitmapDecoder_Release(d);
    if (f) IWICImagingFactory_Release(f);
    if (s) IStream_Release(s);
    if (own) CoUninitialize();
    return is;
}
uint8_t *cover_inside(const char *song, size_t *n)
{
    wchar_t p[LONG_PATH];
    char ext[12];
    uint8_t *in = NULL;
    FILE *f = _wfopen(wide(song, p, N(p)), L"rb");
    if (!f) return NULL;
    tags t;
    eta_tags_read(f, ext_of(song, ext, sizeof ext), true, &t);
    fclose(f);
    if (t.npic > 64) { in = t.pic; *n = t.npic; t.pic = NULL; }   /* fewer bytes are no picture */
    eta_tags_free(&t);
    return in;
}
static bool lacks_cover(const char *song)   /* one that can't be asked for may be there */
{
    wchar_t p[LONG_PATH], q[LONG_PATH + 20], *cut = wcsrchr(wide(song, p, N(p)), L'\\');
    if (!cut) return false;
    cut[1] = 0;
    for (size_t i = 0; i < N(COVER_FILES); i++) {
        swprintf(q, N(q), L"%ls%ls", p, COVER_FILES[i]);
        if (GetFileAttributesW(q) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    }
    return true;
}
static uint8_t *cover_to_copy(const char *song, size_t *n)
{
    uint8_t *b = cover_alone(song) && lacks_cover(song) ? cover_inside(song, n) : NULL;
    if (b && ((memcmp(b, "\xFF\xD8\xFF", 3) && memcmp(b, "\x89PNG", 4)) || !opens(b, *n))) { free(b); b = NULL; }
    return b;
}
bool cover_only_inside(const char *song) { size_t n; uint8_t *b = cover_to_copy(song, &n); free(b); return b; }
bool cover_copy(const char *song)
{
    wchar_t p[LONG_PATH], to[LONG_PATH + 20], new_[LONG_PATH + 20];
    size_t n = 0;
    uint8_t *b = cover_to_copy(song, &n);
    if (!b) return false;
    wide(song, p, N(p));
    wcsrchr(p, L'\\')[1] = 0;
    swprintf(to, N(to), L"%lscover.%ls", p, b[0] == 0xFF ? L"jpg" : L"png");
    swprintf(new_, N(new_), L"%lscover.new", p);
    HANDLE h = CreateFileW(new_, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD got = 0;
    bool ok = h != INVALID_HANDLE_VALUE && WriteFile(h, b, (DWORD)n, &got, NULL) && got == n && FlushFileBuffers(h);
    if (h != INVALID_HANDLE_VALUE) { ok = CloseHandle(h) && ok; ok = ok && MoveFileW(new_, to); if (!ok) DeleteFileW(new_); }   /* whole, or not at all; and never over one that is there, even if it came just now */
    free(b);
    return ok;
}
/* files: false if the scan knows that none of COVER_FILES is there. */
static uint8_t *cover_of(const char *song, size_t *n, bool files)
{
    wchar_t p[LONG_PATH], q[LONG_PATH + 20];
    char ext[12];
    uint8_t *in = NULL, *b = NULL;
    size_t nin = 0;
    bool there = false;
    wide(song, p, N(p));
    ext_of(song, ext, sizeof ext);
    if (!strcmp(ext, "jpg") || !strcmp(ext, "jpeg") || !strcmp(ext, "png")) return whole_file(p, false, n, &there);   /* no song but a picture: Album Art shows one that isn't chosen yet */
    in = cover_inside(song, &nin);
    wchar_t *cut = wcsrchr(p, L'\\');
    if (cut) cut[1] = 0;
    /* Before the one inside the song go only cover.jpg and cover.png; where albums share the folder, only a chosen one: the first of the two that is there, or none */
    bool chosen = in && !cover_alone(song);
    for (size_t i = 0; i < (in ? 2 : N(COVER_FILES)) && cut && files && !b && !(chosen && there); i++) {
        swprintf(q, N(q), L"%ls%ls", p, COVER_FILES[i]);
        b = whole_file(q, chosen, n, &there);
        if (b && !opens(b, *n)) { free(b); b = NULL; }
    }
    if (b) free(in); else if ((b = in)) *n = nin;
    return b;
}
uint8_t *cover_file(const char *song, size_t *n) { return cover_of(song, n, true); }

static bool scale(IWICImagingFactory *f, IWICBitmapSource *from, int w, int h, uint8_t *out)
{
    IWICBitmapScaler *sc = NULL;
    bool ok = SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &sc)) && SUCCEEDED(IWICBitmapScaler_Initialize(sc, from, (UINT)w, (UINT)h, WICBitmapInterpolationModeFant))
           && SUCCEEDED(IWICBitmapScaler_CopyPixels(sc, NULL, (UINT)w * 4, (UINT)w * (UINT)h * 4, out));
    if (sc) IWICBitmapScaler_Release(sc);
    return ok;
}
/* The picture with its shorter side `side` at most, as premultiplied BGRA; tiny: also the whole of it as 24 x 24, or NULL. NULL: it can't be opened, or has more than
 * 50 million pixels, which would need gigabytes. The 24 x 24 come from the full picture, not from the small one: that would be faster still, but up to 18 of 255 off, and
 * the same cover may be 3 off from the ones already in the index. */
static uint8_t *shrink(const uint8_t *file, size_t n, int side, int *w, int *h, uint8_t *tiny)
{
    IWICImagingFactory *f = NULL;
    IWICStream *s = NULL;
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    IWICBitmap *b = NULL;
    UINT W = 0, H = 0;
    uint8_t *px = NULL;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))) return NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateStream(f, &s)) && SUCCEEDED(IWICStream_InitializeFromMemory(s, (BYTE *)file, (DWORD)n))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)s, NULL, WICDecodeMetadataCacheOnDemand, &d)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr))
        && SUCCEEDED(IWICBitmapFrameDecode_GetSize(fr, &W, &H)) && W && H && (double)W * H <= 50e6 && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv))
        && SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) {
        double k = fmin(1, (double)side / (W < H ? W : H));
        *w = (int)fmax(1, W * k + 0.5); *h = (int)fmax(1, H * k + 0.5);
        if (*w > 4 * side || *h > 4 * side) { *w = *w > 4 * side ? 4 * side : *w; *h = *h > 4 * side ? 4 * side : *h; }   /* a ribbon */
        if (tiny && (double)W * H <= 16e6 && FAILED(IWICImagingFactory_CreateBitmapFromSource(f, (IWICBitmapSource *)cv, WICBitmapCacheOnLoad, &b))) b = NULL;   /* opened once for both; a huge one twice, to save memory */
        IWICBitmapSource *from = b ? (IWICBitmapSource *)b : (IWICBitmapSource *)cv;
        px = malloc((size_t)*w * (size_t)*h * 4);
        if (px && !(scale(f, from, *w, *h, px) && (!tiny || scale(f, from, 24, 24, tiny)))) { free(px); px = NULL; }
    }
    if (b) IWICBitmap_Release(b);
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (d) IWICBitmapDecoder_Release(d);
    if (s) IWICStream_Release(s);
    IWICImagingFactory_Release(f);
    return px;
}

/* ---- samples: covers kept on this computer ---- */

enum { LARGE_KEPT = 1000 };   /* of about 150 KB each, those seen last: Windows empties no such folder when the disk is full */

static SRWLOCK kept = SRWLOCK_INIT;   /* the samples' files: not one is read while it goes, and none comes back after it. Before mu, if both */
static volatile LONG turns;           /* goes up when an album gets another cover: what was read before may be the old one */

typedef struct { uint8_t *px; int w, h; double hue; uint64_t of; } shrunk;
typedef struct { uint64_t of; double hue; uint64_t sum; } tail;   /* after the picture in a sample's file. hue: the original's own. sum: of all before it, so half a file is none */

/* A cover's file as a picture, and for a small one its hue; look: also 24 x 24 of it, or NULL. px NULL: it can't be shown. */
static shrunk shrunk_of(const uint8_t *file, size_t n, int side, uint8_t *look)
{
    shrunk s = { .hue = 2 };
    uint8_t tiny[24 * 24 * 4];
    if (file && (s.px = shrink(file, n, side, &s.w, &s.h, side == SMALL ? tiny : NULL))) { s.hue = side == SMALL ? eta_hue(tiny, 24 * 24, 2) : -1; s.of = sum_of(file, n, 0); }
    if (s.px && look) memcpy(look, tiny, sizeof tiny);
    return s;
}

/* Only on this computer's own drives: where a company keeps %LOCALAPPDATA% on a server, there are no samples. */
static bool samples_here(void)
{
    static volatile LONG is;   /* 1: yes, 2: no */
    wchar_t p[LONG_PATH];
    if (!is) is = PathIsNetworkPathW(app_file(L"", p)) ? 2 : 1;
    return is == 1;
}
static wchar_t *sample_file(const char *name, wchar_t *out)
{
    wchar_t w[60];
    swprintf(w, N(w), L"Covers\\%hs", name);
    return app_file(w, out);
}
static wchar_t *sample_of(const char *song, double changed, int side, wchar_t *out) { char name[SAMPLE_NAME]; sample_name(song, changed, side == LARGE, name); return sample_file(name, out); }
static void sample_drop(const char *song, double changed)   /* with `kept` held */
{
    wchar_t p[LONG_PATH];
    DeleteFileW(sample_of(song, changed, SMALL, p)); DeleteFileW(sample_of(song, changed, LARGE, p));
}
/* A sample's own date is `beside`: so a cover.jpg that comes, changes or goes is noticed, though the song's date stays. */
bool sample_there(const char *song, double changed, uint64_t beside)
{
    wchar_t p[LONG_PATH];
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!samples_here()) return true;
    return GetFileAttributesExW(sample_of(song, changed, SMALL, p), GetFileExInfoStandard, &d) && (!beside || beside == ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime));
}
static void sample_date(const wchar_t *p, uint64_t beside)
{
    FILETIME t = { (DWORD)beside, (DWORD)(beside >> 32) };
    HANDLE h = CreateFileW(p, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) { SetFileTime(h, NULL, NULL, &t); CloseHandle(h); }
}


/* The whole file with its tail, if it is as it was written. n 0: only a tail, for an album without a cover, so that nothing looks for one in the music folder at each start. */
static uint8_t *sample_read(const wchar_t *path, size_t *n, tail *t)
{
    AcquireSRWLockShared(&kept);
    FILE *f = _wfopen(path, L"rb");
    if (!f) { ReleaseSRWLockShared(&kept); return NULL; }
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    uint8_t *b = l >= (long)sizeof *t && l < 4 << 20 ? malloc((size_t)l) : NULL;
    rewind(f);
    bool ok = b && fread(b, 1, (size_t)l, f) == (size_t)l;
    fclose(f);
    ReleaseSRWLockShared(&kept);
    if (ok) { *n = (size_t)l - sizeof *t; memcpy(t, b + *n, sizeof *t); ok = sum_of(b, (size_t)l - sizeof t->sum, 0) == t->sum; }
    if (!ok) { free(b); return NULL; }
    return b;
}

/* As a JPEG, or as a PNG where something shows through, with room for the tail after it. */
static uint8_t *pack(const shrunk *s, size_t *n)
{
    IWICImagingFactory *f = NULL;
    IWICBitmap *b = NULL;
    IWICBitmapEncoder *e = NULL;
    IWICBitmapFrameEncode *fr = NULL;
    IPropertyBag2 *b2 = NULL;
    PROPBAG2 how[] = { { .pstrName = L"ImageQuality" }, { .pstrName = L"JpegYCrCbSubsampling" } };
    VARIANT as[] = { { .vt = VT_R4, .fltVal = 0.9f }, { .vt = VT_UI1, .bVal = WICJpegYCrCbSubsampling444 } };   /* all colours kept: red on black would run at this size */
    IStream *m = SHCreateMemStream(NULL, 0);
    bool clear = false;
    uint8_t *out = NULL;
    STATSTG st;
    ULONG got = 0;
    for (int i = 0; i < s->w * s->h && !clear; i++) clear = s->px[4 * i + 3] < 255;
    const GUID *in = clear ? &GUID_WICPixelFormat32bppPBGRA : &GUID_WICPixelFormat32bppBGR;
    WICPixelFormatGUID to = clear ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR;
    if (m && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))
        && SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(f, (UINT)s->w, (UINT)s->h, in, (UINT)s->w * 4, (UINT)(s->w * s->h) * 4, s->px, &b))
        && SUCCEEDED(IWICImagingFactory_CreateEncoder(f, clear ? &GUID_ContainerFormatPng : &GUID_ContainerFormatJpeg, NULL, &e)) && SUCCEEDED(IWICBitmapEncoder_Initialize(e, m, WICBitmapEncoderNoCache))
        && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(e, &fr, &b2)) && (clear || SUCCEEDED(IPropertyBag2_Write(b2, 2, how, as))) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(fr, b2)) && SUCCEEDED(IWICBitmapFrameEncode_SetSize(fr, (UINT)s->w, (UINT)s->h))
        && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(fr, &to)) && SUCCEEDED(IWICBitmapFrameEncode_WriteSource(fr, (IWICBitmapSource *)b, NULL))
        && SUCCEEDED(IWICBitmapFrameEncode_Commit(fr)) && SUCCEEDED(IWICBitmapEncoder_Commit(e)) && SUCCEEDED(IStream_Stat(m, &st, STATFLAG_NONAME)) && (out = malloc((size_t)st.cbSize.QuadPart + sizeof(tail)))) {
        *n = (size_t)st.cbSize.QuadPart;
        if (FAILED(IStream_Seek(m, (LARGE_INTEGER){ 0 }, STREAM_SEEK_SET, NULL)) || FAILED(IStream_Read(m, out, (ULONG)*n, &got)) || got != *n) { free(out); out = NULL; }
    }
    if (b2) IPropertyBag2_Release(b2);
    if (fr) IWICBitmapFrameEncode_Release(fr);
    if (e) IWICBitmapEncoder_Release(e);
    if (b) IWICBitmap_Release(b);
    if (f) IWICImagingFactory_Release(f);
    if (m) IStream_Release(m);
    return out;
}

/* Under another name until it is whole. turn: what it was when the cover was read. Where it can't be written there is none, and all is as without samples. */
static void sample_write(const wchar_t *path, const shrunk *s, LONG turn)
{
    wchar_t p[LONG_PATH], *cut;
    size_t n = 0;
    uint8_t *b = s->px ? pack(s, &n) : malloc(sizeof(tail));
    if (!b) return;
    tail t = { .of = s->of, .hue = s->hue };
    memcpy(b + n, &t, sizeof t);
    t.sum = sum_of(b, n + offsetof(tail, sum), 0);
    memcpy(b + n, &t, sizeof t);
    CreateDirectoryW(app_file(L"Covers", p), NULL);
    wcscpy(p, path);
    cut = wcsrchr(p, L'.');
    swprintf(cut, 20, L"-%08lx.new", GetCurrentThreadId());
    FILE *f = _wfopen(p, L"wb");
    if (f) {
        bool ok = fwrite(b, 1, n + sizeof t, f) == n + sizeof t;
        ok = !fclose(f) && ok;
        AcquireSRWLockExclusive(&kept);
        if (!ok || turn != turns || !MoveFileExW(p, path, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(p);
        ReleaseSRWLockExclusive(&kept);
    }
    free(b);
}

/* The small one says which cover the song has now (the library looks after it), so a large one goes only by that. False: it isn't known. */
static bool sample_says(const char *song, double changed, uint64_t *of)
{
    wchar_t p[LONG_PATH];
    tail t;
    size_t n;
    uint8_t *b = samples_here() ? sample_read(sample_of(song, changed, SMALL, p), &n, &t) : NULL;
    if (b) *of = t.of;
    free(b);
    return b;
}
static void large_keep(const char *song, double changed, const shrunk *s, LONG turn, bool in_library)   /* in_library: also before the library has made its small one */
{
    wchar_t p[LONG_PATH];
    uint64_t of;
    if (s->px && samples_here() && (sample_says(song, changed, &of) ? of == s->of : in_library)) sample_write(sample_of(song, changed, LARGE, p), s, turn);
}

/* Can it be read now? Windows remembers for some seconds that a file on a NAS was there, so this opens it. */
static bool readable(const char *song)
{
    wchar_t w[LONG_PATH];
    FILE *f = _wfopen(wide(song, w, N(w)), L"rb");
    bool ok = f && fgetc(f) != EOF;
    if (f) fclose(f);
    return ok;
}

/* After a cover was read from the music folder: what is kept of another one goes. small: the same at SMALL, or NULL: it is made if it is needed. add: also if there is no sample yet.
 * turn: as for sample_write. False: the song can't be read now, which says nothing about its cover. */
static bool renew(const char *song, double changed, const uint8_t *file, size_t n, const shrunk *s, const shrunk *small, bool add, LONG turn)
{
    wchar_t p[LONG_PATH];
    tail t = { 0 };
    size_t l;
    if (!s->px && !readable(song)) return false;
    if (turn != turns) return true;
    if (samples_here() && (add || sample_there(song, changed, 0))) {
        uint8_t *b = sample_read(sample_of(song, changed, SMALL, p), &l, &t);
        if (!b || t.of != s->of) {
            shrunk own = { 0 };
            if (!s->px) small = s;
            if (!small) { own = shrunk_of(file, n, SMALL, NULL); small = &own; }
            if (small->px || !s->px) sample_write(p, small, turn);
            free(own.px);
        }
        free(b);
    }
    EnterCriticalSection(&mu);
    for (int i = 0; i < npics; i++) if (pics[i]->state >= THERE && pics[i]->changed == changed && pics[i]->of != s->of && !strcmp(pics[i]->song, song)) pics[i]->changed = NAN;   /* never found again: read anew */
    LeaveCriticalSection(&mu);
    return true;
}

bool cover_look(const char *song, double changed, uint64_t beside, uint8_t out[24 * 24 * 4])
{
    wchar_t p[LONG_PATH];
    LONG turn = turns;
    size_t n = 0;
    uint8_t *f = cover_of(song, &n, beside != NO_COVER_FILES || turn);   /* since the folder was listed one may have come */
    shrunk s = shrunk_of(f, n, SMALL, out);
    bool is = s.px, sure = renew(song, changed, f, n, &s, &s, true, turn);
    free(f); free(s.px);
    if (turn != turns) return cover_look(song, changed, beside, out);   /* another cover came meanwhile */
    if (sure && beside && samples_here()) sample_date(sample_of(song, changed, SMALL, p), beside);
    return is;
}

typedef struct { wchar_t name[SAMPLE_NAME]; uint64_t seen; } old_one;
static int by_age(const void *a, const void *b) { uint64_t x = ((const old_one *)a)->seen, y = ((const old_one *)b)->seen; return x < y ? 1 : x > y ? -1 : 0; }   /* the newest first */
void samples_tidy(const shelf *s)
{
    wchar_t p[LONG_PATH];
    char name[SAMPLE_NAME], u[3 * MAX_PATH];
    map stay = { 0 };   /* the value: whether it is a large one */
    old_one *large = NULL;
    int nlarge = 0;
    WIN32_FIND_DATAW d;
    FILETIME now;
    bool unfinished, away = false;
    for (int i = 0; i < s->n; i++) for (int j = 0; j < s->a[i].n && !away; j++) {
        const song *g = s->a[i].songs[j];
        away = g->changed < 0 && GetFileAttributesW(wide(g->path, p, N(p))) == INVALID_FILE_ATTRIBUTES;   /* its folder went off while it was read: the date it had isn't known now */
        for (int k = 0; k < 2; k++) { sample_name(g->path, g->changed, k, name); *map_at(&stay, name, true) = k ? &stay : NULL; }
    }
    GetSystemTimeAsFileTime(&now);
    HANDLE h = away || !samples_here() ? INVALID_HANDLE_VALUE : FindFirstFileW(sample_file("*", p), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !sample_ours(utf8(d.cFileName, u, sizeof u), &unfinished)) continue;
            void **v = map_at(&stay, u, false);
            if (unfinished ? (LONG)(now.dwHighDateTime - d.ftLastWriteTime.dwHighDateTime) > 400 : !v) DeleteFileW(sample_file(u, p));   /* 400: two days; another thread may be writing it now */
            else if (v && *v) {
                if (!(nlarge & 255) && !(large = realloc(large, ((size_t)nlarge + 256) * sizeof *large))) abort();
                wcscpy(large[nlarge].name, d.cFileName);
                large[nlarge++].seen = (uint64_t)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
            }
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    if (nlarge > LARGE_KEPT) qsort(large, (size_t)nlarge, sizeof *large, by_age);
    for (int i = LARGE_KEPT; i < nlarge; i++) DeleteFileW(sample_file(utf8(large[i].name, u, sizeof u), p));
    free(large);
    map_free(&stay);
}

/* Half of these threads are for the samples, so that they show even while the others wait for a NAS that is off. */
static int letter_of(const char *path) { int c = (path[0] | 32) - 'a'; return c < 0 || c > 25 || path[1] != ':' ? -1 : c; }
bool on_hard_disk(const char *path)
{
    static volatile LONG drive[26];   /* 1 a hard disk, 2 not */
    int c = letter_of(path);
    if (c < 0) return false;
    if (!drive[c]) {
        wchar_t p[] = L"\\\\.\\A:";
        STORAGE_PROPERTY_QUERY q = { .PropertyId = StorageDeviceSeekPenaltyProperty, .QueryType = PropertyStandardQuery };
        DEVICE_SEEK_PENALTY_DESCRIPTOR s = { 0 };
        DWORD n = 0;
        p[4] = (wchar_t)(L'A' + c);
        HANDLE h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);   /* access 0: only asks about it, which needs no rights */
        bool is = h != INVALID_HANDLE_VALUE && DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &s, sizeof s, &n, NULL) && n >= sizeof s && s.IncursSeekPenalty;
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        drive[c] = is ? 1 : 2;
    }
    return drive[c] == 1;
}
static SRWLOCK *turn_of(const char *song) { static SRWLOCK turn[26]; return on_hard_disk(song) ? &turn[letter_of(song)] : NULL; }   /* whose turn it is on a hard disk; NULL: no need to wait */

static DWORD WINAPI reader(void *arg)
{
    bool nas = arg != NULL;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        char *song = NULL;
        picture *p = NULL;
        double changed = 0;
        EnterCriticalSection(&mu);
        for (int i = 0; i < npics; i++) if (pics[i]->state == WAITING && pics[i]->nas == nas && !(nas && pics[i]->row && pics[i]->frame < row_frame) && (!p || pics[i]->used > p->used)) p = pics[i];   /* what was asked for last is on screen. One that left the row before its turn isn't read */
        if (p) { p->state = BUSY; song = _strdup(p->song); changed = p->changed; }
        LeaveCriticalSection(&mu);
        if (!p) { WaitForSingleObject(wake[nas], INFINITE); continue; }
        size_t n = 0;
        LONG when = turns;
        uint8_t *f = NULL;
        shrunk s = { .hue = 2 };
        bool sure = true, done = nas;
        if (nas) {
            SRWLOCK *turn = song ? turn_of(song) : NULL;
            if (turn) AcquireSRWLockExclusive(turn);
            f = song ? cover_file(song, &n) : NULL;
            if (turn) ReleaseSRWLockExclusive(turn);
            s = shrunk_of(f, n, p->side, NULL);
            if (song) sure = renew(song, changed, f, n, &s, p->side == SMALL ? &s : NULL, false, when);
            if (song && sure && p->side == LARGE) large_keep(song, changed, &s, when, p->row);
        } else if (song && samples_here()) {
            wchar_t w[LONG_PATH];
            tail t;
            uint64_t of = 0;
            FILETIME now;
            done = (f = sample_read(sample_of(song, changed, p->side, w), &n, &t)) && (p->side == SMALL || (sample_says(song, changed, &of) && of == t.of)) && (!n || (s.px = shrink(f, n, p->side, &s.w, &s.h, NULL)));
            if (done && p->side == LARGE) { GetSystemTimeAsFileTime(&now); sample_date(w, (uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime); }   /* when it was seen last */
            if (done) { s.hue = t.hue; s.of = t.of; }
        }
        EnterCriticalSection(&mu);
        for (int i = 0; i < npics && !nas && done; i++) if (pics[i]->state == THERE && pics[i]->of != s.of && pics[i]->changed == changed && !strcmp(pics[i]->song, song)) { free(s.px); s.px = NULL; done = false; }   /* the large one was faster, and is another picture */
        if (!done) { p->nas = true; p->state = WAITING; }
        else { p->px = s.px; p->w = s.w; p->h = s.h; p->hue = s.hue; p->of = s.of; p->away = sure ? 0 : GetTickCount64(); p->came = now_s(); p->state = s.px ? THERE : NONE; }
        LeaveCriticalSection(&mu);
        free(f); free(song);
        if (done) PostMessageW(tell_wnd, tell_msg, 0, 0); else ReleaseSemaphore(wake[1], 1, NULL);
    }
    return 0;
}
void covers_start(HWND h, UINT msg)
{
    tell_wnd = h; tell_msg = msg;
    InitializeCriticalSection(&mu);
    for (int i = 0; i < 2; i++) wake[i] = CreateSemaphoreW(NULL, 0, 1 << 20, NULL);
    for (int i = 0; i < 6; i++) { HANDLE t = CreateThread(NULL, 0, reader, i % 2 ? (void *)1 : NULL, 0, NULL); if (t) CloseHandle(t); }
}

static void drop(picture *p) { for (size_t i = 0; i < N(p->on); i++) if (p->on[i].b) ID2D1Bitmap_Release(p->on[i].b); free(p->px); free(p->song); free(p); }

void cover_gone(const char *song, double changed)
{
    AcquireSRWLockExclusive(&kept);
    sample_drop(song, changed);
    ReleaseSRWLockExclusive(&kept);
}
void cover_changed(const char *folder, const shelf *s)
{
    AcquireSRWLockExclusive(&kept);
    InterlockedIncrement(&turns);
    for (int i = 0; folder && s && i < s->n; i++) for (int j = 0; j < s->a[i].n; j++) {
        const song *g = s->a[i].songs[j];
        if (in_album_folder(g->path, folder)) sample_drop(g->path, g->changed);
    }
    EnterCriticalSection(&mu);
    for (int i = 0; i < npics; i++) if (pics[i]->changed == pics[i]->changed && (!folder || in_album_folder(pics[i]->song, folder))) {
        sample_drop(pics[i]->song, pics[i]->changed);
        pics[i]->changed = NAN;   /* never found again */
    }
    LeaveCriticalSection(&mu);
    ReleaseSRWLockExclusive(&kept);
}
picture *picture_read(const uint8_t *file, size_t n, int side, int *w, int *h)
{
    bool own = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IWICImagingFactory *f = NULL;
    IStream *s = SHCreateMemStream(file, (UINT)n);
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    UINT W = 0, H = 0;
    picture *p = NULL;
    if (s && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f)) && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, s, NULL, WICDecodeMetadataCacheOnDemand, &d))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr)) && SUCCEEDED(IWICBitmapFrameDecode_GetSize(fr, &W, &H)) && (p = calloc(1, sizeof *p)) && !(p->px = shrink(file, n, side, &p->w, &p->h, NULL))) { free(p); p = NULL; }
    *w = (int)W; *h = (int)H;
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (d) IWICBitmapDecoder_Release(d);
    if (f) IWICImagingFactory_Release(f);
    if (s) IStream_Release(s);
    if (own) CoUninitialize();
    return p;
}
void picture_free(picture *p) { if (p) drop(p); }
bool picture_look(const uint8_t *file, size_t n, uint8_t px[24 * 24 * 4]) { int w, h; uint8_t *b = shrink(file, n, SMALL, &w, &h, px); free(b); return b; }
void picture_fit(const picture *p, float *w, float *h) { float most = (float)(p->w > p->h ? p->w : p->h); *w = 0.5f * (float)p->w / most; *h = 0.5f * (float)p->h / most; }

static picture *find(const char *song, double changed, bool large, bool row)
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
        if (npics < (int)N(pics) && (p = calloc(1, sizeof *p)) && (p->song = _strdup(song))) { p->changed = changed; p->side = side; p->row = row; p->frame = row_frame + 1; pics[npics++] = p; ReleaseSemaphore(wake[0], 1, NULL); } else { free(p); p = NULL; }
    }
    if (p) p->used = ++tick;
    if (p && p->state == WAITING && p->nas && p->row && (!row || p->frame < row_frame)) ReleaseSemaphore(wake[1], 1, NULL);   /* it was passed over, as it had left the row */
    if (p && row) p->frame = row_frame + 1; else if (p) p->row = false;
    if (p && p->state == NONE && p->away && GetTickCount64() - p->away > 60000) { p->state = WAITING; ReleaseSemaphore(wake[1], 1, NULL); }   /* is the folder back? */
    LeaveCriticalSection(&mu);
    return p;
}
picture *cover(const char *song, double changed, bool large, bool *none)
{
    picture *p = song && song[0] ? find(song, changed, large, false) : NULL;
    int s = NONE;
    if (p) { EnterCriticalSection(&mu); s = p->state; LeaveCriticalSection(&mu); }
    if (large && p && s != THERE) return cover(song, changed, false, none);   /* the small one until the large one is there, or while its folder is away */
    if (none) *none = s == NONE;
    return s == THERE ? p : NULL;
}
picture *cover_in_row(const char *song, double changed, bool large, double *came)
{
    picture *p = song && song[0] ? find(song, changed, large, true) : NULL, *is = NULL;
    if (p) { EnterCriticalSection(&mu); if (p->state == THERE) { is = p; if (came) *came = p->came; } LeaveCriticalSection(&mu); }
    return is;
}
void row_drawn(void) { EnterCriticalSection(&mu); row_frame++; LeaveCriticalSection(&mu); }
bool cover_hue(const char *song, double changed, double *hue)
{
    picture *p = find(song, changed, false, false);
    bool ok = false;
    if (p) { EnterCriticalSection(&mu); ok = p->state >= THERE; *hue = p->hue; LeaveCriticalSection(&mu); }
    return ok;
}

bool cover_is(const char *song, double changed, uint64_t *of)
{
    picture *p = find(song, changed, false, false);
    bool ok = false;
    if (p) { EnterCriticalSection(&mu); if ((ok = p->state >= THERE)) *of = p->of; LeaveCriticalSection(&mu); }
    return ok;
}
bool cover_second(const char *song, double changed, double *main, float c[3], bool *two)
{
    bool none;
    picture *p = cover(song, changed, false, &none);
    *two = false;
    if (!p) { if (none) *main = -1; return none; }
    int side = p->w < p->h ? p->w : p->h;
    *two = eta_glow_second(p->px + 4 * ((size_t)((p->h - side) / 2) * (size_t)p->w + (size_t)((p->w - side) / 2)), side, p->w * 4, 2, main, c);
    return true;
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
void draw_picture(view *v, picture *p, box to, float alpha)
{
    ID2D1Bitmap *b = bitmap(v, p);
    float side = (float)(p->w < p->h ? p->w : p->h), x = ((float)p->w - side) / 2, y = ((float)p->h - side) / 2;
    if (!b) return;
    D2D1_RECT_F s = { x, y, x + side, y + side }, d = rect(to);
    ID2D1RenderTarget_DrawBitmap(v->t, b, &d, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &s);
}

void draw_round(view *v, picture *p, float x, float y, float r)
{
    ID2D1Bitmap *b = bitmap(v, p);
    ID2D1BitmapBrush *with_ = NULL;
    float side = (float)(p->w < p->h ? p->w : p->h), k = 2 * r / side;
    if (!b) return;
    D2D1_BITMAP_BRUSH_PROPERTIES how = { D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR };
    D2D1_BRUSH_PROPERTIES is = { 1, { { { k, 0, 0, k, x - k * (float)p->w / 2, y - k * (float)p->h / 2 } } } };
    if (FAILED(v->t->lpVtbl->CreateBitmapBrush(v->t, b, &how, &is, &with_))) return;
    D2D1_ELLIPSE e = { { x, y }, r, r };
    ID2D1RenderTarget_FillEllipse(v->t, &e, (ID2D1Brush *)with_);
    ID2D1BitmapBrush_Release(with_);
}

/* ---- leaning pictures ---- */

static float lean_height(lean l, float x) { return l.right - l.left < 0.01f ? l.hl : l.hl + (l.hr - l.hl) * (x - l.left) / (l.right - l.left); }
static float lean_place(lean l, float x) { return (x - l.left) * l.hr / ((x - l.left) * l.hr + (l.right - x) * l.hl); }   /* in the picture, 0 to 1: the nearer edge has more room */
static void four(view *v, D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_POINT_2F c, D2D1_POINT_2F d, ID2D1Brush *with_)
{
    ID2D1PathGeometry *g = NULL;
    ID2D1GeometrySink *k = NULL;
    if (FAILED(ID2D1Factory_CreatePathGeometry(d2d, &g))) return;
    if (SUCCEEDED(ID2D1PathGeometry_Open(g, &k))) {
        ID2D1GeometrySink_BeginFigure(k, a, D2D1_FIGURE_BEGIN_FILLED);
        ID2D1GeometrySink_AddLine(k, b); ID2D1GeometrySink_AddLine(k, c); ID2D1GeometrySink_AddLine(k, d);
        ID2D1GeometrySink_EndFigure(k, D2D1_FIGURE_END_CLOSED);
        if (SUCCEEDED(ID2D1GeometrySink_Close(k))) ID2D1RenderTarget_FillGeometry(v->t, (ID2D1Geometry *)g, with_, NULL);
        ID2D1GeometrySink_Release(k);
    }
    ID2D1PathGeometry_Release(g);
}
/* Lines with round ends, and what is made of glass (stage.c). */
static ID2D1StrokeStyle *round_ends(void)
{
    static ID2D1StrokeStyle *s;
    D2D1_STROKE_STYLE_PROPERTIES p = { D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_SOLID, 0 };
    if (!s && FAILED(ID2D1Factory_CreateStrokeStyle(d2d, &p, NULL, 0, &s))) s = NULL;
    return s;
}
static ID2D1PathGeometry *line_through(const D2D1_POINT_2F *p, int n)
{
    ID2D1PathGeometry *g = NULL;
    ID2D1GeometrySink *k = NULL;
    if (FAILED(ID2D1Factory_CreatePathGeometry(d2d, &g))) return NULL;
    if (FAILED(ID2D1PathGeometry_Open(g, &k))) { ID2D1PathGeometry_Release(g); return NULL; }
    ID2D1GeometrySink_BeginFigure(k, p[0], D2D1_FIGURE_BEGIN_HOLLOW);
    ID2D1GeometrySink_AddLines(k, p + 1, (UINT32)(n - 1));
    ID2D1GeometrySink_EndFigure(k, D2D1_FIGURE_END_OPEN);
    ID2D1GeometrySink_Close(k);
    ID2D1GeometrySink_Release(k);
    return g;
}
void stroke(view *v, const D2D1_POINT_2F *p, int n, float w, ink c)
{
    ID2D1PathGeometry *g = line_through(p, n);
    if (!g) return;
    ID2D1RenderTarget_DrawGeometry(v->t, (ID2D1Geometry *)g, with(v, c), w, round_ends());
    ID2D1PathGeometry_Release(g);
}
void glass_line(view *v, const D2D1_POINT_2F *p, int n, float w, ink c, float light)
{
    ID2D1PathGeometry *g = line_through(p, n), *body = NULL;
    ID2D1GeometrySink *k = NULL;
    if (!g) return;
    if (SUCCEEDED(ID2D1Factory_CreatePathGeometry(d2d, &body)) && SUCCEEDED(ID2D1PathGeometry_Open(body, &k))) {
        ID2D1GeometrySink_SetFillMode(k, D2D1_FILL_MODE_WINDING);
        ID2D1PathGeometry_Widen(g, w, round_ends(), NULL, 0.1f, (ID2D1SimplifiedGeometrySink *)k);
        ID2D1GeometrySink_Close(k);
        ID2D1GeometrySink_Release(k);
        ID2D1RenderTarget_FillGeometry(v->t, (ID2D1Geometry *)body, with(v, c), NULL);
        for (int side = 1; side >= -1; side -= 2) {   /* what of it isn't covered by itself, moved a little: its edge towards the light, and the other one */
            ID2D1PathGeometry *e = NULL;
            D2D1_MATRIX_3X2_F m = { 0 };
            m._11 = m._22 = 1; m._31 = 0.7f * light * (float)side; m._32 = 1.5f * light * (float)side;
            if (FAILED(ID2D1Factory_CreatePathGeometry(d2d, &e))) break;
            if (SUCCEEDED(ID2D1PathGeometry_Open(e, &k))) {
                ID2D1PathGeometry_CombineWithGeometry(body, (ID2D1Geometry *)body, D2D1_COMBINE_MODE_EXCLUDE, &m, 0.1f, (ID2D1SimplifiedGeometrySink *)k);
                ID2D1GeometrySink_Close(k);
                ID2D1GeometrySink_Release(k);
                ID2D1RenderTarget_FillGeometry(v->t, (ID2D1Geometry *)e, with(v, grey(1, (side > 0 ? 0.6f : 0.18f) * fminf(1, 1.4f * c.a))), NULL);
            }
            ID2D1PathGeometry_Release(e);
        }
    }
    if (body) ID2D1PathGeometry_Release(body);
    ID2D1PathGeometry_Release(g);
}
void glow(view *v, float x, float y, float rx, float ry, const D2D1_GRADIENT_STOP *s, int n)
{
    ID2D1GradientStopCollection *c = NULL;
    ID2D1RadialGradientBrush *b = NULL;
    D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES p = { { x, y }, { 0, 0 }, rx, ry };
    D2D1_ELLIPSE e = { { x, y }, rx, ry };
    if (FAILED(v->t->lpVtbl->CreateGradientStopCollection(v->t, s, (UINT32)n, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) return;
    if (SUCCEEDED(ID2D1RenderTarget_CreateRadialGradientBrush(v->t, &p, NULL, c, &b))) { ID2D1RenderTarget_FillEllipse(v->t, &e, (ID2D1Brush *)b); ID2D1RadialGradientBrush_Release(b); }
    ID2D1GradientStopCollection_Release(c);
}
void edge_light(view *v, box b, float r, float a)
{
    ID2D1GradientStopCollection *c = NULL;
    ID2D1LinearGradientBrush *l = NULL;
    D2D1_GRADIENT_STOP s[] = { { 0, grey(1, 0.85f * a) }, { 0.5f, grey(1, 0.08f * a) }, { 1, grey(1, 0.45f * a) } };
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES p = { { b.x, b.y }, { b.x + b.w, b.y + b.h } };
    D2D1_ROUNDED_RECT q = rounded(inset(b, 0.5f), r);
    if (FAILED(v->t->lpVtbl->CreateGradientStopCollection(v->t, s, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) return;
    if (SUCCEEDED(ID2D1RenderTarget_CreateLinearGradientBrush(v->t, &p, NULL, c, &l))) { ID2D1RenderTarget_DrawRoundedRectangle(v->t, &q, (ID2D1Brush *)l, 1, NULL); ID2D1LinearGradientBrush_Release(l); }
    ID2D1GradientStopCollection_Release(c);
}
void shape(view *v, const D2D1_POINT_2F *p, int n, float y0, float y1, ink top, ink bottom, ink edge_top, ink edge_bottom)
{
    ID2D1PathGeometry *g = NULL;
    ID2D1GeometrySink *k = NULL;
    if (FAILED(ID2D1Factory_CreatePathGeometry(d2d, &g))) return;
    if (SUCCEEDED(ID2D1PathGeometry_Open(g, &k))) {
        ID2D1GeometrySink_BeginFigure(k, p[0], D2D1_FIGURE_BEGIN_FILLED);
        ID2D1GeometrySink_AddLines(k, p + 1, (UINT32)(n - 1));
        ID2D1GeometrySink_EndFigure(k, D2D1_FIGURE_END_CLOSED);
        bool ok = SUCCEEDED(ID2D1GeometrySink_Close(k));
        ID2D1GeometrySink_Release(k);
        for (int line = 0; ok && line < 2; line++) {
            D2D1_GRADIENT_STOP s[] = { { 0, line ? edge_top : top }, { 1, line ? edge_bottom : bottom } };
            D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES q = { { 0, y0 }, { 0, y1 } };
            ID2D1GradientStopCollection *c = NULL;
            ID2D1LinearGradientBrush *b = NULL;
            if (FAILED(v->t->lpVtbl->CreateGradientStopCollection(v->t, s, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) break;
            if (SUCCEEDED(ID2D1RenderTarget_CreateLinearGradientBrush(v->t, &q, NULL, c, &b))) {
                if (line) ID2D1RenderTarget_DrawGeometry(v->t, (ID2D1Geometry *)g, (ID2D1Brush *)b, 1, NULL); else ID2D1RenderTarget_FillGeometry(v->t, (ID2D1Geometry *)g, (ID2D1Brush *)b, NULL);
                ID2D1LinearGradientBrush_Release(b);
            }
            ID2D1GradientStopCollection_Release(c);
        }
    }
    ID2D1PathGeometry_Release(g);
}
void lean_fill(view *v, lean l, ink c)
{
    four(v, (D2D1_POINT_2F){ l.left, l.y - l.hl / 2 }, (D2D1_POINT_2F){ l.right, l.y - l.hr / 2 }, (D2D1_POINT_2F){ l.right, l.y + l.hr / 2 }, (D2D1_POINT_2F){ l.left, l.y + l.hl / 2 }, with(v, c));
}
void lean_floor(view *v, lean l, float down, float h, ink top, ink bottom)
{
    float yl = l.y + l.hl / 2 + down, yr = l.y + l.hr / 2 + down, m = l.right - l.left < 0.01f ? 0 : (yr - yl) / (l.right - l.left), q = h / (1 + m * m);
    D2D1_GRADIENT_STOP s[] = { { 0, top }, { 1, bottom } };
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES p = { { l.left, yl }, { l.left - m * q, yl + q } };   /* square to the edge, so it fades alike everywhere */
    ID2D1GradientStopCollection *c = NULL;
    ID2D1LinearGradientBrush *g = NULL;
    if (FAILED(v->t->lpVtbl->CreateGradientStopCollection(v->t, s, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) return;
    if (SUCCEEDED(ID2D1RenderTarget_CreateLinearGradientBrush(v->t, &p, NULL, c, &g))) {
        four(v, (D2D1_POINT_2F){ l.left, yl }, (D2D1_POINT_2F){ l.right, yr }, (D2D1_POINT_2F){ l.right, yr + h }, (D2D1_POINT_2F){ l.left, yl + h }, (ID2D1Brush *)g);
        ID2D1LinearGradientBrush_Release(g);
    }
    ID2D1GradientStopCollection_Release(c);
}
/* In upright columns that end where the screen's own do: each is as high as the picture is there, so the edges are smooth, and none overlaps the next. */
lean leaning_box(float x, float y, float size, float tilt, float w, float h)
{
    float cs = cosf(tilt), sn = sinf(tilt), deep = 0.45f, near_ = 1 / (1 - deep * w * sn), far_ = 1 / (1 + deep * w * sn);   /* the edge towards the middle is the far one */
    return (lean){ x - w * cs * size * far_, x + w * cs * size * near_, y, 2 * h * size * far_, 2 * h * size * near_ };
}
static void lean_part(view *v, picture *p, float x, float y, float wide_, float tall, lean l, float down, float refl, float alpha)
{
    ID2D1Bitmap *b = bitmap(v, p);
    if (!b || l.right - l.left < 0.01f) return;
    float px = 96 / v->dpi, step = floorf(fmaxf(v->dpi / 96, 1)) * px;   /* one pixel; two on a 200% screen */
    bool flat = fabsf(l.hr - l.hl) < 0.01f;
    D2D1_MATRIX_3X2_F turned = { ._11 = 1, ._22 = -1 }, one = { ._11 = 1, ._22 = 1 };
    if (refl > 0) ID2D1RenderTarget_SetTransform(v->t, &turned);
    for (float a = fmaxf(l.left, 0), z; a < l.right && a < v->w; a = z) {
        z = flat ? l.right : fminf((floorf(a / step + 0.01f) + 1) * step, l.right);
        float h = lean_height(l, (a + z) / 2), part = refl > 0 ? fminf(refl / h, 1) : 1, top = l.y - h / 2;
        D2D1_RECT_F s = { x + wide_ * lean_place(l, a), y + tall * (1 - part), x + wide_ * lean_place(l, z), y + tall }, d = { a, top, z, top + h };
        if (refl > 0) { d.bottom = -(l.y + h / 2 + down); d.top = d.bottom - h * part; }
        ID2D1RenderTarget_DrawBitmap(v->t, b, &d, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &s);
    }
    if (refl > 0) ID2D1RenderTarget_SetTransform(v->t, &one);
}
void draw_lean(view *v, picture *p, lean l, float down, float refl, float alpha)
{
    float side = (float)(p->w < p->h ? p->w : p->h);
    lean_part(v, p, ((float)p->w - side) / 2, ((float)p->h - side) / 2, side, side, l, down, refl, alpha);
}
void draw_lean_whole(view *v, picture *p, lean l) { lean_part(v, p, 0, 0, (float)p->w, (float)p->h, l, 0, 0, 1); }
enum { BLURRED = 160 };
/* Direct2D's own blur needs a newer kind of target: pictures of it, made once for each window: the square, and it turned to the left and to the right as far as covers turn, as a whole:
 * most of them stand like that, and one piece is drawn much faster than column by column. The colour comes when it is drawn. */
static ID2D1Bitmap *blurred(view *v, lean l, bool turned)
{
    static ID2D1Bitmap *kept[3];
    static unsigned on;
    int k = !turned ? 0 : l.hl > l.hr ? 1 : 2;
    if (on != v->target) { for (int i = 0; i < 3; i++) if (kept[i]) { ID2D1Bitmap_Release(kept[i]); kept[i] = NULL; } on = v->target; }
    if (kept[k]) return kept[k];
    static uint8_t px[BLURRED * BLURRED];
    float g[BLURRED + 1], tall = fmaxf(l.hl, l.hr);
    for (int i = 0; i <= BLURRED; i++) { double u = ((i + 0.5) / BLURRED - 0.5) * (1 + 2 * GLOW_ROOM), s = 0.05 * 1.41421356; g[i] = (float)(erf((u + 0.5) / s) - erf((u - 0.5) / s)) / 2; }
#define SOFT(at_) (g[(int)(at_)] + (g[(int)(at_) + 1] - g[(int)(at_)]) * ((at_) - (float)(int)(at_)))
    for (int i = 0; i < BLURRED; i++) {
        float x = l.left + (l.right - l.left) * ((float)i + 0.5f) / BLURRED, h = turned ? lean_height(l, x) / tall : 1, a = turned ? fmaxf(BLURRED * lean_place(l, x) - 0.5f, 0) : (float)i;
        for (int j = 0; j < BLURRED; j++) {
            float y = (((float)j + 0.5f) / BLURRED - 0.5f) / h;
            px[j * BLURRED + i] = fabsf(y) < 0.5f ? (uint8_t)(255 * SOFT(a) * SOFT(fmaxf((y + 0.5f) * BLURRED - 0.5f, 0)) + 0.5f) : 0;
        }
    }
#undef SOFT
    D2D1_BITMAP_PROPERTIES q = { { DXGI_FORMAT_A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96 };
    if (FAILED(ID2D1RenderTarget_CreateBitmap(v->t, ((D2D1_SIZE_U){ BLURRED, BLURRED }), px, BLURRED, &q, &kept[k]))) kept[k] = NULL;
    return kept[k];
}
void lean_glow(view *v, lean l, bool turned, ink c)
{
    if (l.right - l.left < 0.01f || l.right <= 0 || l.left >= v->w) return;
    bool whole = turned || fabsf(l.hr - l.hl) < 0.01f;
    ID2D1Bitmap *b = blurred(v, l, turned);
    if (!b) return;
    float step = 4 * floorf(fmaxf(v->dpi / 96, 1)) * 96 / v->dpi;   /* it is so soft that wider columns do */
    ID2D1RenderTarget_SetAntialiasMode(v->t, D2D1_ANTIALIAS_MODE_ALIASED);   /* a mask can't be drawn otherwise; nothing is left of it at its edges */
    if (whole) {
        float h = fmaxf(l.hl, l.hr);
        D2D1_RECT_F s = { 0, 0, BLURRED, BLURRED }, d = { l.left, l.y - h / 2, l.right, l.y + h / 2 };
        ID2D1RenderTarget_FillOpacityMask(v->t, b, with(v, c), D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &d, &s);
    } else for (float a = fmaxf(l.left, 0), z; a < l.right && a < v->w; a = z) {
        z = fminf((floorf(a / step + 0.01f) + 1) * step, l.right);
        float h = lean_height(l, (a + z) / 2);
        D2D1_RECT_F s = { BLURRED * lean_place(l, a), 0, BLURRED * lean_place(l, z), BLURRED }, d = { a, l.y - h / 2, z, l.y + h / 2 };
        ID2D1RenderTarget_FillOpacityMask(v->t, b, with(v, c), D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &d, &s);
    }
    ID2D1RenderTarget_SetAntialiasMode(v->t, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}
