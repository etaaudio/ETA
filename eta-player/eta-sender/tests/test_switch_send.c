/* linux/eta-send/main.c itself (Linux, Windows and BAE Sender), SPEC 11.5: a new receiver in the place of one that
 * is gone. sh tests/run.sh, on Linux or a Mac. */
#ifdef __linux__
#define _GNU_SOURCE
#define main eta_send_main
#include "../linux/eta-send/main.c"
#else
#include "host_stub.c"
void host_name(char *o, size_t n) { snprintf(o, n, "test"); }
static bool music_plays(void);
bool host_heard(void) { return music_plays(); }
#endif
#undef main
#include "switch_rig.h"
static bool quiet;   /* what plays `music` goes on, and is silent */
static uint64_t got;   /* frames read of it */
#ifndef __linux__
static bool music_plays(void) { return music && !quiet; }
#endif
static char pending[600];   /* what an app asked with `group` */

int net_raw_open(net_tx *n, const char *i) { (void)i; n->mtu = n->max_packet = 1500; return 0; }
int net_raw_send(net_tx *n, const uint8_t d[6], const void *b, size_t len) { (void)n; (void)len; rig_send(0, d, b); return 0; }
int net_raw_recv(net_tx *n, uint8_t *b, size_t c, uint8_t m[6]) { (void)n; (void)b; (void)c; (void)m; return 0; }
int net_udp_open(net_tx *n, const char *i) { (void)n; (void)i; return -1; }
int net_udp_send(net_tx *n, const net_addr *d, const void *b, size_t len) { static const uint8_t all[6] = { 0xff }; return net_raw_send(n, d->ip6[0] ? all : d->mac, b, len); }
int net_udp_recv(net_tx *n, uint8_t *b, size_t c, net_addr *a) { (void)n; (void)b; (void)c; (void)a; return 0; }
bool net_wifi(const char *i) { return i && !strncmp(i, "wlan", 4); }
void net_udp_close(net_tx *n) { n->fd = -1; }
int net_list(net_if *o, int cap) { (void)o; (void)cap; return 0; }
int drv_open(void) { return 0; }
static uint32_t device_rate = 48000;   /* 0: nothing has played to it yet */
drv_format drv_get_format(void) { return (drv_format){ .rate = device_rate, .phys = ETA_PHYS_S16, .known = device_rate, .running = music }; }
eta_shape *drv_shape;
void drv_read(eta_format w, uint8_t *o, uint32_t f, uint32_t owed) { (void)owed; got += f; memset(o, music && !quiet, (size_t)f * eta_bytes_per_frame(w)); }
void drv_set_ppb(int64_t p) { (void)p; }
drv_stats drv_get_stats(void) { return (drv_stats){ 0 }; }
volatile bool eta_dec_queue = true;
void player_init(void) {}
static bool song;   /* the file player has one going */
static uint32_t song_rate = 48000, song_next;   /* song_next: the one after it, 0 = none */
bool player_want(eta_phys *p, uint32_t *r) { *p = ETA_PHYS_S16; *r = song_rate; return song; }
void player_dop(void) {}
bool player_pcm(eta_phys p, uint32_t r, bool d) { (void)p; (void)r; (void)d; return false; }
uint32_t player_lossy(void) { return 0; }
void player_up(uint32_t r, uint32_t t, bool d) { (void)r; (void)t; (void)d; }
bool player_dsd_anew(void) { return false; }
void player_dsd_changed(void) {}
static int skipped;
void player_unplayable(const char *w) { (void)w; skipped++; song = song_next; song_rate = song_next ? song_next : 48000; song_next = 0; }
uint32_t player_read(uint8_t *o, uint32_t f) { (void)o; (void)f; return 0; }
void player_json(char *o, size_t n) { snprintf(o, n, "null"); }
bool player_take_started(void) { return false; }
static bool pressed;   /* the user pressed play */
bool player_take_pressed(void) { bool p = pressed; pressed = false; return p; }
void player_songs_begin(eta_phys p, uint32_t r) { (void)p; (void)r; }
void player_songs_heard(uint64_t f, bool u) { (void)f; (void)u; }
bool player_songs_stop(void) { return false; }
bool player_songs_jump(void) { return false; }
void player_songs_over(uint64_t f) { (void)f; }
static char shown_status[16384], shown_peers[8192];
const char *status_default_path(void) { return ""; }
int status_start(const char *p) { (void)p; return 0; }
void status_publish(const char *a, const char *b, const char *i) { (void)i; snprintf(shown_status, sizeof shown_status, "%s", a); snprintf(shown_peers, sizeof shown_peers, "%s", b); }
static bool unpair_asked;
bool status_take_unpair(void) { bool u = unpair_asked; unpair_asked = false; return u; }
static uint32_t cycle_asked;
static bool while_opening(void);   /* `cycle` comes just then */
uint32_t status_take_cycle(void) { uint32_t v = cycle_asked; if (!while_opening()) return 0; cycle_asked = 0; return v; }
int status_take_dsd(void) { return -1; }
bool status_take_feed(char *o, size_t n) { (void)o; (void)n; return false; }
int status_take_dither(void) { return -1; }
int status_take_ahead(void) { return -1; }
bool status_take_interface(char *o, size_t n) { (void)o; (void)n; return false; }
void status_interface(const char *m, const char *n) { (void)m; (void)n; }
uint32_t status_take_rx_buffer(void) { return 0; }
int status_take_rx_block(void) { return -1; }
static int mode_asked = -1;
int status_take_mode(void) { int v = mode_asked; mode_asked = -1; return v; }
static int as_asked = -1;
int status_take_autoswitch(void) { int v = as_asked; as_asked = -1; return v; }
bool status_take_rx_pair(char o[2 * ETA_DEVID_LEN + 1]) { (void)o; return false; }
bool status_take_rx_output(char *o, size_t n) { (void)o; (void)n; return false; }
bool status_take_group(char *o, size_t n) { bool any = pending[0]; if (any) snprintf(o, n, "%s", pending); pending[0] = 0; return any; }
static char dir[] = "/tmp/eta-switch-XXXXXX";
const char *host_state_dir(void);
const char *host_state_dir(void) { static char d[64]; snprintf(d, sizeof d, "%s/eta", dir); return d; }

static void deliver(int ifi, const uint8_t *b, int len, const uint8_t mac[6])
{
    (void)ifi;
    net_addr a = { .kind = NET_RAW };
    memcpy(a.mac, mac, 6);
    on_packet(b, len, &a, T);
}
static void tick_sender(void) { if (s.streaming && music && !quiet) heard(T); timers(T); lead_ns = s.lead * 1e9 / 48000; }   /* send_cycle hears the music */
static const char *playing_to(void) { for (int i = 0; i < ng; i++) if (answers(&g[i])) return g[i].rx_name; return ""; }
static bool says_error(const char *part) { return strstr(g[0].last_error, part); }
static void choose(const char *list) { snprintf(pending, sizeof pending, "%s", list); }
static int chosen(void) { return ng; }
static const char *peers_text(void) { return shown_peers; }
static known_rx *known(void) { return &s.known; }
static const char *known_file(void) { return state_path("known"); }
static const char *taken_out_file(void) { return state_path("taken_out"); }
static void wifi_checks(void)
{
    assert(s.level_us == GROUP_WIFI_US && s.lead == (200 - 50) * 48 && strstr(says_notice(), "Kitchen joined; the buffer is 200 ms"));
    puts("     it leaves: the buffer stays until the next song");
    choose(BETA); run(10); assert(s.level_us == GROUP_WIFI_US && R[OLD].opens == 1);
    music = false; run(12); music = true; run(8); assert(s.level_us == 50000 && !s.lead && R[OLD].playing);
    puts("     a group with it starts at the larger buffer");
    choose(BETA "," KITCHEN); run(10); music = false; run(12); music = true; run(10); assert(R[D].playing && R[OLD].playing && s.lead == 200 * 48 && s.level_us == GROUP_WIFI_US);
}
static uint32_t cycle_now(void) { return cfg.cycle_us; }
static void settings(uint32_t us) { cfg.cycle_us = us; }
static const char *field(const char *key)
{
    static char n[2][96];
    static int k;
    char *o = n[k ^= 1];
    o[0] = 0;
    const char *p = strstr(shown_status, key);
    if (p) sscanf(p + strlen(key), "%95[^\"]", o);
    return o;
}
static void autoswitch(bool on) { as_asked = on; }
static bool autoswitch_kept(bool on)
{
    char v[8] = "on";   /* no file: the default */
    FILE *f = fopen(state_path("auto_switch"), "r");
    if (f) { if (fscanf(f, "%7s", v) != 1) v[0] = 0; fclose(f); }
    return strstr(shown_status, on ? "\"auto_switch\":true" : "\"auto_switch\":false") && !strcmp(v, on ? "on" : "off");
}
static const char *says_switched(void) { return field("\"switched_from\":\""); }
static const char *says_notice(void) { return field("\"notice\":\""); }
static void set_wifi(bool on) { s.wifi = on; }
static void hop(int i, bool wifi) { (void)i; s.wifi = wifi; }
static void start(const char *chosen)
{
    memset(&s, 0, sizeof s);
    memset(g, 0, sizeof g);
    ng = 1;
    cfg.cycle_us = 500;
    cfg.fmt = ETA_FMT_S16_LE;
    cfg.rate = 48000;
    s.bpf = 4;
    s.next_gen = 100;
    s.leader = -1;
    s.epoch = 7;
    s.net.kind = NET_RAW;
    s.net.mtu = s.net.max_packet = 1500;
    set_group(chosen, T);
}

static const char *saved_group(void)
{
    static char v[200];
    v[0] = 0;
    FILE *f = fopen(state_path("group"), "r");
    if (f) { if (!fgets(v, sizeof v, f)) v[0] = 0; fclose(f); }
    v[strcspn(v, "\n")] = 0;
    return v;
}
static void forget(void) { remove(state_path("known")); remove(state_path("taken_out")); remove(state_path("group")); }

/* ---- SPEC 9.1: a format the CAPS list, and the DAC doesn't open with ---- */
static void refusals(void)
{
    begin("its DAC refuses what the computer plays: we run on, and don't ask for it again", "");
    R[OLD].wont = 48000; music = true; run(20); assert(!R[OLD].playing && R[OLD].opens == 1 && says_error("refused S16_LE at 48000 Hz"));
    puts("     the computer plays at another rate: it plays; back at the refused one: silent, not asked");
    device_rate = 44100; run(3); assert(R[OLD].playing && R[OLD].rate == 44100 && R[OLD].opens == 2);
    music = false; run(12); device_rate = 48000; R[OLD].wont = 0; run(1); music = true; run(3); assert(R[OLD].playing && R[OLD].rate == 48000);   /* a CAPS came meanwhile */
    begin("the same, and only its next CAPS makes us ask again", "");
    R[OLD].wont = 48000; music = true; run(20); R[OLD].wont = 0; run(20); assert(R[OLD].opens == 1); rx_says(OLD, ETA_T_CAPS); run(3); assert(R[OLD].playing && R[OLD].opens == 2);

    begin("it refuses one format and takes another at that rate: that one plays, without a break", "");
    R[OLD].wide = 1; R[OLD].wont = 48000; rx_says(OLD, ETA_T_CAPS); music = true; run(40);
    assert(R[OLD].playing && R[OLD].fmt == ETA_FMT_S32_LE && R[OLD].opens == 2);
    begin("it refuses both: a song is skipped, the next one plays", "");
    R[OLD].wide = 2; R[OLD].wont = 48000; rx_says(OLD, ETA_T_CAPS); skipped = 0; song = true; song_next = 44100; run(4); assert(skipped == 1 && R[OLD].playing && R[OLD].rate == 44100);
    song = false; run(1); song_rate = 48000;

    begin("its DAC is changed for one without this rate while it plays: we run on, and play once the rate is one it takes", "");
    music = true; run(3); assert(R[OLD].playing); R[OLD].only = 44100; R[OLD].playing = false; rx_says(OLD, ETA_T_CAPS); run(10); assert(!s.streaming && s.fmt_wait);
    device_rate = 44100; run(3); assert(R[OLD].playing && R[OLD].rate == 44100); device_rate = 48000;

    begin("a song in a format it refuses is skipped: the next one plays", "");
    R[OLD].wont = 48000; skipped = 0; song = true; song_next = 44100; run(10); assert(skipped == 1 && R[OLD].playing && R[OLD].rate == 44100 && R[OLD].opens == 2);
    song = false; run(1); song_rate = 48000;
    cfg.player_only = true; cfg.driver = false;
    begin("the player alone (--player), and its only song: skipped too, and we run on", "");
    R[OLD].wont = 48000; song = true; run(10); assert(!song && !R[OLD].playing && R[OLD].opens == 1 && says_error("refused"));
    song = true; song_rate = 44100; run(3); assert(R[OLD].playing);
    song = false; run(1); song_rate = 48000; cfg.player_only = false; cfg.driver = true;

    begin("a group whose receivers all refuse a song's format: the next one they take plays", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); R[OLD].wont = R[D].wont = 48000; skipped = 0; song = true; song_next = 44100; run(10);
    assert(skipped == 1 && R[OLD].playing && R[D].playing && R[OLD].opens == 2 && R[D].opens == 2);
    song = false; run(1); song_rate = 48000;
    puts("     what the computer plays, too, once it is at another rate");
    music = true; run(10); assert(!R[OLD].playing && !R[D].playing); device_rate = 44100; run(3); assert(R[OLD].playing && R[D].playing); device_rate = 48000;

    begin("a group, and one refuses the song: the other plays it; the one isn't asked again before its next CAPS", "");
    autoswitch(false); R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); R[D].wont = 48000; song = true; run(20); assert(R[OLD].playing && !R[D].playing && R[OLD].opens == 1 && R[D].opens == 1);
    song = false; run(1); song = true; run(5); assert(R[OLD].playing && R[OLD].opens == 2 && R[D].opens == 1);
    song = false; run(1); autoswitch(true); run(1);

    begin("it says NO_DAC to an OPEN: asked again once its CAPS list formats, not before", "");
    R[OLD].wont = 48000; R[OLD].lost_dac = true; song = true; run(20); assert(song && R[OLD].opens == 1); R[OLD].wont = 0; rx_says(OLD, ETA_T_CAPS); run(3); assert(R[OLD].playing);
    song = false; run(1);
}

/* ---- SPEC 11: who has the receiver ---- */
static void taken(void)
{
    for (int k = 0; k < 3; k++) {
        static const double away[] = { 0.4, 1, 3 };
        begin(k == 0 ? "the network is out for 0.4 s, and another sender takes our receiver meanwhile: it keeps it" : k == 1 ? "for 1 s" : "for 3 s", "");
        music = true; run(5); assert(R[OLD].playing); off(OLD); run(away[k]); R[OLD].on = R[OLD].other = true; run(20);
        assert(R[OLD].other && !R[OLD].taken && !s.streaming && says_error("another sender"));
        R[OLD].other = false; run(3); assert(R[OLD].playing);
        music = false; run(12); R[OLD].other = true; run(3); music = true; run(5); assert(R[OLD].playing && R[OLD].taken == 1);   /* new music here takes it (SPEC 1.7) */
    }
    begin("the same outage, and nobody takes it: our music goes on by itself", "");
    music = true; run(5); off(OLD); run(3); R[OLD].on = true; run(3); assert(R[OLD].playing && R[OLD].opens == 2);

    begin("another sender takes it, and the message that says so is lost: its STATUS says it too", "");
    music = true; run(5); R[OLD].playing = false; R[OLD].other = true; run(1);
    assert(!s.streaming && g[0].st == READY && says_error("another sender took over")); run(20); assert(R[OLD].other && !R[OLD].taken);
    puts("     it stops: ours plays");
    R[OLD].other = false; run(3); assert(R[OLD].playing);
    puts("     nothing plays here any more: that is said until the other one stops");
    R[OLD].playing = false; R[OLD].other = true; run(.5); music = false; run(20); assert(says_error("another sender took over")); R[OLD].other = false; run(2); assert(!g[0].last_error[0]);
    puts("     the same, and our music waited for a while");
    music = true; run(3); R[OLD].playing = false; R[OLD].other = true; run(5); assert(says_error("waiting")); music = false; run(20); assert(says_error("waiting"));
    R[OLD].other = false; run(2); assert(!g[0].last_error[0] && !strstr(shown_status, "last_error"));
    puts("     and in a group");
    autoswitch(false); R[D].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(5); assert(ng == 2 && R[D].playing); R[D].playing = false; R[D].other = true; run(.5); music = false; run(20);
    assert(strstr(g[1].last_error, "another sender")); R[D].other = false; run(2); assert(!g[1].last_error[0]); autoswitch(true); forget();

    begin("the same with one that joined by itself: it is let go, and the first plays on", "");
    music = true; run(5); R[D].on = true; run(10); assert(R[D].playing && ng == 2); R[D].playing = false; R[D].other = true; run(1); assert(ng == 1);
    run(30); assert(R[D].other && !R[D].taken && R[OLD].playing && R[OLD].opens == 1);

    begin("one that joined is the only one left, and another sender takes it: we wait for it", "");
    music = true; run(5); R[D].on = true; run(10); choose(KITCHEN); run(5); assert(ng == 1 && R[D].playing);
    R[D].playing = false; R[D].other = true; R[D].err = ETA_ERR_TAKEN_OVER; rx_says(D, ETA_T_ERROR); run(20); assert(ng == 1 && !strcmp(playing_to(), "Kitchen") && R[D].other && !R[D].taken);
    R[D].other = false; run(3); assert(R[D].playing);
    puts("     new music here takes it");
    music = false; run(12); R[D].other = true; run(3); music = true; run(5); assert(R[D].playing && R[D].taken == 1);
    forget();
}

/* ---- SPEC 11.8: what is left of one that joined by itself ---- */
static void joined(void)
{
    begin("a newcomer's first stream ends before it is in sync: the next one gives it 5 s again", "");
    R[D].off = 3000000; music = true; run(5); R[D].on = true;
    while (!R[D].playing) run(.1);
    run(1); music = false; run(12); assert(ng == 2); music = true;
    while (!R[D].playing) run(.1);
    run(4); assert(R[D].playing && ng == 2); run(3); assert(!R[D].playing && ng == 1);
    forget();

    begin("another computer has just stopped using one, and ours goes on over another network: it isn't taken for a minute still", "");
    forget(); music = true; run(5); R[D].on = R[D].busy = true; run(12); assert(ng == 1); R[D].busy = false; run(6);
    use_interface("test1", T); run(40); assert(R[OLD].playing && ng == 1 && !R[D].opens); run(30); assert(ng == 2 && R[D].playing);

    for (int gone = 0; gone < 2; gone++) {
        begin(gone ? "the same with that one in the group still" : "nobody chose a receiver, one had joined by itself and is off again; unpaired: the first that answers is ours", "");
        forget();
        music = true; run(5); R[D].on = true; run(20); assert(ng == 2 && R[D].playing);
        if (!gone) { off(D); run(80); assert(ng == 1); }   /* a minute later it has left the group */
        music = false; run(12); assert(!saved_group()[0]);
        off(OLD); off(D); R[C].on = true; unpair_asked = true; run(3); ON("Bedroom"); assert(ng == 1 && !saved_group()[0]);
        R[OLD].on = true; run(100); ON("Bedroom");
    }
    begin("the user chose the receiver by name: unpaired, it is still the one", "Beta-OS");
    music = true; run(5); R[D].on = true; run(20); assert(ng == 2); music = false; run(12);
    off(OLD); off(D); R[C].on = true; unpair_asked = true; run(20); ON(""); assert(ng == 1); off(C); R[OLD].on = true; run(3); ON("Beta-OS");
    forget();
}

/* ---- SPEC 11.7: the user's cycle, while ETA's defaults are tried ---- */
static void trial(void)
{
    for (int how = 0; how < 3; how++) {
        begin(how == 2 ? "when the user makes a group" : how ? "when the user chooses another" : "ETA's defaults are being tried when another receiver takes over: the user's cycle is back", "");
        settings(2000); R[OLD].how = NEVER; music = true;
        for (int k = 0; k < 300 && cycle_now() == 2000; k++) run(.1);
        assert(cycle_now() == 500);
        if (!how) { off(OLD); run(12); }
        R[D].on = true;
        if (how) { R[OLD].how = WORKS; run(2); choose(how == 1 ? KITCHEN : BETA "," KITCHEN); }
        run(20); assert(R[D].playing && R[D].cycle == 2000 && cycle_now() == 2000 && (how < 2 || (R[OLD].playing && R[OLD].cycle == 2000)));
        forget();
    }
}

/* ---- SPEC 8.3: the packet size, when no PROBE gets through ---- */
static void probes(void)
{
    static const struct { const char *what; int kind; uint32_t ours, theirs, most, size; } c[] = {
        { "three PROBEs are lost on UDP: what fits there, and the user's cycle", NET_UDP, 1452, 1452, 0, 1452 },
        { "larger packets on both sides, and not on the way: UDP's own headers count", NET_UDP, 8952, 8952, 0, 1452 },
        { "the same on raw Ethernet", NET_RAW, 8960, 8960, 0, 1500 },
        { "--max-packet is less", NET_RAW, 1500, 1500, 1300, 1300 } };
    for (int k = 0; k < 4; k++) {
        begin(c[k].what, "");
        s.net.kind = (uint8_t)c[k].kind; s.net.max_packet = c[k].ours; R[OLD].room = c[k].theirs; cfg.max_packet = c[k].most; rx_says(OLD, ETA_T_CAPS);
        settings(4000); R[OLD].deaf = 3; song = true; run(5); cfg.max_packet = 0;
        assert(R[OLD].playing && R[OLD].opens == 1 && R[OLD].size == c[k].size && R[OLD].cycle == 4000 && cycle_now() == 4000);
        song = false; run(1);
    }
}

/* ---- SPEC 9.1: a receiver from before revision 1.6 takes the 500 us cycle only ---- */
static bool shows_cycle(unsigned now, unsigned set) { char want[60]; snprintf(want, sizeof want, "\"cycle_us\":%u,\"cycle_setting_us\":%u,", now, set); return strstr(shown_status, want); }
static bool wait_open;
static bool while_opening(void) { return !wait_open || g[0].st == OPENING; }
static void set_to(uint32_t us) { cycle_asked = us; run(1); }
static void before_1_6(void)
{
    begin("one from before revision 1.6: it gets the 500 us cycle, and the setting stays", "");
    set_to(2000); R[OLD].old = true; music = true; run(5); assert(R[OLD].playing && R[OLD].cycle == 500 && R[OLD].opens == 2 && shows_cycle(500, 2000));
    music = false; run(12); music = true; run(5); assert(R[OLD].playing && R[OLD].opens == 3);   /* known by now */
    puts("     another takes its place: the user's cycle");
    off(OLD); run(20); R[NEW].on = true; run(6); ON("Lyte-OS"); assert(R[NEW].playing && R[NEW].cycle == 2000 && shows_cycle(2000, 2000));
    begin("it is updated and restarts: the user's cycle", "");
    set_to(2000); R[OLD].old = true; music = true; run(5); assert(R[OLD].cycle == 500);
    off(OLD); run(2); R[OLD].on = true; R[OLD].old = false; R[OLD].epoch = 0x55; run(6); assert(R[OLD].playing && R[OLD].cycle == 2000);
    begin("the user sets another cycle: asked for once", "");
    set_to(2000); R[OLD].old = true; music = true; run(5); int n = R[OLD].opens; set_to(1000); run(4); assert(R[OLD].playing && R[OLD].cycle == 500 && R[OLD].opens == n + 2 && shows_cycle(500, 1000));

    begin("in a group: all at 500 us, whoever answered first", "");
    set_to(2000); R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); R[D].old = true; music = true; run(5);
    assert(R[OLD].playing && R[D].playing && R[OLD].cycle == 500 && R[D].cycle == 500 && shows_cycle(500, 2000));
    puts("     it leaves: the stream goes on as it is, and the next one has the user's cycle");
    choose(BETA); n = R[OLD].opens; run(5); assert(ng == 1 && R[OLD].playing && R[OLD].opens == n && shows_cycle(500, 2000));
    music = false; run(12); music = true; run(5); assert(R[OLD].playing && R[OLD].cycle == 2000 && shows_cycle(2000, 2000));
    begin("it is on again while the group plays: it waits for the next stream, and says so", "");
    set_to(2000); autoswitch(false); R[D].old = true; choose(BETA "," KITCHEN); music = true; run(8); R[D].on = true; run(20);
    assert(R[OLD].playing && R[OLD].opens == 1 && R[OLD].cycle == 2000 && !R[D].playing && R[D].opens == 1 && strstr(shown_status, "\"last_error\":\"needs the 500 us cycle"));
    rx_says(D, ETA_T_CAPS); run(5); assert(R[D].opens == 1 && strstr(shown_status, "\"last_error\":\"needs the 500 us cycle"));
    music = false; run(12); music = true; run(5); assert(R[OLD].playing && R[D].playing && R[OLD].cycle == 500 && R[D].cycle == 500); autoswitch(true); run(1);
    begin("one that joins the music by itself changes nobody's cycle: it is off again", "");
    forget(); set_to(2000); music = true; run(5); R[D].old = R[D].on = true; run(20); assert(ng == 1 && !R[D].playing && R[D].opens < 3 && R[OLD].playing && R[OLD].opens == 1 && R[OLD].cycle == 2000);

    begin("the user sets another cycle while the receiver answers OPEN: opened again at that one", "");
    song = wait_open = true; set_to(2000); run(3); wait_open = false; assert(!cycle_asked && R[OLD].playing && R[OLD].opens == 2 && R[OLD].cycle == 2000 && cycle_now() == 2000);
    song = false; run(1); forget(); remove(state_path("cycle_us"));
}

/* ---- SPEC 8.1: OPEN_OK comes once the DAC is open ---- */
static void slow_dac(void)
{
    static const struct { const char *what; uint32_t ms; bool song; int opens; } c[] = {
        { "its DAC takes 0.3 s to open: the computer's sound plays, in one stream", 300, false, 2 },
        { "0.9 s", 900, false, 5 },
        { "0.9 s, and a song", 900, true, 5 } };
    for (int k = 0; k < 3; k++) {
        begin(c[k].what, "");
        R[OLD].slow = c[k].ms; song = c[k].song; music = !song;
        while (!R[OLD].opens) run(.1);
        uint64_t from = got, t0 = T;
        while (!s.streaming && T - t0 < 5 * SWITCH_SEC) run(.1);
        assert(s.streaming && T - t0 <= c[k].ms * 1000000ull && R[OLD].opens == c[k].opens);
        assert(song || got - from == (T - t0) * 48 / 1000000);   /* it starts with what plays now, not with what played meanwhile */
        run(20); assert(s.streaming && R[OLD].playing && R[OLD].opens == c[k].opens);
        song = false; run(1);
    }
    begin("the sound ends while it opens: closed again at once, and open for the next sound", "");
    R[OLD].slow = 900; music = true;
    while (!R[OLD].opens) run(.1);
    run(.3); quiet = true; run(1); assert(!s.streaming && !R[OLD].playing && R[OLD].opens == 5);
    run(20); assert(!R[OLD].playing && R[OLD].opens == 5); quiet = false; run(3); assert(s.streaming && R[OLD].playing && R[OLD].opens == 10);
    begin("in a group: it joins the others once it is open", "");
    R[D].on = true; R[D].slow = 900; run(2); choose(BETA "," KITCHEN); run(2); music = true; run(20);
    assert(R[OLD].playing && R[D].playing && R[OLD].opens == 1 && R[D].opens == 5 && g[0].st == STREAMING && g[1].st == STREAMING);
    forget();
}

/* ---- `last_error` in the status ---- */
static void errors(void)
{
    begin("a command is refused: the status says why, until the receiver has something to say", "");
    music = true; R[OLD].buffer = 5000; run(3); set_to(4000); assert(cycle_now() == 500 && !strcmp(field("\"last_error\":\""), "cycle: the 5 ms buffer needs half that or less"));
    R[OLD].playing = false; R[OLD].other = true; run(2); assert(strstr(field("\"last_error\":\""), "another sender"));
    set_to(4000); assert(strstr(field("\"last_error\":\""), "cycle: "));
    puts("     or until its next CAPS (docs/status-socket.md)");
    rx_says(OLD, ETA_T_CAPS); run(1); assert(!strstr(shown_status, "last_error\":\"cycle"));
    forget();
}

/* ---- SPEC 11.6: chosen by name, and never heard of ---- */
static void never_heard(void)
{
    begin("one chosen by name never answers: after a minute it is off, and listed as not answering", "");
    music = true; run(3); choose(BETA ",Attic,Cellar"); run(5); assert(ng == 3); run(70);
    assert(ng == 1 && R[OLD].playing && !strcmp(saved_group(), BETA) && shows_off("Attic") && shows_off("Cellar") && strstr(peers_text(), "\"id\":\"Attic\""));
    puts("     chosen again: no longer listed as off; it answers: a member");
    choose(BETA ",Attic"); run(1); assert(ng == 2 && !shows_off("Attic") && shows_off("Cellar"));
    run(70); assert(ng == 1 && shows_off("Attic")); R[D].name = "Attic"; autoswitch(false); R[D].on = true; run(8); assert(ng == 1 && !shows_off("Attic") && shows_off("Cellar") && strstr(peers_text(), "Attic"));
    choose(BETA ",Attic"); run(5); assert(ng == 2 && R[D].playing); autoswitch(true); run(1);
    forget();
}

int main(void)
{
    if (!freopen(LOG_TO, "w", stderr) || !mkdtemp(dir)) return 1;
    setenv("XDG_STATE_HOME", dir, 1);
    mkdir(host_state_dir(), 0700);
    cfg.iface = "test0";
    cfg.binding = NET_RAW;
    cfg.driver = true;
    cfg.fmt = ETA_FMT_S16_LE;
    cfg.rate = 48000;
    cases();

    begin("the receiver chosen by name: the choice moves too, for the next start", "Beta-OS");
    off(OLD); R[NEW].on = true; run(3); ON("Lyte-OS");
    char v[80] = "";
    FILE *f = fopen(state_path("group"), "r");
    assert(f && fgets(v, sizeof v, f) && !strncmp(v, "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1", 32) && !strncmp(g[0].sel, v, 32));
    fclose(f);
    remove(state_path("group"));

    begin("the music's rate changes while the receiver answers OPEN: opened again at the new one", "");
    music = true;
    for (int k = 0; k < 30 && !R[OLD].opens; k++) run(.1);
    assert(R[OLD].opens == 1 && R[OLD].rate == 48000 && !s.streaming);
    device_rate = 44100;
    run(1); assert(s.streaming && cfg.rate == 44100 && R[OLD].rate == 44100 && R[OLD].opens == 2);
    device_rate = 48000;

    begin("the music goes on at a rate the DAC doesn't take: the stream ends at once, and is back with one it takes", "");
    music = true; run(3); assert(R[OLD].playing && cfg.rate == 48000);
    device_rate = 384000;
#ifndef ETA_SEND_HOST
    uint8_t b[8];
    device_read(b, 1, 0); assert(b[0]);
    device_format(); device_read(b, 1, 0); assert(!b[0]);   /* never at the old rate */
#endif
    run(1); assert(!s.streaming && s.fmt_wait && !R[OLD].playing);
    run(5); assert(!s.streaming && strstr(shown_status, "\"bit_perfect\":false"));
    device_rate = 44100; run(3); assert(R[OLD].playing && R[OLD].rate == 44100 && !s.fmt_wait && strstr(shown_status, "\"bit_perfect\":true"));
    device_rate = 48000; run(1); assert(R[OLD].playing && R[OLD].rate == 48000);

    begin("nothing has played to the device yet: a song plays, and then what the computer plays", "");
    device_rate = 0; rx_says(OLD, ETA_T_CAPS); run(1); assert(!strstr(shown_status, "last_error") && strstr(shown_status, "\"device_format\":\"?\""));
    song = true; song_rate = 44100; run(3); assert(R[OLD].playing && R[OLD].rate == 44100); song = false; song_rate = 48000; run(3); assert(!R[OLD].playing);
    music = true; device_rate = 44100; run(3); assert(R[OLD].playing && R[OLD].rate == 44100 && R[OLD].opens == 2); device_rate = 48000;

    begin("standby: a song that was going stays silent; pressing play ends it", "");
    song = true; run(3); assert(s.playing && R[OLD].playing);
    mode_asked = MODE_STANDBY; run(3); assert(s.mode == MODE_STANDBY && !R[OLD].playing);
    song = false; run(1); song = true; run(3); assert(s.mode == MODE_STANDBY && !R[OLD].playing);   /* it had only to be loaded, or the user moved in it */
#ifdef ETA_SEND_HOST
    mode_asked = MODE_NORMAL;   /* no file player there, so no play to press: the user ends it */
#else
    pressed = true;
#endif
    run(3); assert(s.mode == MODE_NORMAL && R[OLD].playing);
    song = false; run(1); remove(state_path("sender_mode"));

    for (int gone = 0; gone < 2; gone++) {
        begin(gone ? "the receiver is gone, and the song is stopped: the same" : "a song is stopped in standby: the status goes by what the computer plays", "");
        autoswitch(false); song = true; song_rate = 44100; run(3); assert(R[OLD].playing && strstr(shown_status, "\"source\":\"ETA player\""));
        if (gone) off(OLD); else mode_asked = MODE_STANDBY;
        run(3); song = false; run(1);
        assert(!strstr(shown_status, "ETA player") && strstr(shown_status, "\"io_running\":false") && strstr(shown_status, "\"rate\":48000"));
        mode_asked = MODE_NORMAL; autoswitch(true); run(1); music = true; R[OLD].on = true; run(5); assert(R[OLD].playing && R[OLD].rate == 48000);
        song_rate = 48000; remove(state_path("sender_mode"));
    }

    refusals();
    taken();
    joined();
    trial();
    never_heard();
    errors();
    slow_dac();
    probes();
    before_1_6();

    begin("--receivers: never", "");
    cfg.receivers = "Beta-OS"; set_group("Beta-OS", T); run(3);
    off(OLD); run(5); R[NEW].on = true; run(300); ON("");
    remove(state_path("cycle_us"));
    remove(state_path("group"));
    remove(state_path("known"));
    remove(state_path("auto_switch"));
    remove(state_path("taken_out"));
    rmdir(host_state_dir());
    rmdir(dir);
    printf("ok   eta-send: a new receiver in the place of one that is gone\n");
}
