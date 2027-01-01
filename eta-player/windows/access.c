/* Screen readers (Narrator, NVDA): the spots of a window as IAccessible's children. What is drawn is what they read. SPDX-License-Identifier: MIT */
#include "app.h"
#include <oleacc.h>

typedef struct { IAccessible i; LONG refs; view *v; HWND h; } object;
/* Child 1 is the first spot that is more than a place for the mouse. */
static spot *child(const object *o, VARIANT c)
{
    if (!IsWindow(o->h) || c.vt != VT_I4 || c.lVal < 1) return NULL;
    long n = 0;
    for (int i = 0; i < o->v->nspots; i++) if (o->v->spots[i].role != ROLE_AREA && ++n == c.lVal) return &o->v->spots[i];
    return NULL;
}
static bool self(VARIANT c) { return c.vt == VT_I4 && c.lVal == CHILDID_SELF; }
static long number(const view *v, int id, int arg) { long n = 0; for (int i = 0; i < v->nspots; i++) { if (v->spots[i].role == ROLE_AREA) continue; n++; if (v->spots[i].id == id && v->spots[i].arg == arg) return n; } return 0; }

static HRESULT STDMETHODCALLTYPE ask_for(IAccessible *t, REFIID id, void **out)
{
    if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IDispatch) && !IsEqualIID(id, &IID_IAccessible)) { *out = NULL; return E_NOINTERFACE; }
    IAccessible_AddRef(t);
    *out = t;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE add_ref(IAccessible *t) { return (ULONG)InterlockedIncrement(&((object *)t)->refs); }
static ULONG STDMETHODCALLTYPE release(IAccessible *t) { LONG n = InterlockedDecrement(&((object *)t)->refs); if (!n) free(t); return (ULONG)n; }
static HRESULT STDMETHODCALLTYPE type_count(IAccessible *t, UINT *n) { (void)t; *n = 0; return S_OK; }
static HRESULT STDMETHODCALLTYPE type_info(IAccessible *t, UINT i, LCID l, ITypeInfo **out) { (void)t; (void)i; (void)l; *out = NULL; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE ids_of(IAccessible *t, REFIID r, LPOLESTR *s, UINT n, LCID l, DISPID *d) { (void)t; (void)r; (void)s; (void)n; (void)l; (void)d; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE invoke(IAccessible *t, DISPID d, REFIID r, LCID l, WORD f, DISPPARAMS *p, VARIANT *v, EXCEPINFO *e, UINT *a) { (void)t; (void)d; (void)r; (void)l; (void)f; (void)p; (void)v; (void)e; (void)a; return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE parent(IAccessible *t, IDispatch **out) { return AccessibleObjectFromWindow(((object *)t)->h, (DWORD)OBJID_WINDOW, &IID_IDispatch, (void **)out); }
static HRESULT STDMETHODCALLTYPE count(IAccessible *t, LONG *n) { const view *v = ((object *)t)->v; *n = 0; for (int i = 0; i < v->nspots; i++) *n += v->spots[i].role != ROLE_AREA; return S_OK; }
static HRESULT STDMETHODCALLTYPE get_child(IAccessible *t, VARIANT c, IDispatch **out) { (void)t; (void)c; *out = NULL; return S_FALSE; }   /* simple elements: this object answers for them */
static HRESULT STDMETHODCALLTYPE name(IAccessible *t, VARIANT c, BSTR *out)
{
    const spot *s = child((object *)t, c);
    *out = self(c) ? SysAllocString(L"ETA Player") : s ? SysAllocString(s->name) : NULL;
    return self(c) || s ? S_OK : E_INVALIDARG;
}
static HRESULT STDMETHODCALLTYPE no_text(IAccessible *t, VARIANT c, BSTR *out) { (void)t; (void)c; *out = NULL; return S_FALSE; }
static HRESULT STDMETHODCALLTYPE description(IAccessible *t, VARIANT c, BSTR *out) { const spot *s = child((object *)t, c); *out = s && s->tip[0] && wcscmp(s->tip, s->name) ? SysAllocString(s->tip) : NULL; return *out ? S_OK : S_FALSE; }
static HRESULT STDMETHODCALLTYPE role(IAccessible *t, VARIANT c, VARIANT *out)
{
    static const LONG R[] = { ROLE_SYSTEM_PUSHBUTTON, ROLE_SYSTEM_CHECKBUTTON, ROLE_SYSTEM_RADIOBUTTON, ROLE_SYSTEM_LISTITEM, ROLE_SYSTEM_SLIDER, ROLE_SYSTEM_STATICTEXT };
    const spot *s = child((object *)t, c);
    out->vt = VT_I4;
    out->lVal = s ? R[s->role] : ROLE_SYSTEM_CLIENT;
    return self(c) || s ? S_OK : E_INVALIDARG;
}
static HRESULT STDMETHODCALLTYPE state(IAccessible *t, VARIANT c, VARIANT *out)
{
    const object *o = (object *)t;
    const spot *s = child(o, c);
    out->vt = VT_I4;
    out->lVal = STATE_SYSTEM_FOCUSABLE;
    if (!s) return self(c) ? S_OK : E_INVALIDARG;
    if (s->off) out->lVal = STATE_SYSTEM_UNAVAILABLE;
    if (s->role == ROLE_ROW) out->lVal |= STATE_SYSTEM_SELECTABLE | (s->on ? STATE_SYSTEM_SELECTED : 0); else if (s->on) out->lVal |= STATE_SYSTEM_CHECKED;
    if (s->id == o->v->focus_id && s->arg == o->v->focus_arg && GetFocus() == o->h) out->lVal |= STATE_SYSTEM_FOCUSED;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE help_topic(IAccessible *t, BSTR *f, VARIANT c, LONG *n) { (void)t; (void)c; *f = NULL; *n = 0; return S_FALSE; }
static HRESULT STDMETHODCALLTYPE focus(IAccessible *t, VARIANT *out)
{
    const object *o = (object *)t;
    out->vt = VT_EMPTY;
    if (GetFocus() != o->h) return S_FALSE;
    out->vt = VT_I4;
    out->lVal = number(o->v, o->v->focus_id, o->v->focus_arg);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE selection(IAccessible *t, VARIANT *out) { (void)t; out->vt = VT_EMPTY; return S_FALSE; }
static HRESULT STDMETHODCALLTYPE action(IAccessible *t, VARIANT c, BSTR *out) { const spot *s = child((object *)t, c); *out = s && s->role != ROLE_SLIDER && s->role != ROLE_TEXT ? SysAllocString(s->role == ROLE_ROW ? L"Play" : L"Press") : NULL; return *out ? S_OK : S_FALSE; }
static HRESULT STDMETHODCALLTYPE choose(IAccessible *t, LONG flags, VARIANT c)
{
    object *o = (object *)t;
    const spot *s = child(o, c);
    if (!s) return E_INVALIDARG;
    if (flags & SELFLAG_TAKEFOCUS) { SetFocus(o->h); o->v->focus_id = s->id; o->v->focus_arg = s->arg; o->v->ring = true; redraw(); }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE location(IAccessible *t, LONG *x, LONG *y, LONG *w, LONG *h, VARIANT c)
{
    const object *o = (object *)t;
    const spot *s = child(o, c);
    float k = o->v->dpi / 96;
    box b = s ? s->b : at(0, 0, o->v->w, o->v->h_);
    POINT p = { (LONG)(b.x * k), (LONG)(b.y * k) };
    if (!s && !self(c)) return E_INVALIDARG;
    ClientToScreen(o->h, &p);
    *x = p.x; *y = p.y; *w = (LONG)(b.w * k); *h = (LONG)(b.h * k);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE navigate(IAccessible *t, LONG d, VARIANT c, VARIANT *out)
{
    LONG n;
    count(t, &n);
    LONG to = d == NAVDIR_FIRSTCHILD ? 1 : d == NAVDIR_LASTCHILD ? n : self(c) ? 0 : d == NAVDIR_NEXT || d == NAVDIR_DOWN || d == NAVDIR_RIGHT ? c.lVal + 1 : c.lVal - 1;
    out->vt = VT_EMPTY;
    if (to < 1 || to > n) return S_FALSE;
    out->vt = VT_I4; out->lVal = to;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE hit(IAccessible *t, LONG x, LONG y, VARIANT *out)
{
    const object *o = (object *)t;
    POINT p = { x, y };
    ScreenToClient(o->h, &p);
    float k = 96 / o->v->dpi, fx = (float)p.x * k, fy = (float)p.y * k;
    out->vt = VT_EMPTY;
    if (!in_box(at(0, 0, o->v->w, o->v->h_), fx, fy)) return S_FALSE;
    const spot *s = spot_at(o->v, fx, fy);
    out->vt = VT_I4;
    out->lVal = s && s->role != ROLE_AREA ? number(o->v, s->id, s->arg) : 0;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE act(IAccessible *t, VARIANT c)
{
    const object *o = (object *)t;
    const spot *s = child(o, c);
    if (!s || s->off) return s ? DISP_E_MEMBERNOTFOUND : E_INVALIDARG;
    PostMessageW(o->h, WM_APP_PRESS, (WPARAM)s->id, s->arg);   /* not from in here: a menu would hold the screen reader up */
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE put(IAccessible *t, VARIANT c, BSTR s) { (void)t; (void)c; (void)s; return S_FALSE; }

static IAccessibleVtbl TABLE = { ask_for, add_ref, release, type_count, type_info, ids_of, invoke, parent, count, get_child, name, no_text, description, role, state, no_text, help_topic, no_text,
                                 focus, selection, action, choose, location, navigate, hit, act, put, put };

LRESULT access_object(view *v, WPARAM wp, LPARAM lp)
{
    if ((DWORD)lp != (DWORD)OBJID_CLIENT) return 0;
    object *o = calloc(1, sizeof *o);
    if (!o) return 0;
    *o = (object){ { &TABLE }, 1, v, v->h };
    LRESULT r = LresultFromObject(&IID_IAccessible, wp, (IUnknown *)&o->i);
    release(&o->i);
    return r;
}
void access_focus(view *v)   /* the keyboard moved: say so */
{
    static int id, arg;
    if ((id == v->focus_id && arg == v->focus_arg) || GetFocus() != v->h) return;
    id = v->focus_id; arg = v->focus_arg;
    long n = number(v, id, arg);
    if (n) NotifyWinEvent(EVENT_OBJECT_FOCUS, v->h, OBJID_CLIENT, n);
}
