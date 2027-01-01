/* Pretend receivers for test_switch_mac.c and test_switch_send.c: the senders' own code against the same cases
 * (SPEC 11.5 to 11.7), on a pretend clock. The including file gives deliver(), tick_sender(), playing_to() (the receiver it
 * is READY for, or ""), says_switched() and says_notice() (what the apps show, or ""), start(chosen), set_wifi(),
 * choose(list), chosen() (how many), peers_text() (`peers`) and settings(). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LOG_TO (getenv("SWITCH_LOG") ? getenv("SWITCH_LOG") : "/dev/null")   /* the sender's own log: SWITCH_LOG=/dev/stdout */
#undef assert   /* stderr is that log */
#define assert(x) do { if (!(x)) { printf("line %d: %s; playing to \"%s\", says \"%s\"\n", __LINE__, #x, playing_to(), says_switched()); exit(1); } } while (0)

enum { WORKS, ONLY_DEFAULTS, NEVER, SILENT_DAC, PLAYS_ANOTHER, NO_DAC };   /* how it takes a stream */
typedef struct {
    const char *name; uint8_t id, mac; int ifi; bool on, busy, refuses, knows;
    int how; uint32_t buffer, cycle, rate; uint16_t gen; bool playing; int opens, sets;
    bool other;   /* another sender on this computer plays to it (ETA beside BAE Sender) */
    int taken;    /* times we took it from that one */
    uint16_t err;
    uint8_t fmt;
    uint32_t only;    /* the one rate it can play; 0 = 48000 and 44100 */
    uint32_t wont;    /* it lists S16 at this rate, but its DAC doesn't open with it */
    int wide;         /* 1: it takes S32 at 48000 too; 2: it lists that, and its DAC doesn't open with it either */
    bool lost_dac;    /* it says NO_DAC then, not UNSUPPORTED_FORMAT */
    uint64_t err_at;  /* its last ERROR: one a second at most */
    uint32_t room, size;   /* its largest packet, 0 = 1500; what the last OPEN said */
    int deaf;         /* so many PROBEs are lost */
    uint32_t slow;    /* ms its DAC takes to open: it answers nothing and sends no STATUS until open_at, as eta-rx does */
    uint64_t open_at;
    uint16_t open_gen;   /* the OPEN it did that for: a repeat changes nothing */
    bool old;         /* from before revision 1.6: it takes the 500 us cycle only */
    int32_t off;      /* ns out of sync with the others */
    bool nosync;      /* it reports no lag (Lyte OS, beta-OS, receivers before revision 1.9) */
    int32_t target;   /* the lag asked for in the last SYNC */
    uint8_t epoch;   /* 0: its id */
} fake_rx;
static int hellos;
static bool music;   /* the computer plays something */
static fake_rx R[4];
static double lead_ns, lead_seen;   /* the sender's larger buffer, and what a leader reports of it: its filter follows in seconds */
static uint64_t T = 1000000000000ull;
static struct { int who, type; } reply[64];
static int nreply;

static void deliver(int ifi, const uint8_t *b, int len, const uint8_t mac[6]);
static void tick_sender(void);
static const char *playing_to(void);
static const char *says_switched(void);
static void start(const char *chosen);
static void set_wifi(bool on);
static void hop(int i, bool wifi);   /* receiver i is reached over Wi-Fi from here, or over the cable */
static const char *says_notice(void);
static void choose(const char *list);
static int chosen(void);
static const char *peers_text(void);
static void settings(uint32_t cycle_us);
static uint32_t cycle_now(void);
static void autoswitch(bool on);   /* the user's `autoswitch` */
static bool autoswitch_kept(bool on);   /* in the status, and saved for the next start */
static bool says_error(const char *part);
static known_rx *known(void);
static const char *known_file(void);
static const char *taken_out_file(void);
static void wifi_checks(void);   /* Kitchen, on Wi-Fi, has joined Beta-OS on the cable */

static void rig_send(int ifi, const uint8_t dst[6], const uint8_t *b)
{
    if (b[2] != ETA_VERSION || b[3] == 0) return;
    uint8_t type = b[3];
    hellos += type == ETA_T_HELLO;
    for (int i = 0; i < 4; i++) {
        uint8_t mac[6] = { 2, 0, 0, 0, 0, R[i].mac };
        if (!R[i].on || R[i].ifi != ifi || (dst[0] != 0xff && memcmp(dst, mac, 6)) || nreply == 64) continue;
        fake_rx *r = &R[i];
        int back = 0;
        size_t off = ETA_CTRL_HDR, len = ETA_CTRL_HDR + eta_get16(b + 6);
        uint8_t tag, n;
        const uint8_t *v;
        uint32_t level = 0;
        bool takeover = false;
        while ((type == ETA_T_SYNC || type == ETA_T_OPEN || type == ETA_T_SET || type == ETA_T_PROBE) && eta_ctrl_next_tlv(b, len, &off, &tag, &v, &n) > 0) {
            if (tag == ETA_TAG_TARGET_LAG) r->target = (int32_t)eta_get32(v);
            if (tag == ETA_TAG_CYCLE_US) r->cycle = eta_get16(v);
            if (tag == ETA_TAG_GENERATION) r->gen = eta_get16(v);
            if (tag == ETA_TAG_RATE) r->rate = eta_get32(v);
            if (tag == ETA_TAG_FORMAT) r->fmt = v[0];
            if (tag == ETA_TAG_MAX_PACKET) r->size = eta_get16(v);
            if (type == ETA_T_OPEN) r->target = 0;
            if (tag == ETA_TAG_BUFFER_US) level = eta_get32(v);
            if (tag == ETA_TAG_BUFFER_MS) level = eta_get16(v) * 1000u;
            takeover |= tag == ETA_TAG_TAKEOVER;
            if (tag == ETA_TAG_PROBE_SIZE) r->gen = eta_get16(v);
        }
        if (type == ETA_T_HELLO) back = r->refuses ? ETA_T_ERROR : ETA_T_CAPS;
        else if (type == ETA_T_PROBE) back = r->deaf && r->deaf-- ? 0 : ETA_T_PROBE_OK;
        else if (type == ETA_T_SET && level) { r->buffer = level; r->sets++; back = ETA_T_CAPS; }
        else if (type == ETA_T_CLOSE) r->playing = false;
        else if (type == ETA_T_OPEN) {
            r->opens++;
            r->err = ETA_ERR_BUSY;
            if (r->other && takeover) { r->other = false; r->taken++; }
            if (r->how == PLAYS_ANOTHER || r->other) back = ETA_T_ERROR;
            else if (r->size > (r->room ? r->room : 1500) || (r->old && r->cycle != 500)) { r->err = ETA_ERR_BAD_PACKET_SIZE; back = ETA_T_ERROR; }
            else if (r->wont && r->rate == r->wont && (r->fmt == ETA_FMT_S16_LE || r->wide == 2)) { r->err = r->lost_dac ? ETA_ERR_NO_DAC : ETA_ERR_UNSUPPORTED_FORMAT; back = ETA_T_ERROR; }
            else if (r->how != NEVER && (r->how != ONLY_DEFAULTS || (r->cycle == 500 && r->buffer == 20000))) {
                if (!r->playing || r->gen != r->open_gen) r->open_at = T + r->slow * 1000000ull;
                r->open_gen = r->gen; r->playing = true; back = ETA_T_OPEN_OK;
            }
        }
        if (back == ETA_T_ERROR) {
            if (r->err_at && T - r->err_at < 1000000000ull) continue;
            r->err_at = T;
        }
        if (back) { reply[nreply].who = i; reply[nreply++].type = back; }
    }
}

static void rx_says(int i, int type)
{
    uint8_t b[512], v = ETA_VERSION, st = R[i].busy || R[i].other ? ETA_ST_STREAMING : ETA_ST_IDLE, id[ETA_DEVID_LEN], f[15] = { ETA_FMT_S16_LE, 0, 0, 0, 0, ETA_FMT_S16_LE, 0, 0, 0, 0, ETA_FMT_S32_LE }, p[2], mac[6] = { 2, 0, 0, 0, 0, R[i].mac };
    memset(id, R[i].id, sizeof id);
    eta_put32(f + 1, R[i].only ? R[i].only : 48000);
    eta_put32(f + 6, R[i].only ? R[i].only : 44100);
    eta_put32(f + 11, 48000);
    eta_ctrl_begin(b, sizeof b, (uint8_t)type, R[i].epoch ? R[i].epoch : R[i].id);
    if (type == ETA_T_CAPS) {
        eta_put16(p, (uint16_t)(R[i].room ? R[i].room : 1500));
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_VERSIONS, &v, 1);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_NAME, R[i].name, (uint8_t)strlen(R[i].name));
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_FORMATS, f, R[i].how == NO_DAC ? 0 : R[i].wide ? 15 : 10);
        uint8_t bu[8];
        eta_put32(bu, R[i].buffer);
        eta_put32(bu + 4, 1000);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_BUFFER_US, bu, 8);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_MAX_PACKET, p, 2);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_STATE, &st, 1);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_DEVICE_ID, id, sizeof id);
        R[i].knows = true;
    } else if (type == ETA_T_STATUS) {
        uint8_t run = R[i].playing && R[i].how != SILENT_DAC, many[24] = { 0 };
        st = R[i].playing || R[i].other ? ETA_ST_STREAMING : ETA_ST_IDLE;
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_STATE, &st, 1);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_OUTPUT_RUNNING, &run, 1);
        if (R[i].playing || R[i].other) {   /* the other sender's stream too: everyone hears of it */
            eta_put16(p, R[i].playing ? R[i].gen : 0x5555);
            eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_GENERATION, p, 2);
            eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_PLAYED_POS, many, 8);
            eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_COUNTERS, many, 24);
            eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_OUTPUT_DELAY, many, 4);
            eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_RING_LEVEL, many, 4);
            uint8_t lag[8] = { 0 };
            eta_put32(lag, (uint32_t)((R[i].target ? R[i].target : 20000000 + (int32_t)lead_seen) + R[i].off));   /* a follower holds what it was told */
            if (!R[i].nosync) eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_SYNC_LAG, lag, 8);
        }
    } else if (type == ETA_T_PROBE_OK || type == ETA_T_OPEN_OK) {
        eta_put16(p, R[i].gen);
        eta_ctrl_add_tlv(b, sizeof b, type == ETA_T_PROBE_OK ? ETA_TAG_PROBE_SIZE : ETA_TAG_GENERATION, p, 2);
    } else {
        eta_put16(p, R[i].refuses ? ETA_ERR_NOT_PAIRED : R[i].err);
        eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_ERROR_CODE, p, 2);
    }
    deliver(R[i].ifi, b, eta_ctrl_finish(b), mac);
}

static void run(double seconds)
{
    for (int k = 0; k < (int)(seconds * 10); k++) {
        T += 100000000ull;
        lead_seen += (lead_ns - lead_seen) * 0.18;
        int n = nreply;
        struct { int who, type; } now_[64];
        memcpy(now_, reply, sizeof now_);
        nreply = 0;
        for (int i = 0; i < n; i++) if (T < R[now_[i].who].open_at) memcpy(&reply[nreply++], &now_[i], sizeof reply[0]); else if (R[now_[i].who].on) rx_says(now_[i].who, now_[i].type);
        for (int i = 0; i < 4; i++) if (R[i].on && R[i].knows && T > R[i].open_at) rx_says(i, ETA_T_STATUS);   /* every peer gets it (SPEC 11) */
        tick_sender();
    }
}

enum { C, OLD, NEW, D };   /* C answers before OLD: the unlucky order */
static void begin(const char *what, const char *chosen)
{
    printf("     %s\n", what);
    static const fake_rx r[4] = { { .name = "Bedroom", .id = 0xc1, .mac = 3, .buffer = 50000 }, { .name = "Beta-OS", .id = 0xa1, .mac = 1, .buffer = 50000, .on = true },
                                  { .name = "Lyte-OS", .id = 0xb1, .mac = 1, .buffer = 50000 }, { .name = "Kitchen", .id = 0xd1, .mac = 4, .buffer = 50000 } };
    music = false;
    lead_ns = lead_seen = 0;
    memcpy(R, r, sizeof R);
    nreply = 0;
    set_wifi(false);
    start(chosen);
    run(4);
    assert(!strcmp(playing_to(), "Beta-OS") && !says_switched()[0]);
}
static void off(int i) { R[i].on = R[i].knows = R[i].playing = false; }
static bool shows_off(const char *name)   /* listed as "not answering" */
{
    char want[80];
    snprintf(want, sizeof want, "\"name\":\"%s\"", name);
    const char *p = strstr(strstr(peers_text(), "\"seen\""), want), *e = p ? strchr(p, '}') : NULL, *q = p ? strstr(p, "not answering") : NULL;
    return q && q < e;
}
static void played_before(int i) { uint8_t id[16]; memset(id, R[i].id, 16); known_use(known(), id, true, known_file()); }
/* Turns it on: the seconds until it plays, which must be under 6 */
static void plays_soon(int i, const char *how)
{
    uint64_t t0 = T;
    R[i].on = true;
    while (!R[i].playing && T - t0 < 60 * SWITCH_SEC) run(0.1);
    printf("       %s: sound %.1f s after it was there\n", how, (double)(T - t0) * 1e-9);
    assert(T - t0 < 6 * SWITCH_SEC && !strcmp(playing_to(), R[i].name));
}
#define ON(who) assert(!strcmp(playing_to(), who))

static void cases(void)
{
    begin("card swapped in the same Pi: the new one within 3 s, and the apps say so", "");
    off(OLD); run(20); ON(""); R[NEW].on = true; run(3); ON("Lyte-OS"); assert(!strcmp(says_switched(), "Beta-OS"));
    run(700); ON("Lyte-OS"); assert(!says_switched()[0]);

    begin("the same card set up again: followed, nothing to tell", "");
    off(OLD); R[NEW].on = true; R[NEW].name = "Beta-OS"; run(3); ON("Beta-OS"); assert(!says_switched()[0]);

    begin("two receiver programs at one address: no endless restarts, the one that came last plays; it stops: the other plays", "");
    R[NEW].id = R[OLD].id; R[NEW].name = "Beta-OS"; R[NEW].epoch = 0x77; R[NEW].on = R[NEW].knows = true; run(5);
    { int n = hellos; music = true; run(30); ON("Beta-OS"); assert(hellos - n < 15 && R[NEW].opens == 1 && R[NEW].playing); }   /* SPEC 11.8 asks who is there every 5 s, on each adapter */
    off(NEW); R[OLD].playing = false; run(8); ON("Beta-OS"); assert(R[OLD].playing);

    begin("the old one restarts within 45 s, another is there: stays with the old one", "");
    R[C].on = true; off(OLD); run(45); ON(""); R[OLD].on = true; run(3); ON("Beta-OS"); run(120); ON("Beta-OS"); assert(!says_switched()[0]);

    begin("gone for good, one other: switches after about a minute, and stays when the old one returns", "");
    R[C].on = true; off(OLD); run(48); ON(""); run(20); ON("Bedroom"); assert(!strcmp(says_switched(), "Beta-OS"));
    R[OLD].on = true; run(120); ON("Bedroom");

    begin("two others: the user picks", "");
    R[C].on = R[D].on = true; off(OLD); run(300); ON("");

    begin("the other one plays from another sender: left alone until it stops", "");
    R[C].on = R[C].busy = true; off(OLD); run(300); ON(""); R[C].busy = false; run(4); ON("Bedroom");

    begin("the other one doesn't pair by itself (pair_all = off): never", "");
    R[C].on = R[C].refuses = true; off(OLD); run(300); ON("");

    begin("our own cable out for five minutes, then both answer, the other one first: stays", "");
    R[C].on = true; off(OLD); off(C); run(300); ON(""); R[OLD].on = R[C].on = true; run(100); ON("Beta-OS");

    begin("the other one only on Wi-Fi: never", "");
    off(OLD); set_wifi(true); R[C].on = true; run(300); ON("");

    begin("music plays, ours is turned off, another is turned on: the music goes there by itself, and stays", "");
    music = true; run(5); assert(R[OLD].playing); off(OLD); run(12); plays_soon(D, "12 s later");
    puts("     ours is turned on again: it joins, and the other plays on");
    R[OLD].on = true; run(100); ON("Kitchen"); assert(R[D].opens == 1 && R[D].playing && R[OLD].playing);
    begin("the same with 4 s between them, and with 10 minutes", "");
    music = true; run(5); off(OLD); run(4); plays_soon(D, "4 s later"); off(D); run(600); plays_soon(C, "10 minutes later");
    begin("switched off by the user: stays with ours, which plays again when it is back; on again: switches", "");
    assert(autoswitch_kept(true)); autoswitch(false); music = true; run(5); assert(autoswitch_kept(false) && R[OLD].playing);
    R[C].on = true; off(OLD); run(12); R[D].on = true; run(200); assert(!R[D].opens && !R[C].opens && strcmp(playing_to(), "Kitchen") && strcmp(playing_to(), "Bedroom") && !says_switched()[0]);
    R[OLD].on = true; run(10); ON("Beta-OS"); assert(R[OLD].playing);
    autoswitch(true); off(C); off(D); off(OLD); run(12); assert(autoswitch_kept(true)); plays_soon(D, "switched on again");
    begin("switched off, and ours is set up again (its address and name, another identity): followed", "");
    autoswitch(false); off(OLD); R[NEW].on = true; R[NEW].name = "Beta-OS"; run(5); ON("Beta-OS"); assert(!says_switched()[0]); music = true; run(5); assert(R[NEW].playing);
    begin("switched off, and another receiver has its address: not taken, and said", "");
    autoswitch(false); off(OLD); R[NEW].on = true; run(100); ON(""); assert(!says_switched()[0] && says_error("another receiver answers"));
    autoswitch(true); run(5); ON("Lyte-OS"); assert(!says_error("another receiver"));
    begin("the same with the music paused", "");
    off(OLD); run(12); R[D].on = true; run(6); ON("Kitchen"); assert(!R[D].opens);

    begin("ours restarts within 9 s (Lyte OS) while the music plays, another plays with it: that one plays on, ours joins again", "");
    R[C].on = true; music = true; run(12); assert(R[C].playing && R[OLD].playing); off(OLD); run(9); R[OLD].on = true; run(100); ON("Beta-OS"); assert(R[OLD].playing && R[C].playing && R[C].opens == 1);

    begin("a second sender here (BAE beside ETA) took ours; ours goes, another comes: we don't take that from it", "");
    music = true; run(5); assert(R[OLD].playing);
    R[OLD].playing = false; R[OLD].other = true; R[OLD].err = ETA_ERR_TAKEN_OVER; rx_says(OLD, ETA_T_ERROR); run(20); assert(R[OLD].other && !R[OLD].taken);
    off(OLD); R[OLD].other = false; run(12);
    { uint64_t t0 = T; R[D].on = true; while (strcmp(playing_to(), "Kitchen") && T - t0 < 20 * SWITCH_SEC) run(0.1); }
    ON("Kitchen"); assert(!R[D].opens); R[D].other = true;   /* both senders switched; the other one plays first */
    run(100); assert(R[D].other && !R[D].taken && !R[D].playing);
    puts("     it stops: ours plays");
    R[D].other = false; run(5); assert(R[D].playing);

    begin("ours played, both switched, and the other sender got there first: we don't take it, and ours plays when it stops", "");
    music = true; run(5); assert(R[OLD].playing); off(OLD); run(12);
    { uint64_t t0 = T; R[D].on = true; while (strcmp(playing_to(), "Kitchen") && T - t0 < 20 * SWITCH_SEC) run(0.1); }
    ON("Kitchen"); assert(!R[D].opens); R[D].other = true;
    run(100); assert(R[D].other && !R[D].taken && !R[D].playing);
    R[D].other = false; run(5); assert(R[D].playing);

    begin("the same, and ours only restarts", "");
    music = true; run(5); R[OLD].playing = false; R[OLD].other = true; R[OLD].err = ETA_ERR_TAKEN_OVER; rx_says(OLD, ETA_T_ERROR); run(20);
    off(OLD); run(9); R[OLD].on = true; run(100); assert(R[OLD].other && !R[OLD].taken);

    begin("the second sender switched first and plays: we wait where we are, and never take it", "");
    music = true; run(5); off(OLD); run(12); R[D].on = R[D].other = true; run(100); assert(R[D].other && !R[D].opens); R[D].other = false; run(6); assert(R[D].playing);


    begin("one was on all along, another is turned on after ours went: the new one", "");
    R[C].on = true; off(OLD); run(12); R[D].on = true; run(6); ON("Kitchen");

    begin("two are turned on one after the other: the last one", "");
    off(OLD); run(12); R[C].on = true; run(1.5); R[D].on = true; run(6); ON("Kitchen");

    begin("two were on all along: after a minute the one played to last", "");
    played_before(D); played_before(C); R[C].on = R[D].on = true; off(OLD); run(50); ON(""); run(15); ON("Bedroom");
    { known_rx k; known_load(&k, known_file()); assert(k.n >= 2 && k.id[0][0] == R[C].id && k.id[1][0] == R[D].id); }   /* after a restart too */

    begin("turned on, only on Wi-Fi, never played to: never", "");
    set_wifi(true); off(OLD); run(12); R[D].on = true; run(300); ON("");
    begin("turned on, only on Wi-Fi, played to before: switches", "");
    set_wifi(true); played_before(D); music = true; run(5); off(OLD); run(12); plays_soon(D, "on Wi-Fi");
    begin("on Wi-Fi all along, played to before: a minute", "");
    set_wifi(true); played_before(D); R[D].on = true; off(OLD); run(50); ON(""); run(15); ON("Kitchen");

    /* ---- SPEC 11.6 ---- */
#define KITCHEN "d1d1d1d1d1d1d1d1d1d1d1d1d1d1d1d1"
#define BETA    "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
    begin("ours is gone, the user turns on another: it takes its place, no group, one stream", "");
    R[D].on = true; off(OLD); run(12); music = true; choose(BETA "," KITCHEN); run(10);
    ON("Kitchen"); assert(chosen() == 1 && R[D].opens == 1 && R[D].playing && shows_off("Beta-OS"));
    R[OLD].on = true; run(20); ON("Kitchen"); assert(R[D].opens == 1 && chosen() == 2 && R[OLD].playing && !shows_off("Beta-OS"));

    begin("both answer: turning on another makes a group", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); music = true; run(5); assert(chosen() == 2 && R[D].playing && R[OLD].playing);

    puts("     the first of that group goes: the other plays on without a break; switched off after a minute");
    { int n = R[D].opens; off(OLD); run(50); ON("Kitchen"); assert(chosen() == 2 && R[D].opens == n); run(15); ON("Kitchen"); assert(chosen() == 1 && R[D].opens == n && shows_off("Beta-OS"));
      music = false; run(12); music = true; run(12); ON("Kitchen"); assert(R[D].playing && chosen() == 1);
      n = R[D].opens; R[OLD].on = true; run(30); assert(R[D].opens == n && R[OLD].playing && !shows_off("Beta-OS")); }

    begin("the second of a group goes, and is back within the minute: it joins again", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); music = true; run(5); off(D); run(40); R[D].on = true; run(10);
    assert(chosen() == 2 && R[D].playing && R[OLD].playing && R[OLD].opens == 1);

    begin("a group behind our own unplugged cable: both still chosen after five minutes", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); off(D); off(OLD); run(300); R[D].on = true; run(5); R[OLD].on = true; run(5);
    assert(chosen() == 2);

    begin("a group that is gone, and one other answers: it takes over after about a minute", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); off(D); off(OLD); R[C].on = true; run(45); ON(""); run(30); ON("Bedroom"); assert(chosen() == 1);

    /* ---- SPEC 11.8 ---- */
#define SAYS(part) assert(strstr(says_notice(), part))
    begin("music plays, another is turned on: it joins, and the first one notices nothing", "");
    music = true; run(5); assert(R[OLD].playing);
    { uint64_t t0 = T; R[D].on = true; while (!R[D].playing && T - t0 < 60 * SWITCH_SEC) run(0.1);
      printf("       it plays %.1f s after it was there\n", (double)(T - t0) * 1e-9); assert(T - t0 < 6 * SWITCH_SEC); }
    run(1); SAYS("Kitchen joined"); run(200); assert(chosen() == 2 && R[OLD].opens == 1 && R[D].opens == 1 && R[OLD].playing && R[D].target == 20000000 && !R[OLD].target);
    puts("     a pause: both again after it");
    music = false; run(12); assert(!R[OLD].playing && !R[D].playing); music = true; run(8); assert(R[OLD].playing && R[D].playing && R[D].opens == 2);
    puts("     taken out by hand: the first plays on, and it stays out, also after it is turned on again");
    choose(BETA); run(100); assert(!R[D].playing && chosen() == 1 && R[OLD].playing && R[OLD].opens == 2); off(D); run(20); R[D].on = true; run(100); assert(!R[D].playing && R[OLD].opens == 2);
    { known_rx k; known_load(&k, taken_out_file()); assert(k.n == 1 && k.id[0][0] == R[D].id); }   /* after a restart too */
    puts("     turned on by hand: it plays, and joins by itself from then on");
    choose(BETA "," KITCHEN); run(10); assert(R[D].playing && R[OLD].playing); off(D); run(80); assert(chosen() == 1); R[D].on = true; run(20); assert(R[D].playing);

    begin("the first one is taken out by hand: the other plays on", "");
    R[D].on = true; music = true; run(20); assert(R[D].playing); choose(KITCHEN); run(60); ON("Kitchen"); assert(!R[OLD].playing && R[D].playing && R[D].opens == 1 && chosen() == 1);
    music = false; run(12); music = true; run(12); ON("Kitchen"); assert(R[D].playing && !R[OLD].playing);

    begin("two are turned on at once: both join", "");
    music = true; run(5); R[C].on = R[D].on = true; run(20); assert(chosen() == 3 && R[C].playing && R[D].playing && R[OLD].opens == 1);

    begin("it can't get in sync: off again after 5 s, and said; not tried again; by hand it is", "");
    R[D].off = 3000000; R[D].on = true; music = true; run(20);
    assert(!R[D].playing && R[D].opens == 1 && chosen() == 1 && R[OLD].opens == 1 && strstr(peers_text(), "couldn't stay in sync")); SAYS("Kitchen couldn't stay in sync");
    run(100); off(D); run(20); R[D].on = true; run(100); assert(R[D].opens == 1); R[D].off = 0; choose(BETA "," KITCHEN); run(10); assert(R[D].playing && !strstr(peers_text(), "couldn't"));

    begin("it never answers OPEN: off, the first plays on", "");
    R[D].how = NEVER; R[D].on = true; music = true; run(30); assert(chosen() == 1 && R[OLD].opens == 1 && R[OLD].playing); SAYS("Kitchen didn't start");

    begin("the one that plays can't be followed (no group sync): nobody joins, and said once; by hand they still play together", "");
    R[OLD].nosync = R[D].on = true; music = true; run(12); assert(!R[D].opens && chosen() == 1); SAYS("Beta-OS can't play in sync with others, so Kitchen didn't join");
    choose(BETA "," KITCHEN); run(60); assert(chosen() == 2 && R[D].playing && R[OLD].playing && R[D].opens == 1);
    begin("the newcomer can't follow (no group sync): off again, the first plays on", "");
    R[D].nosync = R[D].on = true; music = true; run(20); assert(!R[D].playing && R[D].opens == 1 && chosen() == 1 && R[OLD].opens == 1); SAYS("Kitchen couldn't stay in sync");

    begin("it plays for another computer: not joined, nor within a minute after that stops; then it is", "");
    R[D].on = R[D].busy = true; music = true; run(100); assert(!R[D].opens); R[D].busy = false; run(50); assert(!R[D].opens); run(20); assert(R[D].playing);
    puts("     that computer takes it back: it leaves, and never takes it from there");
    R[D].playing = false; R[D].other = true; R[D].err = ETA_ERR_TAKEN_OVER; rx_says(D, ETA_T_ERROR); run(100);
    assert(R[D].other && !R[D].taken && chosen() == 1 && R[OLD].opens == 1); R[D].other = false; run(50); assert(!R[D].playing); run(20); assert(R[D].playing);
    puts("     new music here doesn't take it from there either");
    music = false; run(12); R[D].other = true; music = true; run(20); assert(R[D].other && !R[D].taken && R[OLD].playing);

    begin("its automatic pairing is off: not joined", "");
    R[D].on = R[D].refuses = true; music = true; run(100); assert(!R[D].opens && chosen() == 1);
    begin("it can't play this rate: not joined, and said", "");
    R[D].only = 44100; R[D].on = true; music = true; run(100); assert(!R[D].opens && chosen() == 1); SAYS("Kitchen can't play 48 kHz");
    begin("no DAC yet: joins once it has one", "");
    R[D].how = NO_DAC; R[D].on = true; music = true; run(30); assert(!R[D].opens); R[D].how = WORKS; run(8); assert(R[D].playing);
    begin("switching by itself is off: nor does another join", "");
    autoswitch(false); R[D].on = true; music = true; run(100); assert(!R[D].opens && chosen() == 1); autoswitch(true); run(8); assert(R[D].playing);

    begin("a group that plays loses one three times in a minute: the one that stayed plays alone", "");
    R[D].on = true; music = true; run(20); for (int i = 0; i < 3; i++) { off(D); run(4); R[D].on = true; run(9); }
    run(60); assert(chosen() == 1 && R[OLD].playing && !R[D].playing && R[OLD].opens == 1); SAYS("only Beta-OS plays now");
    begin("the newest falls out of sync three times: it plays alone", "");
    R[D].on = true; music = true; run(20); R[D].off = 3000000; run(40);
    assert(chosen() == 1 && R[D].playing && !R[OLD].playing); SAYS("only Kitchen plays now"); run(100); assert(!R[OLD].playing);
    begin("twice, then it holds: still a group", "");
    R[D].on = true; music = true; run(20); R[D].off = 3000000; run(11); R[D].off = 0; run(100); assert(chosen() == 2 && R[D].playing && R[OLD].playing);

    begin("the cable is pulled for 5 s: both play again", "");
    R[D].on = true; music = true; run(20); off(D); off(OLD); run(5); R[D].on = R[OLD].on = true; run(15); assert(chosen() == 2 && R[D].playing && R[OLD].playing);

    begin("on Wi-Fi, never played to: not joined", "");
    set_wifi(true); R[D].on = true; music = true; run(100); assert(!R[D].opens);
    begin("on Wi-Fi, played to before: joins, with a larger buffer until a pause", "");
    settings(1000);   /* the user's own sizes: not ETA's for Wi-Fi */
    set_wifi(true); played_before(D); music = true; run(5); R[D].on = true; run(20); assert(R[D].playing && R[OLD].playing && R[OLD].opens == 1);
    wifi_checks();

    /* ---- SPEC 11.7 ---- */
    begin("the first stream works: nobody's settings change", "");
    settings(2000); music = true; run(20); assert(R[OLD].playing && R[OLD].cycle == 2000 && R[OLD].buffer == 50000 && !R[OLD].sets && !says_notice()[0]);
    puts("     later failures are not a first stream: nothing changes");
    R[OLD].how = NEVER; off(OLD); run(2); R[OLD].on = true; run(30); assert(!R[OLD].sets && cycle_now() == 2000);

    begin("someone sets the receiver's buffer during the first stream, so it ends that one: their choice stays", "");
    settings(2000); music = true; run(3); assert(R[OLD].playing);
    R[OLD].playing = false; R[OLD].buffer = 120000; rx_says(OLD, ETA_T_CAPS); rx_says(OLD, ETA_T_STATUS); run(20);
    assert(R[OLD].playing && !R[OLD].sets && R[OLD].buffer == 120000 && cycle_now() == 2000 && !says_notice()[0]);

    begin("the receiver is away for a moment during the first stream: nobody's settings change", "");
    settings(2000); music = true; run(3); off(OLD); R[OLD].playing = false; run(2); R[OLD].on = true; run(20);
    assert(R[OLD].playing && !R[OLD].sets && cycle_now() == 2000);

    begin("the first stream fails and ETA's defaults work: kept, and said", "");
    settings(2000); R[OLD].how = ONLY_DEFAULTS; music = true; run(20);
    assert(R[OLD].playing && R[OLD].cycle == 500 && R[OLD].buffer == 20000 && R[OLD].sets == 1 && !strcmp(says_notice(), "Using ETA's default settings: 20 ms, 0.5 ms"));

    begin("the defaults don't help either: tried once, then the user's settings again", "");
    settings(2000); R[OLD].how = NEVER; music = true; run(60); assert(R[OLD].buffer == 50000 && R[OLD].sets == 2 && cycle_now() == 2000 && strstr(says_notice(), "yours are back"));

    begin("it takes the stream but its DAC never starts: the same", "");
    settings(2000); R[OLD].how = SILENT_DAC; music = true; run(60); assert(R[OLD].buffer == 50000 && R[OLD].sets == 2 && cycle_now() == 2000);

    begin("it plays from another sender: settings left alone, and said why", "");
    settings(2000); R[OLD].how = PLAYS_ANOTHER; music = true; run(60); assert(!R[OLD].sets && cycle_now() == 2000 && says_error("another sender"));

    begin("from the cable to Wi-Fi and back: Everyday's sizes follow, before the music plays", "");
    R[OLD].buffer = 20000; rx_says(OLD, ETA_T_CAPS); music = true; run(5); assert(R[OLD].playing && !R[OLD].sets);
    music = false; run(12); hop(OLD, true); music = true; run(20);
    assert(R[OLD].playing && R[OLD].buffer == 200000 && R[OLD].cycle == 4000 && cycle_now() == 4000 && R[OLD].sets == 2);
    music = false; run(12); hop(OLD, false); music = true; run(20);
    assert(R[OLD].playing && R[OLD].buffer == 20000 && R[OLD].cycle == 500 && R[OLD].sets == 4);
    puts("     sizes the user chose stay, on Wi-Fi too");
    music = false; run(12); settings(1000); R[OLD].buffer = 500000; rx_says(OLD, ETA_T_CAPS); hop(OLD, true); music = true; run(20);
    assert(R[OLD].playing && R[OLD].buffer == 500000 && R[OLD].cycle == 1000 && R[OLD].sets == 4);
    int was = -1; uint32_t cy = 4000, bu = 200000;
    assert(!path_step(&was, false, &cy, &bu, 1000) && was == 0 && cy == 4000);   /* chosen by hand before this rule, on the cable */
    was = -1; cy = 4000; bu = 50000;
    assert(path_step(&was, true, &cy, &bu, 1000) && cy == 4000 && bu == 200000);   /* a new receiver, the sender was on Wi-Fi already */
    was = -1; cy = 500; bu = 50000;
    assert(path_step(&was, true, &cy, &bu, 1000) && was == 1 && cy == 4000 && bu == 200000 && !path_step(&was, true, &cy, &bu, 1000));

    begin("no DAC: settings left alone, and said why", "");
    settings(2000); off(OLD); R[OLD].how = NO_DAC; run(2); R[OLD].on = true; music = true; run(30); assert(!R[OLD].sets && !R[OLD].opens && cycle_now() == 2000 && says_error("no DAC"));
}
