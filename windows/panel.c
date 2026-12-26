/* The receiver: how it plays, the way the music goes, and the settings (the Mac's EtaPanel.swift). SPDX-License-Identifier: MIT */
#include "app.h"
#include "modes.h"
#include "release.h"
#include <iphlpapi.h>

enum { R_NOTHING = ID_PANEL, R_CLOSE, R_ALLOW, R_STOP, R_MODE, R_DSD, R_SENDER, R_MOVE, R_DETAILS, R_RX, R_DAC, R_OTHER, R_POP, R_SIZE, R_ONLY, R_SCROLL, R_NET, R_UPDATE };
enum { GOOD, BAD, READY };
typedef struct { int kind; const wchar_t *title; wchar_t text[200]; bool quiet, lost; } verdict;
typedef struct { char id[80], sel[80], status[16]; wchar_t name[100], about[300]; bool on, paired; } heard;
typedef struct { char id[80]; wchar_t name[100]; bool on, leads; } dac;
typedef struct { char id[40]; wchar_t name[64]; } asks;

bool panel_open;
char status_j[16384];
static char peers_j[8192];
static heard rxs[24];
static dac dacs[24];
static asks waits[4];
static int nrx, ndac, nwait, non, ndacon;   /* non: receivers that play */
static double waiting_until;   /* a request drops out of rx_waiting between two answers: Allow must not move from under the mouse */
static char told[200];
extern rel_rx rx_new;   /* system.c */
static bool up, updating, paired, details, other_dacs, auto_switch, usb_auto;
static int buffer = 50000, cycle = 500, min_us = 10000, usb, usb_most, rate, dsd_rate, wifi = -1, ahead = -1;
static double level, ppm;
static wchar_t rx_name[100], dac_name[100], problem_text[200], switched[300], notice[300];
static verdict now;
static dropouts drops;
static want wish;
static int pop, pop_pick = -1;   /* the open pop-up: 1 this PC, 2 the receiver, 3 the DAC; and where its slider is held */
static double pop_since;
static float scroll, tall = 500, knob = -1, room_from, pop_box_x;
static double room_since = -9;
static box whole;

static bool plays_now(void) { char s[24]; return !strcmp(jraw(status_j, "state", s, sizeof s), "STREAMING"); }
static mode playing_as(void) { return wish.on ? wish.ahead == 1 ? STORED : mode_of(wish.buffer, wish.cycle, min_us, wifi == 1) : ahead == 1 ? STORED : mode_of(buffer, cycle, min_us, wifi == 1); }

/* ---- what eta-send says ---- */

static void judge(const char *j)
{
    static const wchar_t *const NONE = L"";
    char st[24], sm[16], rx[1024];
    jraw(j, "state", st, sizeof st);
    jraw(j, "sender_mode", sm, sizeof sm);
    jsub(j, "rx", rx, sizeof rx);
    now = (verdict){ READY, NONE, L"", false, false };
#define SAY(k, t, x, q, l) do { now.kind = k; now.title = t; swprintf(now.text, N(now.text), L"%ls", x); now.quiet = q; now.lost = l; } while (0)
    if (!up) SAY(BAD, L"ETA isn't running", L"It starts at logon: Task Scheduler, \"ETA sender\".", false, true);
    else if (!paired) SAY(READY, L"No receiver yet", L"Switch one on. To pair this PC, choose Allow in ETA Player on a computer that's paired, or use eta-tui on the receiver (key p).", false, true);
    else if (updating) SAY(READY, L"Updating the receiver", L"Leave it switched on. The music stays off until it's done.", false, false);
    else if (!strcmp(sm, "standby")) SAY(READY, L"Standby", L"Nothing is sent until you press play", true, false);
    else if (!strcmp(st, "STREAMING") && jbool(rx, "output_running")) {
        int recent = drops_recent(&drops, now_s());
        mode m = playing_as();
        bool smooth = m == SMOOTH || m == STORED;
        if (recent == 1) SAY(BAD, L"The sound dropped out", smooth ? wifi == 1 ? L"Plug in the cable" : L"The network may be busy" : wifi == 1 ? L"Try Smooth, or plug in the cable" : L"Try Smooth", false, false);
        else SAY(GOOD, L"Playing well", recent < 0 ? L"No dropouts" : L"No new dropouts", true, false);
    } else if (!strcmp(st, "STREAMING") || !strcmp(st, "PROBING") || !strcmp(st, "OPENING")) SAY(READY, L"Starting", L"The music is on its way", true, false);
    else if (!strcmp(st, "DISCOVERING")) SAY(BAD, L"Looking for the receiver", L"Is it switched on?", false, true);
    else if (!strcmp(st, "FAULT")) SAY(BAD, L"The receiver is gone", L"Check its power and network", false, true);
    else SAY(READY, L"Ready", L"Press play", true, false);
#undef SAY
}

/* The receivers: those that play together, then the paired one and those heard, each once. */
static void receivers(const char *j)
{
    static char members[8192], group[4096], seen[4096];
    char o[1024], s[1024], id[80], pid[80], pname[100], state[24];
    wchar_t w[200];
    jsub(j, "group", members, sizeof members);
    jsub(peers_j, "group", group, sizeof group);
    jsub(peers_j, "seen", seen, sizeof seen);
    jsub(peers_j, "paired", o, sizeof o);
    jraw(o, "id", pid, sizeof pid);
    jraw(o, "name", pname, sizeof pname);
    jraw(j, "state", state, sizeof state);
    for (const char *p = group, *e = p + strlen(p); pname[0] && jnext(&p, e, o, sizeof o);)   /* eta-send names the paired one by address in `paired`, by its own number in `group`: the same receiver */
        if (!strcmp(jraw(o, "name", id, sizeof id), pname)) { jraw(o, "id", pid, sizeof pid); break; }
    nrx = non = 0;
    const char *lists[] = { members, group, seen };
    bool together = members[0] == '[' && strchr(members, '{');
    for (int l = 0; l < 3; l++)
        for (const char *p = lists[l], *e = p + strlen(p); nrx < (int)N(rxs) && jnext(&p, e, o, sizeof o);) {
            if (!jraw(o, "id", id, sizeof id)[0] && (l || !jraw(o, "select", id, sizeof id)[0])) continue;
            bool there = false;
            for (int i = 0; i < nrx; i++) there |= !strcmp(rxs[i].id, id);
            if (there) continue;
            heard *r = &rxs[nrx++];
            memset(r, 0, sizeof *r);
            strcpy(r->id, id);
            jstr(o, "name", r->name, N(r->name));
            char utf[80];
            jraw(o, "name", utf, sizeof utf);
            snprintf(r->sel, sizeof r->sel, "%s", strchr(id, ':') ? utf : id);   /* one known only by address goes by its name */
            if (!l) jraw(o, "select", r->sel, sizeof r->sel);
            bool in = jfind_obj(seen, "id", id, s, sizeof s);
            if (in) jraw(s, "status", r->status, sizeof r->status); else strcpy(r->status, l < 2 ? "paired" : "");
            r->paired = !strcmp(id, pid);
            r->on = l == 0 || (!together && r->paired);
            non += r->on;
            if (!r->name[0]) wide(id, r->name, N(r->name));
#define MORE(...) do { swprintf(w, N(w), __VA_ARGS__); if (w[0]) swprintf(r->about + wcslen(r->about), N(r->about) - wcslen(r->about), L"%ls%ls", r->about[0] ? L" \u00b7 " : L"", w); } while (0)
            wchar_t d[100];
            if (!in || !jstr(s, "detail", d, N(d))[0]) { if (l || !jstr(o, "dac", d, N(d))[0]) swprintf(d, N(d), L"%ls", r->paired ? dac_name : L""); }
            MORE(L"%ls", d);
            if (strcmp(r->status, "paired")) MORE(L"%ls", !strcmp(r->status, "refused") ? L"paired to another sender" : wide(r->status, d, N(d)));
            if (!l) {
                double off = jnum(o, "sync_error_us"), slips = jnum(o, "slips");
                MORE(L"%ls", jstr(o, "role", d, N(d)));
                if (isfinite(off)) MORE(L"sync %+.0f \u00b5s", off);
                if (isfinite(slips)) MORE(L"%g slips", slips);
                MORE(L"%ls", jstr(o, "last_error", d, N(d)));
            } else if (r->on && !strcmp(state, "FAULT")) MORE(L"not answering");
#undef MORE
        }
}
/* Lyte OS and beta OS send their counts as lines of this list too: nothing to play on. */
static void outputs(const char *j)
{
    static char outs[4096];
    char o[512];
    wchar_t n[100];
    jsub(j, "rx_outputs", outs, sizeof outs);
    ndac = ndacon = 0;
    for (int pass = 0; pass < 3; pass++)   /* the one that leads, the others that play, the rest */
        for (const char *p = outs, *e = p + strlen(p); ndac < (int)N(dacs) && jnext(&p, e, o, sizeof o);) {
            bool leads = jbool(o, "leader"), on = leads || jbool(o, "current");
            if ((leads ? 0 : on ? 1 : 2) != pass || !wcsncmp(jstr(o, "name", n, N(n)), L"interrupts/s", 12)) continue;
            dac *d = &dacs[ndac++];
            jraw(o, "id", d->id, sizeof d->id);
            swprintf(d->name, N(d->name), L"%ls", n[0] ? n : L"?");
            d->on = on; d->leads = leads;
            ndacon += on;
        }
}
static int us_of(const char *j, const char *key, double otherwise) { return (int)(jnum_or(j, key, otherwise) * 1000 + 0.5); }

/* Cable or Wi-Fi: eta-send names the adapter as Windows does, or by its number. */
static int over_air(const wchar_t *name)
{
    static wchar_t was[100];
    static int is = -1;
    NET_LUID l;
    if (!wcscmp(was, name)) return is;
    wchar_t *end;
    unsigned long n = wcstoul(name, &end, 10);
    is = (n && !*end ? ConvertInterfaceIndexToLuid(n, &l) : ConvertInterfaceAliasToLuid(name, &l)) ? -1 : l.Info.IfType == IF_TYPE_IEEE80211;
    swprintf(was, N(was), L"%.99ls", name);
    return is;
}

void panel_status(const char *j)
{
    char s[2048], k[160], a[80], o[256];
    wchar_t w[300];
    snprintf(status_j, sizeof status_j, "%s", j ? j : "");
    j = status_j;
    up = j[0] && jbool(j, "ok");
    paired = up && jbool(j, "paired");
    buffer = us_of(j, "buffer_ms", 50);
    cycle = (int)jnum_or(j, "cycle_setting_us", 500);
    if (cycle < 1) cycle = 500;
    if (buffer < 1) buffer = 50000;
    min_us = us_of(j, "buffer_min_ms", 10);
    usb = us_of(j, "usb_block_ms", 0);
    usb_most = us_of(j, "usb_block_max_ms", 2);
    usb_auto = !jfind(j, "usb_block_auto") || jbool(j, "usb_block_auto");
    ahead = jfind(j, "ahead") ? jbool(j, "ahead") : -1;
    auto_switch = !jfind(j, "auto_switch") || jbool(j, "auto_switch");
    level = jnum_or(j, "level_ms", 0);
    ppm = jnum(j, "ppm");
    rate = (int)jnum_or(j, "rate", 0);
    jsub(j, "player", s, sizeof s);
    dsd_rate = (int)jnum_or(s, "dsd_rate", 0);
    jstr(j, "receiver", rx_name, N(rx_name));
    jstr(j, "dac", dac_name, N(dac_name));
    jstr(j, "last_error", problem_text, N(problem_text));
    switched[0] = notice[0] = 0;
    if (jstr(j, "switched_from", w, N(w))[0]) swprintf(switched, N(switched), L"Switched to %ls: %ls is gone", rx_name, w);   /* SPEC 11.5: said for 10 minutes */
    jstr(j, "notice", notice, N(notice));
    if (jstr(j, "interface", w, N(w))[0]) wifi = over_air(w);
    jsub(j, "update", s, sizeof s);
    updating = rel_runs(jraw(s, "state", a, sizeof a));

    jsub(j, "rx", s, sizeof s);
    snprintf(k, sizeof k, "%s %d %d", jraw(j, "peer_id", a, sizeof a), buffer, cycle);
    drops_update(&drops, k, plays_now() && jbool(s, "output_running"), jnum_or(s, "gaps", 0) + jnum_or(s, "underruns", 0), now_s());
    if (up && want_next(&wish, buffer, cycle, ahead, now_s(), k, sizeof k)) run("%s", k);

    /* Revision 1.8: other computers that ask the receiver to pair */
    asks heard_[4];
    int n = 0;
    static char wl[2048];
    jsub(j, "rx_waiting", wl, sizeof wl);
    for (const char *p = wl, *e = p + strlen(p); paired && n < 4 && jnext(&p, e, o, sizeof o); n++) {
        jraw(o, "id", heard_[n].id, sizeof heard_[n].id);
        if (!jstr(o, "name", heard_[n].name, N(heard_[n].name))[0]) wide(heard_[n].id, heard_[n].name, N(heard_[n].name));
    }
    if (n) { memcpy(waits, heard_, sizeof waits); nwait = n; waiting_until = now_s() + 30; }
    else if (!paired || now_s() > waiting_until) nwait = 0;
    judge(j);
    outputs(j);
    receivers(j);
}
bool panel_updating(void) { return updating; }
void panel_peers(const char *p) { snprintf(peers_j, sizeof peers_j, "%s", p); receivers(status_j); }

const wchar_t *panel_waiting(void)
{
    for (int i = 0; i < nwait; i++) if (!strstr(told, waits[i].id)) {
        snprintf(told + strlen(told), sizeof told - strlen(told), "%.39s ", waits[i].id);
        if (strlen(told) > sizeof told - 50) told[0] = 0;
        return F(L"%ls asks to pair with %ls. Open ETA Player to allow it.", waits[i].name, rx_name[0] ? rx_name : L"the receiver");
    }
    return NULL;
}
const wchar_t *panel_says(void) { return now.title ? F(L"%ls\n%ls", now.title, now.text) : L"ETA Player"; }

/* ---- drawing ---- */

static const ink PURPLE = { 0.486f, 0.227f, 0.929f, 1 }, BLUE = { 0.145f, 0.388f, 0.922f, 1 }, GREEN = { 0.102f, 0.478f, 0.263f, 1 };
static ink orange(void) { return dark ? rgba(1, 0.62f, 0.04f, 1) : rgba(0.72f, 0.36f, 0, 1); }
static ink kind_ink(int k) { return k == GOOD ? dark ? rgba(0.19f, 0.82f, 0.35f, 1) : rgba(0.1f, 0.55f, 0.24f, 1) : k == BAD ? orange() : dark ? rgba(0.25f, 0.6f, 1, 1) : rgba(0, 0.42f, 0.9f, 1); }
static const wchar_t *rate_name(void) { return dsd_rate > 0 ? F(L"DSD%d", dsd_rate / 44100) : rate > 0 ? F(L"%g kHz", rate / 1000.0) : L""; }
static const wchar_t *path_name(void) { return wifi == 1 ? L"Wi-Fi" : wifi == 0 ? L"Cable" : L""; }
static const wchar_t *samples(int us) { return rate > 0 && !dsd_rate ? F(L"%d samples", fit_samples(us, rate)) : L""; }

void panel_pill(view *v, box b, int id, float size)
{
    float m = b.y + b.h / 2, k = size / 14, x = b.x + b.w / 2;
    bool none = now.lost || !dac_name[0];
    spot *s = spot_add(v, b, id, 0, ROLE_BUTTON, now.lost ? F(L"Receiver. %ls, %ls", now.title, now.text) : F(L"Receiver. %ls, %ls, %ls %ls", now.title, rx_name, dac_name, rate_name()));
    (void)s;
    icon(v, x - 44 * k, m, 0xE977, 16 * k, fg(1));
    icon(v, x, m, 0xE950, 16 * k, fg(1));
    icon(v, x + 44 * k, m, 0xE7F5, 16 * k, fg(none ? 0.4f : 1));
    round_box(v, at(x - 29 * k, m - 1.5f * k, 14 * k, 3 * k), 2, kind_ink(now.kind));
    round_box(v, at(x + 15 * k, m - 1.5f * k, 14 * k, 3 * k), 2, now.lost ? grey(0.5f, 0.6f) : kind_ink(now.kind));
}
static float column(view *v, float x, float y, const wchar_t *a, const wchar_t *b, bool measure)
{
    float w = fmaxf(text_width(a, 14, MEDIUM), text_width(b, 12, REGULAR)) + 2;
    if (measure) return w;
    text(v, at(x, y, w, 20), a, 14, MEDIUM, CENTRE, fg(1));
    if (b[0]) text(v, at(x, y + 20, w, 17), b, 12, REGULAR, CENTRE, fg(0.6f));
    return w;
}
void panel_tag(view *v, float right, float top)
{
    const wchar_t *t[3] = { L"This PC", rx_name, dac_name }, *u[3] = { L"", path_name(), rate_name() };
    int n = now.lost ? 0 : dac_name[0] ? 3 : 2;
    float w = -22, h = n ? 38 : 0, tw = now.quiet ? 0 : fminf(column(NULL, 0, 0, now.title, now.text, true), 330);
    float th = now.quiet ? 0 : 20 + para(NULL, 0, 0, tw, now.text, 12, REGULAR, CENTRE, 6, fg(1)) + (n ? 8 : 0);
    for (int i = 0; i < n; i++) w += column(NULL, 0, 0, t[i], u[i], true) + 22;
    w = fmaxf(n ? w : 0, tw) + 36;
    box b = at(right - w, top, w, h + th + 22);
    shadow(v, b, 20, 8, 3, 0.3f);
    round_box(v, b, 20, solid(0.14f));
    round_line(v, b, 20, 1, fg(0.15f));
    float y = b.y + 11, x = b.x + 18;
    if (!now.quiet) {
        text(v, at(b.x, y, b.w, 20), now.title, 14, MEDIUM, CENTRE, fg(1));
        para(v, b.x + (b.w - tw) / 2, y + 20, tw, now.text, 12, REGULAR, CENTRE, 6, fg(0.6f));
        y += th;
    }
    for (int i = 0; i < n; i++) x += column(v, x, y, t[i], u[i], false) + 22;
}

static void tile(view *v, float x, float y, wchar_t code) { round_box(v, at(x, y, 26, 26), 6.5f, fg(0.1f)); icon(v, x + 13, y + 13, code, 14, fg(1)); }
static float heading(view *v, float x, float y, const wchar_t *t) { text(v, at(x, y, 300, 20), t, 13, SEMIBOLD, LEFT, fg(0.6f)); return y + 26; }

static bool has_menu(int i) { bool set = details && !now.lost; int others = i == 2 ? non < nrx || non > 1 : i == 3 ? ndac > 1 : 0; return paired && (i == 1 ? set : i == 2 ? set || others : (set && usb > 0) || others); }
static void stop_at(view *v, float x, float y, int i, wchar_t code, const wchar_t *name, const wchar_t *more, float a)
{
    bool can = has_menu(i);
    if (can) {
        static const wchar_t *const T[] = { L"", L"Choose the send cycle", L"Choose the receiver's buffer or another receiver", L"Choose the USB cycle or another DAC" };
        spot *s = spot_add(v, at(x, y, 94, 92), R_STOP, i, ROLE_BUTTON, F(L"%ls %ls", name, more));
        wcscpy(s->tip, T[i]);
    }
    circle(v, x + 47, y + 24, 24, mix(solid(0.08f), fg(1), can && is_hot(v, R_STOP, i) ? 0.2f : 0.1f));
    icon(v, x + 47, y + 24, code, 21, fg(a));
    if (can) { circle(v, x + 65, y + 42, 8.5f, fg(1)); icon(v, x + 65, y + 42.5f, 0xE70D, 8, dark ? grey(0, 1) : grey(1, 1)); }
    text(v, at(x, y + 53, 94, 19), name, 13, REGULAR, CENTRE, fg(a));
    text(v, at(x, y + 72, 94, 17), more, 12, REGULAR, CENTRE, fg(0.6f * a));
}

static const wchar_t *const MODES[] = { L"Quick", L"Everyday", L"Smooth", L"Stored" };
static const wchar_t *const ABOUT[] = { L"For video and games. Shortest delay, best with a cable.", L"For music. The normal choice, fitted to your cable or Wi-Fi.",
                                        L"For weak Wi-Fi. Starts half a second later, so not for video.", L"For songs on weak Wi-Fi. The receiver stores them whole, and plays on without a network." };
static const wchar_t MODE_ICONS[] = { 0xE945, 0xEC4F, 0xE9E9, 0xEDA2 };
static float modes_x, modes_w;
static const wchar_t *why_not(void) { static wchar_t w[200]; jstr(status_j, "ahead_why", w, N(w)); if (w[0]) w[0] = (wchar_t)towupper(w[0]); return w; }
static void mode_slider(view *v, box b, bool can)
{
    int n = ahead < 0 ? 3 : 4;
    mode m = playing_as();
    float w = (b.w - 6) / (float)n;
    modes_x = b.x + 3; modes_w = w;
    round_box(v, b, 99, fg(0.09f));
    static glide_x g;
    int on = m;
    if (m != OWN) {
        float x = knob >= 0 ? fminf(fmaxf(knob - w / 2, modes_x), modes_x + w * (float)(n - 1)) : glide_place(&g, modes_x + w * (float)m, 0.3);
        if (knob >= 0) { g.at = g.to = x; on = (int)((x - modes_x) / w + 0.5f); }
        box k = at(x, b.y + 3, w, b.h - 6);
        shadow(v, k, 99, 5, 2, 0.2f);
        round_box(v, k, 99, dark ? solid(0.32f) : grey(1, 1));
        round_line(v, k, 99, 1, grey(1, 0.3f));
    }
    for (int i = 0; i < n; i++) {
        box c = at(modes_x + w * (float)i, b.y + 3, w, b.h - 6);
        const wchar_t *no = i == STORED ? why_not() : L"";
        spot *s = spot_add(v, c, R_MODE, i, ROLE_RADIO, MODES[i]);
        s->on = i == (int)m; s->off = !can || no[0];
        swprintf(s->tip, N(s->tip), L"%ls", no[0] ? no : ABOUT[i]);
        float a = !can || no[0] ? 0.4f : 1;
        int weight = i == on ? SEMIBOLD : REGULAR;
        ink tint = dark ? rgba(0.45f, 0.7f, 1, a) : rgba(0, 0.42f, 0.9f, a);
        if (n > 3) { icon(v, c.x + w / 2, c.y + 13, MODE_ICONS[i], 15, tint); text(v, at(c.x, c.y + 22, w, 18), MODES[i], 13, weight, CENTRE, fg(a)); continue; }
        float tw = text_width(MODES[i], 14, weight), x = c.x + (w - tw - 21) / 2;
        icon(v, x + 8, c.y + c.h / 2, MODE_ICONS[i], 15, tint);
        text(v, at(x + 21, c.y, tw + 4, c.h), MODES[i], 14, weight, LEFT, fg(a));
    }
}

static float warn(view *v, float x, float y, float w, const wchar_t *t, ink c, bool sign)
{
    if (sign) icon(v, x + 7, y + 8, 0xE7BA, 13, c);
    return y + para(v, x + (sign ? 20 : 0), y, w - (sign ? 20 : 0), t, 12, REGULAR, LEFT, 6, c) + 6;
}

/* One row of the picture: whole pieces over the same time; piece 0: one bar, as full as the memory is. */
static float step(view *v, float x, float y, float w, const wchar_t *name, wchar_t code, const wchar_t *size, int piece, ink c, bool bad, int window, int lit)
{
    tile(v, x, y, code);
    text(v, at(x + 36, y, 50, 26), name, 14, REGULAR, LEFT, fg(1));
    float sw = 62, bx = x + 88, bw = w - 88 - sw - 10;
    if (bad) c = orange();
    if (!piece) {
        round_box(v, at(bx, y + 4, bw, 18), 3, fade(c, 0.25f));
        if (level > 0) round_box(v, at(bx, y + 4, bw * (float)fmin(1, level * 1000 / window), 18), 3, c);
    } else {
        float p = bw * (float)piece / (float)window, gap = fminf(2, p / 3), end = bw * (float)lit / (float)window;
        for (float q = 0; q < bw - 0.5f; q += p) round_box(v, at(bx + q, y + 4, fmaxf(1, fminf(p, bw - q) - gap), 18), 2.5f, q < end - 0.5f ? c : fade(c, 0.4f));   /* lit: the same time in both rows */
    }
    text(v, at(x + w - sw, y, sw, 26), size, 14, REGULAR, RIGHT, fg(0.6f));
    return y + 38;
}
static float reading(view *v, box b, wchar_t code, const wchar_t *name, const wchar_t *value, const wchar_t *note, int kind)
{
    ink c = kind_ink(kind);
    round_box(v, b, 10, fade(c, 0.15f));
    icon(v, b.x + 14, b.y + 16, code, 12, c);
    text(v, at(b.x + 24, b.y + 7, b.w - 28, 17), name, 12, REGULAR, LEFT, c);
    text(v, at(b.x + 8, b.y + 25, b.w - 12, 24), value, 17, SEMIBOLD, LEFT, fg(1));
    para(v, b.x + 8, b.y + 50, b.w - 14, note, 11.5f, REGULAR, LEFT, 2, fg(0.6f));
    return b.y + b.h;
}
static const wchar_t *const DSD_NAMES[] = { L"Auto", L"Native", L"DoP" }, *const SENDER_NAMES[] = { L"Priority", L"Normal", L"Standby" };
static const char *const DSD_WORDS[] = { "auto", "native", "dop" }, *const SENDER_WORDS[] = { "priority", "normal", "standby" };
static int word_of(const char *key, const char *const *words, int n, int otherwise) { char s[16]; jraw(status_j, key, s, sizeof s); for (int i = 0; i < n; i++) if (!strcmp(s, words[i])) return i; return otherwise; }
static float setting_row(view *v, float x, float y, float w, wchar_t code, const wchar_t *name, const wchar_t *value, int id)
{
    if (id) { spot_add(v, at(x, y, w, 32), id, 0, ROLE_BUTTON, F(L"%ls: %ls", name, value)); if (is_hot(v, id, 0)) round_box(v, at(x - 6, y, w + 12, 32), 8, fg(0.06f)); }
    tile(v, x, y + 3, code);
    text(v, at(x + 36, y, 120, 32), name, 14, REGULAR, LEFT, fg(1));
    text(v, at(x + 120, y, w - 120 - (id ? 18 : 0), 32), value, 14, REGULAR, RIGHT, fg(id ? 1 : 0.6f));
    if (id) icon(v, x + w - 6, y + 17, 0xE70D, 9, fg(0.6f));
    return y + 36;
}

static float expert(view *v, float x, float y, float w)
{
    wchar_t t[200], u[100];
    char r[1024], q[80];
    if (!now.lost) {
        int b = wish.on ? wish.buffer : buffer, c = wish.on ? wish.cycle : cycle, big = c > usb ? c : usb, win_ = fit_window(b, c, usb);
        y = step(v, x, y, w, L"Send", 0xE724, F(L"%g ms", c / 1000.0), c, BLUE, 2 * c > b || b % c, win_, big);
        y = step(v, x, y, w, L"Buffer", 0xE950, F(L"%g ms", b / 1000.0), 0, PURPLE, b <= 3000, win_, big);
        if (usb) y = step(v, x, y, w, L"USB", 0xE88E, F(L"%g ms", usb / 1000.0), usb, GREEN, 2 * usb > b || b % usb, win_, big);
        const char *p = fit_problem(b, c, usb);
        if (p) y = warn(v, x, y, w, W(p), orange(), true);
        else { icon(v, x + 7, y + 8, 0xE73E, 12, kind_ink(GOOD)); y = y + para(v, x + 20, y, w - 20, W(fit_ratio(c, usb, q, sizeof q)), 12, REGULAR, LEFT, 2, kind_ink(GOOD)) + 6; }
        if (win_ < b) y = warn(v, x, y, w, F(L"First %g ms of %g ms", win_ / 1000.0, b / 1000.0), fg(0.6f), false);
        y += 6;
    }
    jsub(status_j, "rx", r, sizeof r);
    int gaps = (int)jnum_or(r, "gaps", 0), dry = (int)jnum_or(r, "underruns", 0), late = (int)jnum_or(status_j, "late_cycles", 0);
    float tw = (w - 16) / 3;
    bool far_off = isfinite(ppm) && fabs(ppm) > 200;   /* no real DAC clock is further off */
    swprintf(t, N(t), L"%d gap%ls, %d dry, %d late", gaps, gaps == 1 ? L"" : L"s", dry, late);
    reading(v, at(x, y, tw, 88), 0xE9D9, L"Dropouts", gaps + dry ? F(L"%d", gaps + dry) : L"None", t, gaps + dry ? BAD : GOOD);
    reading(v, at(x + tw + 8, y, tw, 88), 0xE916, L"Clock", isfinite(ppm) ? F(L"%+.1f ppm", ppm) : L"\u2014", !isfinite(ppm) ? L"" : far_off ? L"Far off the DAC's" : L"In step with the DAC", !isfinite(ppm) ? READY : far_off ? BAD : GOOD);
    swprintf(u, N(u), L"of %g ms%ls%ls", buffer / 1000.0, samples(buffer)[0] ? L", " : L"", samples(buffer));
    reading(v, at(x + 2 * tw + 16, y, tw, 88), 0xE950, L"Buffer", level > 0 ? F(L"%.1f ms", level) : L"\u2014", level > 0 ? u : L"Nothing is playing", READY);
    y += 98;
    y = setting_row(v, x, y, w, 0xE8D6, L"DSD", DSD_NAMES[word_of("dsd", DSD_WORDS, 3, 0)], up && jfind(status_j, "dsd") ? R_DSD : 0);
    if (jstr(status_j, "interface", u, N(u))[0]) {
        bool any = jfind(status_j, "ahead");   /* an eta-send that can change it */
        y = setting_row(v, x, y, w, 0xE968, L"Network", any && !strcmp(jraw(status_j, "interface_mode", q, sizeof q), "auto") ? F(L"Auto (%ls)", u) : u, up && any ? R_NET : 0);
    }
    y = setting_row(v, x, y, w, 0xE724, L"Sender", SENDER_NAMES[word_of("sender_mode", SENDER_WORDS, 3, 1)], up ? R_SENDER : 0);
    if (up && jfind(status_j, "auto_switch")) {
        spot_add(v, at(x, y, w, 40), R_MOVE, 0, ROLE_CHECK, L"Move to another receiver when this one is gone. The other amp may be louder")->on = auto_switch;
        tile(v, x, y + 7, 0xE8AB);
        text(v, at(x + 36, y + 2, w - 80, 20), L"Move to another receiver", 14, REGULAR, LEFT, fg(1));
        text(v, at(x + 36, y + 21, w - 80, 17), L"The other amp may be louder", 12, REGULAR, LEFT, fg(0.6f));
        switch_box(v, x + w - 34, y + 10, auto_switch);
        y += 44;
    }
    return y + 6;
}

static float dac_row(view *v, float x, float y, float w, int i)
{
    spot *s = spot_add(v, at(x, y, w, 30), R_DAC, i, ROLE_CHECK, dacs[i].name);
    s->on = dacs[i].on; s->off = dacs[i].on && ndacon == 1;
    text(v, at(x, y, w - 44, 30), F(L"%ls%ls", dacs[i].name, dacs[i].leads && ndacon > 1 ? L" (leads)" : L""), 14, REGULAR, LEFT, fg(1));
    switch_box(v, x + w - 34, y + 5, dacs[i].on);
    return y + 32;
}
/* The paired receiver's system: a newer version of it, and how far an update is (the Mac's CheckUpdate.swift) */
static float update_row(view *v, float x, float y, float w)
{
    char system[60], version[40], u[1024], state[20], to[40], of[120], e[400];
    wchar_t we[200];
    jsub(status_j, "update", u, sizeof u);
    jraw(u, "state", state, sizeof state);
    jraw(u, "version", to, sizeof to);
    jraw(status_j, "rx_system", system, sizeof system);
    if (!system[0] && updating) jraw(u, "system", system, sizeof system);
    jraw(status_j, "rx_version", version, sizeof version);
    if (!rel_repo(system)) return y;
    snprintf(of, sizeof of, "%s %s", system, version);
    if (rx_new.of[0] && strcmp(rx_new.of, of) && !rx_new.checking && !rx_new.getting && !updating) rx_new = (rel_rx){ .started = rx_new.started };   /* another receiver, or the new version: afresh */
    rel_row r = rel_says(&rx_new, system, version, state, to, (int)jnum_or(u, "percent", 0), utf8(jstr(u, "error", we, N(we)), e, sizeof e));
    float bw = r.button ? text_width(W(r.button), 13, REGULAR) + 24 : 0;
    text(v, at(x, y, w - bw - 8, 28), W(r.title), 13, REGULAR, LEFT, fg(0.8f));
    if (r.button) {
        box b = at(x + w - bw, y + 1, bw, 26);
        spot_add(v, b, R_UPDATE, 0, ROLE_BUTTON, W(r.button));
        round_box(v, b, 13, fg(is_hot(v, R_UPDATE, 0) ? 0.2f : 0.1f));
        text(v, b, W(r.button), 13, REGULAR, CENTRE, fg(1));
    }
    y += 28;
    if (r.note[0]) y += para(v, x, y, w, W(r.note), 12, REGULAR, LEFT, 4, r.red ? dark ? rgba(1, 0.45f, 0.4f, 1) : rgba(0.78f, 0.1f, 0.1f, 1) : fg(0.6f)) + 2;
    return y + 6;
}
static float receiver_rows(view *v, float x, float y, float w)
{
    y = heading(v, x, y, L"Receivers");
    if (!nrx) return y + para(v, x, y, w, L"No receivers heard in the last minute", 14, REGULAR, LEFT, 2, fg(0.6f)) + 10;
    for (int i = 0; i < nrx; i++) {
        const heard *r = &rxs[i];
        bool can = strcmp(r->status, "discovered") && strcmp(r->status, "refused");   /* those need Allow at the receiver's side */
        spot *s = spot_add(v, at(x, y, w, 42), R_RX, i, ROLE_CHECK, F(L"%ls, %ls", r->name, r->about));
        s->on = r->on; s->off = !can;
        if (r->paired) wcscpy(s->tip, L"Right-click to unpair");
        tile(v, x, y + 8, 0xE950);
        text(v, at(x + 36, y + (r->about[0] ? 2 : 0), w - 80, r->about[0] ? 20 : 42), r->name, 14, REGULAR, LEFT, fg(can ? 1 : 0.5f));
        text(v, at(x + 36, y + 21, w - 80, 17), r->about, 12, REGULAR, LEFT, fg(0.6f));
        if (can) switch_box(v, x + w - 34, y + 11, r->on);
        y += 46;
        if (!r->paired && wcscmp(r->name, rx_name)) continue;
        y = update_row(v, x + 36, y, w - 36);
        int rest = ndac - ndacon;
        if (ndac > 1) for (int k = 0; k < ndac; k++) if (dacs[k].on) y = dac_row(v, x + 36, y, w - 36, k);
        if (rest > 0) {
            spot_add(v, at(x + 36, y, w - 36, 28), R_OTHER, 0, ROLE_BUTTON, F(L"Other outputs (%d)", rest));
            icon(v, x + 42, y + 14, other_dacs ? 0xE70D : 0xE76C, 9, fg(0.6f));
            text(v, at(x + 54, y, w - 54, 28), F(L"Other Outputs (%d)", rest), 14, REGULAR, LEFT, fg(0.8f));
            y += 30;
            if (other_dacs) for (int k = 0; k < ndac; k++) if (!dacs[k].on) y = dac_row(v, x + 54, y, w - 54, k);
        }
    }
    return y + 6;
}

/* Everything that scrolls. Returns where it ends. */
static float inside(view *v, float x, float y, float w)
{
    if (nwait) {
        y = heading(v, x, y, F(L"Waiting to Pair with %ls", rx_name[0] ? rx_name : L"the receiver"));
        for (int i = 0; i < nwait; i++) {
            text(v, at(x, y, w - 90, 32), waits[i].name, 14, REGULAR, LEFT, fg(1));
            box b = at(x + w - 76, y + 1, 76, 30);
            spot_add(v, b, R_ALLOW, i, ROLE_BUTTON, F(L"Allow %ls", waits[i].name));
            round_box(v, b, 15, BLUE);
            if (is_hot(v, R_ALLOW, i)) round_box(v, b, 15, grey(1, 0.15f));
            text(v, b, L"Allow", 14, SEMIBOLD, CENTRE, grey(1, 1));
            y += 38;
        }
        y += 8;
    }
    const wchar_t *more = non > 1 ? F(L" +%d", non - 1) : L"", *more_dacs = ndacon > 1 ? F(L" +%d", ndacon - 1) : L"";
    bool none = now.lost || !dac_name[0];
    float gap = (w - 3 * 94) / 2 + 94 - 48;
    spot *s = spot_add(v, at(x, y, w, 48), R_NOTHING, 1, ROLE_AREA, L"");
    swprintf(s->tip, N(s->tip), L"%.60ls: %.90ls", now.title, now.text);
    round_box(v, at(x + 47 + 24, y + 21.5f, gap, 5), 3, kind_ink(now.kind));
    round_box(v, at(x + w - 47 - 24 - gap, y + 21.5f, gap, 5), 3, now.lost ? grey(0.5f, 0.6f) : kind_ink(now.kind));
    stop_at(v, x, y, 1, 0xE977, L"This PC", L"ETA Player", 1);
    stop_at(v, x + (w - 94) / 2, y, 2, 0xE950, paired ? F(L"%ls%ls", rx_name[0] ? rx_name : L"Receiver", more) : L"No receiver", now.lost ? L"" : path_name(), 1);
    stop_at(v, x + w - 94, y, 3, 0xE7F5, none ? L"DAC" : F(L"%ls%ls", dac_name, more_dacs), none ? L"" : rate_name(), none ? 0.4f : 1);
    y += 108;
    bool can = paired && !now.lost;
    y = heading(v, x, y, L"Play Mode") - 2;
    mode_slider(v, at(x, y, w, ahead < 0 ? 42 : 52), can);
    y += ahead < 0 ? 52 : 62;
    char p[200];
    if (!(details && !now.lost) && playing_as() != STORED && can && fit_card(wish.on ? wish.buffer : buffer, wish.on ? wish.cycle : cycle, min_us, p, sizeof p)[0]) y = warn(v, x, y, w, W(p), orange(), true);
    if (problem_text[0]) y = warn(v, x, y, w, problem_text, dark ? rgba(1, 0.45f, 0.4f, 1) : rgba(0.78f, 0.1f, 0.1f, 1), false);
    if (switched[0]) y = warn(v, x, y, w, switched, orange(), false);
    if (notice[0]) y = warn(v, x, y, w, notice, orange(), false);
    y += 8;
    if (details) y = expert(v, x, y, w);
    if (details || now.lost || updating) y = receiver_rows(v, x, y, w);
    return y;
}

float panel_room(void)
{
    double t = still ? 1 : fmin((now_s() - room_since) / 0.28, 1);
    float k = (float)(t * t * (3 - 2 * t)), to = panel_open ? 1 : 0;
    if (t < 1) go_on();
    return room_from + (to - room_from) * k;
}
void panel_show(bool on) { if (on == panel_open) return; room_from = panel_room(); panel_open = on; room_since = now_s(); pop = 0; if (on) scroll = 0; redraw(); }
bool panel_holds(float x, float y) { return panel_room() > 0 && (in_box(whole, x, y) || pop); }

/* The pop-up of an icon: its setting on a slider, and what else could play. */
static size_choice sizes[24];
static int nsizes, size_now;
static box slider;
static void set_sizes(void)
{
    nsizes = 0;
    if (!details || now.lost || playing_as() == STORED) return;
    if (pop == 1) { nsizes = rows_cycle(buffer, cycle, sizes); size_now = cycle; }
    if (pop == 2) { nsizes = rows_buffer(buffer, cycle, min_us, usb_auto ? 0 : usb, sizes); size_now = buffer; }
    if (pop == 3) { nsizes = rows_usb(buffer, usb, usb_auto, usb_most, sizes); size_now = usb_auto ? 0 : usb; }
}
static void send_size(void)
{
    if (pop_pick < 0 || pop_pick >= nsizes) return;
    int us = sizes[pop_pick].us;
    pop_since = now_s();
    if (us == size_now) return;
    wish.on = false;
    if (pop == 1) run("cycle %d", us);
    if (pop == 2) run("rx buffer %g", us / 1000.0);
    if (pop == 3 && !us) run("rx usb auto");
    if (pop == 3 && us) run("rx usb %g", us / 1000.0);
}
static bool useful(const heard *r) { return r->on || !strcmp(r->status, "paired") || !strcmp(r->status, "available"); }
static void draw_pop(view *v)
{
    set_sizes();
    int n = 0;
    bool many = pop == 2 ? non > 1 : ndacon > 1;
    if (pop == 2) for (int i = 0; i < nrx; i++) n += useful(&rxs[i]);
    if (pop == 3) n = ndac;
    if (n < 2) n = 0;
    float w = 270, h = 36 + (nsizes ? 74.f : 0) + (nsizes && n ? 16.f : 0) + (float)n * 30 + (many ? 22 : 0), x = fminf(fmaxf(pop_box_x - w / 2, 8), v->w - w - 8), y = whole.y + 116 - scroll + (nwait ? 34 + 38.f * (float)nwait : 0);
    spot_add(v, at(0, 0, v->w, v->h_), R_POP, 0, ROLE_AREA, L"");   /* a click beside it closes it */
    box b = at(x, y, w, h);
    shadow(v, b, 14, 14, 5, 0.4f);
    round_box(v, b, 14, solid(0.16f));
    round_line(v, b, 14, 1, fg(0.16f));
    spot_add(v, b, R_NOTHING, 2, ROLE_AREA, L"");
    x += 18; w -= 36; y += 18;
    if (nsizes) {
        static const wchar_t *const T[] = { L"", L"Send Cycle", L"Receiver Buffer", L"USB Cycle" };
        int k = 0;
        for (int i = 0; i < nsizes; i++) if (sizes[i].us == size_now) k = i;
        if (pop_pick >= 0 && (now_s() - pop_since < 4 || is_down(v, R_SIZE, 0)) && pop_pick < nsizes) { if (k == pop_pick && !is_down(v, R_SIZE, 0)) pop_pick = -1; else k = pop_pick; } else pop_pick = -1;   /* until the receiver has it, the knob stays; 4 s at most */
        wchar_t name[60], *rest;
        wide(sizes[k].name, name, N(name));
        if ((rest = wcschr(name, ':'))) { *rest = 0; rest += 2; } else rest = (wchar_t *)L"";
        text(v, at(x, y, w, 20), T[pop], 14, REGULAR, LEFT, fg(1));
        text(v, at(x, y, w, 20), name, 14, SEMIBOLD, RIGHT, fg(1));
        slider = at(x, y + 24, w, 26);
        spot *s = spot_add(v, slider, R_SIZE, 0, ROLE_SLIDER, F(L"%ls: %ls", T[pop], name));
        s->off = nsizes < 2;
        float at_ = nsizes > 1 ? (float)k / (float)(nsizes - 1) : 0, kx = x + 9 + (w - 18) * at_;
        round_box(v, at(x, y + 35, w, 4), 2, fg(0.2f));
        round_box(v, at(x, y + 35, kx - x, 4), 2, kind_ink(READY));
        circle(v, kx, y + 37, 9, grey(1, 1));
        ring(v, kx, y + 37, 9, 1, grey(0, 0.25f));
        const wchar_t *c = sizes[k].us ? samples(sizes[k].us) : L"";
        text(v, at(x, y + 54, w, 18), F(L"%ls%ls%ls", c, c[0] && rest[0] ? L" \u00b7 " : L"", rest), 12, REGULAR, LEFT, fg(0.6f));
        y += 74;
        if (n) { fill(v, at(x, y + 5, w, 1), fg(0.15f)); y += 16; }
    }
    if (many) { text(v, at(x, y, w, 18), F(L"%d play together", pop == 2 ? non : ndacon), 12, REGULAR, LEFT, fg(0.6f)); y += 22; }
    for (int i = 0; n && i < (pop == 2 ? nrx : ndac); i++) {
        if (pop == 2 && !useful(&rxs[i])) continue;
        bool on = pop == 2 ? rxs[i].on : dacs[i].on;
        const wchar_t *t = pop == 2 ? rxs[i].name : dacs[i].name;
        spot_add(v, at(x, y, w, 28), R_ONLY, i, ROLE_RADIO, t)->on = on;
        if (is_hot(v, R_ONLY, i)) round_box(v, at(x - 6, y, w + 12, 28), 7, fg(0.08f));
        icon(v, x + 8, y + 14, on ? 0xECCB : 0xECCA, 15, on ? kind_ink(READY) : fg(0.6f));
        text(v, at(x + 26, y, w - 26, 28), F(L"%ls%ls", many ? L"Only " : L"", t), 14, REGULAR, LEFT, fg(1));
        y += 30;
    }
}

void panel_draw(view *v, box b)
{
    float k = panel_room(), foot = 48, warn_h = now.quiet || !now.title ? 0 : 24 + 20 + para(NULL, 0, 0, b.w - 74, now.text, 13, REGULAR, LEFT, 6, fg(1));
    float need = 58 + tall + foot + warn_h, h = fminf(need, b.h);
    box all = at(b.x, b.y, b.w, h), pill = at(b.x + b.w - 132, b.y, 132, 36);
    whole = at(pill.x + (all.x - pill.x) * k, pill.y, pill.w + (all.w - pill.w) * k, pill.h + (all.h - pill.h) * k);
    shadow(v, whole, 20, 14, 4, 0.3f * k);
    round_box(v, whole, 18 + 2 * k, solid(dark ? 0.08f : 0.14f));
    clip_push(v, whole);
    spot_add(v, whole, R_NOTHING, 0, ROLE_AREA, L"");
    float x = all.x + 16, w = all.w - 32;
    text(v, at(x, b.y + 8, w - 40, 36), L"Receiver", 15, SEMIBOLD, LEFT, fg(1));
    box c = at(all.x + all.w - 42, b.y + 10, 32, 32);
    round_box(v, c, 16, fg(0.1f));
    click_button(v, c, R_CLOSE, 0, L"Hide the receiver");
    icon(v, c.x + 16, c.y + 16, 0xE711, 12, fg(1));
    box in = at(all.x, b.y + 50, all.w, h - 50 - foot - warn_h);
    clip_push(v, in);
    if (tall > in.h) scroll = fminf(fmaxf(scroll, 0), tall - in.h + 8); else scroll = 0;
    float was = tall;
    tall = inside(v, x, in.y + 8 - scroll, w) + scroll - in.y;
    if (fabsf(was - tall) > 0.5f) go_on();
    scroll_bar(v, at(in.x + in.w - 12, in.y, 12, in.h), &scroll, tall, R_SCROLL);
    clip_pop(v);
    float y = in.y + in.h;
    if (warn_h > 0) {
        icon(v, x + 14, y + warn_h / 2, now.kind == BAD ? 0xE7BA : 0xE946, 24, kind_ink(now.kind));
        text(v, at(x + 42, y + 12, w - 42, 20), now.title, 14, SEMIBOLD, LEFT, fg(1));
        para(v, x + 42, y + 32, w - 42, now.text, 13, REGULAR, LEFT, 6, fg(0.6f));
        y += warn_h;
    }
    fill(v, at(all.x, y, all.w, 1), fg(0.1f));
    spot *s = spot_add(v, at(all.x, y, all.w, foot), R_DETAILS, 0, ROLE_CHECK, L"Details for Experts");
    s->on = details;
    if (is_hot(v, R_DETAILS, 0)) round_box(v, at(all.x + 8, y + 6, all.w - 16, foot - 12), 10, fg(0.06f));
    tile(v, x, y + 11, 0xE9E9);
    text(v, at(x + 36, y, w - 60, foot), L"Details for Experts", 14, REGULAR, LEFT, fg(1));
    icon(v, x + w - 8, y + foot / 2, details ? 0xE70D : 0xE70E, 11, fg(0.6f));
    clip_pop(v);
    round_line(v, whole, 18 + 2 * k, 1, grey(1, dark ? 0.16f : 0.6f));
    if (pop) draw_pop(v);
}

/* ---- clicks ---- */

static void switch_rx(int i, bool on)   /* `group a,b`: the first leads the clock; one stays on */
{
    char l[900] = "";
    for (int k = 0; k < nrx; k++) if (rxs[k].on && (on || k != i)) snprintf(l + strlen(l), sizeof l - strlen(l), "%s%.79s", l[0] ? "," : "", rxs[k].sel);
    if (on) snprintf(l + strlen(l), sizeof l - strlen(l), "%s%.79s", l[0] ? "," : "", rxs[i].sel);
    if (l[0]) run("group %s", l);
}
static void switch_dac(int i, bool on)
{
    char l[900] = "";
    int n = 0;
    for (int k = 0; k < ndac; k++) if (dacs[k].on && (on || k != i)) { snprintf(l + strlen(l), sizeof l - strlen(l), " %.79s", dacs[k].id); n++; }
    if (on) { snprintf(l + strlen(l), sizeof l - strlen(l), " %.79s", dacs[i].id); n++; }
    if (n && n <= 4) run("rx output%s", l);
}
static void choose(const char *command, const char *key, const wchar_t *const *names, const char *const *words, int otherwise)
{
    int now_ = word_of(key, words, 3, otherwise), ids[3];
    for (int i = 0; i < 3; i++) ids[i] = i == now_ ? -i - 1 : i + 1;
    int r = menu(win, names, ids, 3);
    if (r) run("%s %s", command, words[r - 1]);
}
static DWORD WINAPI nets(void *arg)   /* a busy eta-send never stalls the window */
{
    char *j = arg;
    if (ask("interfaces", j, 16384)) j[0] = 0;
    if (!PostMessageW(win, WM_APP_NETS, 0, (LPARAM)j)) free(j);
    return 0;
}
void panel_nets(char *j)
{
    static char list[16384];
    static wchar_t t[25][240];
    char o[1024], names[25][100], mode[100];
    wchar_t n[100], l[120];
    const wchar_t *items[25] = { L"Auto" };
    int ids[25], k = 1;
    jsub(j, "interfaces", list, sizeof list);
    jraw(j, "mode", mode, sizeof mode);
    strcpy(names[0], "auto");
    for (const char *p = list, *e = p + strlen(p); k < 25 && jnext(&p, e, o, sizeof o);) {
        if (!jstr(o, "name", n, N(n))[0]) continue;
        utf8(n, names[k], sizeof names[k]);
        jstr(o, "label", l, N(l));
        swprintf(t[k], N(t[k]), L"%ls%ls%ls%ls%ls", n, l[0] && wcscmp(l, n) ? L" (" : L"", l[0] && wcscmp(l, n) ? l : L"", l[0] && wcscmp(l, n) ? L")" : L"", jbool(o, "link") ? L"" : L", no link");
        items[k] = t[k];
        k++;
    }
    for (int i = 0; i < k; i++) ids[i] = strcmp(names[i], mode) ? i + 1 : -i - 1;
    if (!j[0]) message(L"ETA's service isn't running.");
    else { int r = menu(win, items, ids, k); if (r) run("interface %s", names[r - 1]); }
    free(j);
}
void panel_click(view *v, int id, int arg)
{
    switch (id) {
    case R_CLOSE: panel_show(false); break;
    case R_ALLOW: if (arg < nwait) { run("rx pair %s", waits[arg].id); waiting_until = 0; } break;
    case R_STOP: pop = pop == arg ? 0 : arg; pop_pick = -1; for (int i = 0; i < v->nspots; i++) if (v->spots[i].id == id && v->spots[i].arg == arg) pop_box_x = v->spots[i].b.x + 47; break;
    case R_POP: pop = 0; break;
    case R_MODE: wish = want_mode((mode)arg, min_us, wifi == 1, ahead, now_s()); { char c[60]; if (want_next(&wish, buffer, cycle, ahead, now_s(), c, sizeof c)) run("%s", c); } break;
    case R_DSD: choose("dsd", "dsd", DSD_NAMES, DSD_WORDS, 0); break;
    case R_SENDER: choose("sender", "sender_mode", SENDER_NAMES, SENDER_WORDS, 1); break;
    case R_NET: { char *j = calloc(1, 16384); HANDLE t = j ? CreateThread(NULL, 0, nets, j, 0, NULL) : NULL; if (t) CloseHandle(t); else free(j); break; }
    case R_UPDATE: {
        char s[60], n[40];
        jraw(status_j, "rx_version", n, sizeof n);
        if (rx_new.found == REL_NEW) rx_install(); else rx_check(jraw(status_j, "rx_system", s, sizeof s), n);
        break;
    }
    case R_MOVE: run("autoswitch %s", auto_switch ? "off" : "on"); break;
    case R_DETAILS: details = !details; pop = 0; break;
    case R_OTHER: other_dacs = !other_dacs; break;
    case R_RX: if (arg < nrx && !(rxs[arg].on && non == 1)) switch_rx(arg, !rxs[arg].on); break;
    case R_DAC: if (arg < ndac && !(dacs[arg].on && ndacon == 1)) switch_dac(arg, !dacs[arg].on); break;
    case R_ONLY:
        if (pop == 2 && arg < nrx && (non > 1 || !rxs[arg].on)) run("group %s", rxs[arg].sel);
        if (pop == 3 && arg < ndac && (ndacon > 1 || !dacs[arg].on)) run("rx output %s", dacs[arg].id);
        pop = 0;
        break;
    }
    redraw();
}
static bool slid;
void panel_drag(view *v, int phase, int id, int arg, float x)
{
    if (phase >= 10) {   /* the right button: Unpair on the paired receiver */
        const wchar_t *const t[] = { L"Unpair\u2026" };
        if (id != R_RX || arg >= nrx || !rxs[arg].paired || menu(win, t, (const int[]){ 1 }, 1) != 1) return;
        if (MessageBoxW(win, L"Unpair this PC from the receiver?\n\nTo pair again, choose Allow in ETA Player on a computer that's still paired, or use eta-tui on the receiver (key p).",
                        L"Unpair", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) == IDOK) run("unpair");
        return;
    }
    if (id == R_SIZE && nsizes > 1) {
        pop_pick = (int)(fminf(fmaxf((x - slider.x - 9) / (slider.w - 18), 0), 1) * (float)(nsizes - 1) + 0.5f);
        if (phase == RELEASE) send_size();
        redraw();
    }
    static float began;
    if (id == R_MODE) {   /* the knob under the mouse; let go, it takes the mode there */
        if (phase == PRESS) { began = x; slid = false; }
        if (fabsf(x - began) > 3) slid = true;
        knob = phase != RELEASE && slid && playing_as() != OWN ? x : -1;
        if (phase == RELEASE && slid) {
            int m = (int)((x - modes_x) / modes_w), n = ahead < 0 ? 3 : 4;
            m = m < 0 ? 0 : m >= n ? n - 1 : m;
            if (m != arg && !(m == STORED && why_not()[0])) panel_click(v, R_MODE, m);
        }
        redraw();
    }
    if (id == R_SCROLL) { POINT p; GetCursorPos(&p); ScreenToClient(win, &p); for (int i = 0; i < v->nspots; i++) if (v->spots[i].id == R_SCROLL) { scroll_drag(v->spots[i].b, &scroll, tall, (float)p.y * 96 / v->dpi); break; } }
}
bool panel_popup(void) { bool was = pop != 0; pop = 0; if (was) redraw(); return was; }
bool panel_wheel(float x, float y, float notches) { if (!panel_open || !in_box(whole, x, y)) return false; if (!pop) scroll -= notches * 60; redraw(); return true; }
bool panel_key(view *v, int id, int arg, int by)
{
    (void)v; (void)arg;
    if (id != R_SIZE || nsizes < 2) return false;
    int k = pop_pick;
    for (int i = 0; k < 0 && i < nsizes; i++) if (sizes[i].us == size_now) k = i;
    k += by;
    pop_pick = k < 0 ? 0 : k >= nsizes ? nsizes - 1 : k;
    send_size();
    redraw();
    return true;
}
