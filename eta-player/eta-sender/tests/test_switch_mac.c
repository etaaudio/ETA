/* etad's control.c itself, SPEC 11.5: a new receiver in the place of one that is gone. make -C mac test-etad */
#include <dirent.h>
#define etad_now_ns pretend_now_ns
#include "../mac/Daemon/control.c"
#include "switch_rig.h"
uint64_t pretend_now_ns(void) { return T; }
etad_t W;
_Atomic int sender_pace;
const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static eta_shm *shm;
static bpf_if ifs[2] = { { .fd = 1, .name = "en3", .mtu = 1500, .ufd = -1 }, { .fd = 2, .name = "en0", .wifi = true, .mtu = 1500, .ufd = -1 } };
static disc_rec none[DISC_MAX];
static char dir[] = "/tmp/switch-XXXXXX";
#define BEDROOM "c1c1c1c1c1c1c1c1c1c1c1c1c1c1c1c1"
static bool only_ours[2];   /* what each interface's filter lets in */
int bpf_set_peer(bpf_if *t, const uint8_t m[6]) { only_ours[t - ifs] = m; return 0; }
static uint32_t mtu = 1500;
static bool udp;   /* the receivers answer over UDP: etad knows them by another address (udp_key) */
int bpf_send(bpf_if *t, const uint8_t dst[6], const void *b, size_t n) { (void)n; uint8_t to[6]; memcpy(to, dst, 6); if (to[0] == 3) to[0] = 2; rig_send((int)(t - ifs), to, b); return 0; }
int bpf_recv(bpf_if *t, uint8_t *b, size_t n, uint8_t s[6]) { (void)t; (void)b; (void)n; (void)s; return 0; }
int iface_scan(iface_info *o, int max)
{
    (void)max;
    for (int i = 0; i < 2; i++) { o[i] = (iface_info){ .wifi = ifs[i].wifi, .link = true, .mtu = mtu }; strcpy(o[i].name, ifs[i].name); }
    return 2;
}
void iface_refresh(const char *name, bool *link, uint32_t *m) { (void)name; *link = true; *m = mtu; }
int dnssd_start(dispatch_queue_t x) { (void)x; return 0; }
const disc_rec *dnssd_table(void) { return none; }
bool eui64_mac(const struct in6_addr *a, uint8_t m[6]) { (void)a; (void)m; return false; }
static bool silent;   /* the sender was told to send silence */
void stream_publish(const stream_params *p) { silent = p->hold; atomic_store(&W.started_epoch, p->epoch); lead_ns = p->rate ? p->lead * 1e9 / p->rate : 0; }
volatile bool eta_dec_queue = true;
bool play_active(void) { return music; }
bool play_ready(void) { return music; }
bool play_paused(void) { return false; }
bool play_whole(void) { return false; }
void play_again(void) {}
void play_stop(void) {}
static int pauses;   /* times the player was told to pause */
void play_pause(void) { pauses++; }
void play_info(play_status *o) { memset(o, 0, sizeof *o); }

static void deliver(int ifi, const uint8_t *b, int len, const uint8_t mac[6]) { uint8_t from[6]; memcpy(from, mac, 6); from[0] |= udp; on_packet(ifi, b, len, from, T); }
static void tick_sender(void) { tick(); }
static const char *playing_to(void) { for (int i = 0; i < ng; i++) if (answers(i) && !g[i].off) return i ? g[i].rx_name : c.rx_name; return ""; }
static const char *says_notice(void) { return c.notice[0] && T - c.notice_at < SWITCH_SHOWN ? c.notice : ""; }
static bool says_error(const char *part) { return strstr(c.last_error, part); }
static void choose(const char *list) { const char *err; assert(!control_set_group(list, &err)); }
static int chosen(void) { int n = 0; for (int i = 0; i < ng; i++) n += !g[i].off; return n; }
static const char *peers_text(void) { static char *p; free(p); return p = control_peers_json(); }
static known_rx *known(void) { return &c.known; }
static const char *known_file(void) { static char p[512]; path(p, sizeof p, "known"); return p; }
static const char *taken_out_file(void) { static char p[512]; path(p, sizeof p, "taken_out"); return p; }
static void wifi_checks(void)
{
    assert(grp.level_us == GROUP_WIFI_US && c.sp.lead == (200 - 50) * 48 && shm->buffer_ms == 200 && strstr(says_notice(), "Kitchen joined; the buffer is 200 ms"));
    puts("     it leaves: the buffer stays until the next song");
    choose(BETA); run(10); assert(grp.level_us == GROUP_WIFI_US && R[OLD].opens == 1);
    music = false; run(12); music = true; run(8); assert(c.buffer_us == 50000 && grp.level_us == 50000 && !c.sp.lead && R[OLD].playing);
    puts("     a group with it starts at the larger buffer");
    choose(BETA "," KITCHEN); run(10); music = false; run(12); music = true; run(10); assert(R[D].playing && R[OLD].playing && c.sp.lead == 200 * 48 && grp.level_us == GROUP_WIFI_US);
}
static uint32_t cycle_now(void) { return c.cycle_us; }
static void settings(uint32_t us) { c.cycle_us = us; }
static void autoswitch(bool on) { const char *err; assert(control_set_autoswitch("maybe", &err) && !control_set_autoswitch(on ? "on" : "off", &err)); }
static bool autoswitch_kept(bool on)
{
    char p[512], v[8] = "on";   /* no file: the default */
    path(p, sizeof p, "auto_switch");
    if (eta_state_load(p, v, sizeof v - 1) < 0) strcpy(v, "on");
    char *j = control_status_json();
    bool shown = j && strstr(j, on ? "\"auto_switch\":true" : "\"auto_switch\":false");
    free(j);
    return shown && !strncmp(v, on ? "on" : "off", on ? 2 : 3);
}
static const char *says_switched(void) { return c.switched_from[0] && T - c.switched_at < SWITCH_SHOWN ? c.switched_from : ""; }
static void set_wifi(bool on) { for (int i = 0; on && i < 4; i++) if (i != OLD) R[i].ifi = 1; }
/* Steps until x, 20 s at most */
#define WAIT(x) do { uint64_t t0_ = T; while (!(x) && T - t0_ < 20 * SWITCH_SEC) run(.1); assert(x); } while (0)
static void takes_over(int i) { R[i].playing = false; R[i].other = true; R[i].err = ETA_ERR_TAKEN_OVER; rx_says(i, ETA_T_ERROR); }
/* Another sender has receiver i, and only its report says so */
static void reports_other(int i) { R[i].playing = false; R[i].other = true; rx_says(i, ETA_T_STATUS); }
static bool saved_choice(const char *want)
{
    char p[512], v[80] = "";
    path(p, sizeof p, "group");
    eta_state_load(p, v, sizeof v - 1);
    v[strcspn(v, "\n")] = 0;
    return !strcmp(v, want);
}
static void hop(int i, bool wifi)
{
    R[i].ifi = wifi;
    strlcpy(c.pr.ifname, ifs[wifi].name, sizeof c.pr.ifname);
    c.pinned = -1;
    go(DISCOVERING);
    run(8);
}
static void start(const char *chosen)
{
    memset(&c, 0, sizeof c);
    memset(g, 0, sizeof g);
    ng = 1;
    c.pinned = -1;
    c.mode_auto = true;
    c.state_dir = dir;
    c.ifs = ifs;
    c.nifs = 2;
    c.cycle_us = 500;
    memset(&grp, 0, sizeof grp);
    grp.leader = -1;
    eta_clock_init(&c.clk, 48000, 0, 0);
    if (chosen[0]) { char sel[MAX_MEMBERS][65] = { { 0 } }; strlcpy(sel[0], chosen, 65); save_group(chosen); apply_group(sel, 1, T); }
}

int main(void)
{
    freopen(LOG_TO, "w", stderr);
    assert(mkdtemp(dir));
    W.shm = shm = calloc(1, sizeof *shm);
    shm->ring_bytes = ETA_SHM_RING_BYTES;
    shm->phys = ETA_SHM_PHYS_S16;
    shm->rate = 48000;
    shm->bytes_per_frame = 4;
    q = dispatch_queue_create("test", DISPATCH_QUEUE_SERIAL);
    cases();

    /* ---- SPEC 11.8, for the first receiver too ---- */
    const char *e;
    begin("the first of a group is off for over a minute and joins again by itself: never taken from another computer either", "");
    music = true; run(8); R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); off(OLD); run(70); assert(chosen() == 1); R[OLD].on = true; run(20);
    assert(R[OLD].playing && R[D].playing && R[D].opens == 1);
    music = false; run(12); R[OLD].other = true; music = true; run(20); assert(R[OLD].other && !R[OLD].taken && R[D].playing);
    puts("     nor asked for again until a minute after that one stopped");
    { int n = R[OLD].opens; run(60); assert(R[OLD].opens == n && chosen() == 1); R[OLD].other = false; run(50); assert(!R[OLD].playing); run(20); assert(R[OLD].playing); }
    puts("     the other computer takes it back while it plays: it leaves");
    takes_over(OLD); { int n = R[OLD].opens; run(100); assert(R[OLD].other && !R[OLD].taken && R[OLD].opens == n && chosen() == 1 && R[D].playing && R[D].opens == 2); }
    puts("     after a pause its place is still not one of the user's choice");
    R[OLD].other = false; run(70); assert(R[OLD].playing); R[C].on = true; run(10); assert(chosen() == 3); off(C); run(70); assert(chosen() == 2);
    music = false; run(12); assert(ng == 2 && g[0].aut); R[OLD].other = true; music = true; run(20); assert(R[OLD].other && !R[OLD].taken && R[D].playing);

    begin("another computer takes it and the message about it gets lost: its reports tell, and it isn't taken back", "");
    music = true; WAIT(c.st == STREAMING); reports_other(OLD); assert(c.st == STREAMING);   /* from just before our stream */
    R[OLD].playing = true; R[OLD].other = false; run(5); reports_other(OLD); assert(c.st == READY && says_error("took over receiver"));
    run(20); assert(R[OLD].other && !R[OLD].taken); R[OLD].other = false; run(5); assert(R[OLD].playing);
    puts("     the same with one of a group, and with one that joined by itself: that one is let go");
    autoswitch(false); R[D].on = true; run(2); choose(BETA "," KITCHEN); run(5); autoswitch(true); assert(!g[1].aut); reports_other(D);
    assert(g[1].st == READY && strstr(g[1].last_error, "took over") && chosen() == 2 && R[OLD].playing); run(20); assert(R[D].other && !R[D].taken && chosen() == 2);
    R[D].other = false; run(5); assert(R[D].playing); R[C].on = true; run(15); assert(R[C].playing); reports_other(C); assert(chosen() == 2);
    { int n = R[C].opens; run(30); assert(R[C].opens == n && !R[C].taken && R[D].playing && R[OLD].playing); }

    /* ---- SPEC 9.1: a format it lists, and its DAC doesn't open with ---- */
    autoswitch(false);   /* no CAPS every 5 s */
    begin("its DAC refuses one format and takes another at that rate: that one plays", "");
    R[OLD].wide = 1; R[OLD].wont = 48000; rx_says(OLD, ETA_T_CAPS); music = true; run(20); assert(R[OLD].playing && R[OLD].fmt == ETA_FMT_S32_LE && R[OLD].opens == 2);
    begin("it takes no other: that is said, and only its next CAPS makes us ask again", "");
    R[OLD].wont = 48000; music = true; run(20); R[OLD].wont = 0; run(20); assert(R[OLD].opens == 1 && says_error("refused the format"));
    rx_says(OLD, ETA_T_CAPS); run(3); assert(R[OLD].playing && R[OLD].opens == 2 && !says_error("refused"));
    for (int i = OLD; i <= D; i += D - OLD) {
        begin(i == D ? "a group, and the second one refuses the format: the other plays on" : "a group, and its first receiver refuses the format: it sits this stream out", "");
        R[D].on = true; run(2); choose(BETA "," KITCHEN); run(3); R[i].wont = 48000; music = true; run(20); assert(R[i].opens == 1 && !R[i].playing && R[OLD + D - i].playing);
        R[i].wont = 0; rx_says(i, ETA_T_CAPS); run(3); assert(R[OLD].playing && R[D].playing);
    }
    autoswitch(true);

    begin("the music pauses before a newcomer is in sync: it plays along afterwards", "");
    music = true; run(5); R[D].on = true; R[D].off = 3000000; WAIT(R[D].playing); run(1); music = false; run(12);
    R[D].off = 0; R[D].knows = false; music = true; WAIT(R[D].playing); run(.1); R[D].knows = true; run(20); assert(R[D].playing && R[OLD].playing && chosen() == 2);   /* its first report comes a moment after the stream began */

    begin("two that can't play this rate: said once for each", "");
    R[C].only = R[D].only = 44100; R[C].on = R[D].on = true; music = true;
    run(15); SAYS("can't play 48 kHz"); { uint64_t at = c.notice_at; run(60); assert(!R[C].opens && !R[D].opens && c.notice_at == at); }

    begin("a new receiver is put in a group before it has played 5 s by itself: a third still joins", "");
    R[D].on = true; run(2); assert(c.trial.st == TRY_WATCH); choose(BETA "," KITCHEN); music = true; run(10); assert(R[D].playing && R[OLD].playing);
    R[C].on = true; run(20); assert(R[C].playing && chosen() == 3 && R[OLD].opens == 1);

    begin("nobody was chosen, and another joined by itself; it goes, then unpaired: whoever answers first", "");
    R[D].on = true; music = true; run(20); assert(R[D].playing); off(D); run(70); music = false; run(12); assert(ng == 1 && c.pr.paired && saved_choice(""));
    assert(!control_pair_reset()); off(OLD); R[C].on = true; run(3); ON("Bedroom");
    begin("the same, unpaired while both play", "");
    R[D].on = true; music = true; run(20); assert(R[D].playing); assert(!control_pair_reset() && !R[OLD].playing && !R[D].playing);
    off(OLD); off(D); R[C].on = true; run(3); ON("Bedroom"); assert(ng == 1);
    begin("the same, but the first one goes", "");
    R[D].on = true; music = true; run(20); assert(R[D].playing); off(OLD); run(70); music = false; run(12); assert(ng == 1 && saved_choice("")); ON("Kitchen");
    assert(!control_pair_reset()); off(D); R[C].on = true; run(3); ON("Bedroom");
    begin("the user chose the first: it stays the one", "Beta-OS");
    R[D].on = true; music = true; run(20); assert(R[D].playing); off(D); run(70); music = false; run(12); assert(ng == 1 && saved_choice(BETA));
    assert(!control_pair_reset()); off(OLD); R[C].on = true; run(20); ON(""); R[OLD].on = true; run(3); ON("Beta-OS");
    begin("the user takes the newcomer out: the first is chosen from then on", "");
    R[D].on = true; music = true; run(20); assert(R[D].playing); choose(BETA); run(5); assert(saved_choice(BETA)); music = false; run(12); assert(ng == 1 && !strcmp(g[0].sel, BETA));

    begin("unpaired while it plays: the receiver is told, not left to find out", "");
    music = true; run(5); assert(R[OLD].playing); assert(!control_pair_reset() && !R[OLD].playing);
    puts("     a group: each one");
    R[D].on = true; run(5); choose(BETA "," KITCHEN); run(10); assert(R[OLD].playing && R[D].playing); assert(!control_pair_reset() && !R[OLD].playing && !R[D].playing);

    begin("the first is taken out while its packet size is being asked for: it stays out", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(10); assert(R[OLD].playing && R[D].playing);
    R[OLD].playing = false; R[OLD].epoch = 0x55; WAIT(c.st == PROBING); choose(KITCHEN); run(60); assert(!R[OLD].playing && R[D].playing && R[D].opens == 1 && chosen() == 1);

    begin("one of the group restarts while its stream closes: what it can do is asked again", "");
    R[D].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(10); assert(R[D].playing);
    music = false; T += 10 * MS; tick(); T += 100 * MS; tick(); assert(g[1].st == CLOSING); R[D].epoch = 0x55; R[D].buffer = 80000; run(2); assert(g[1].buffer_us == 80000);

    begin("only the cable is chosen while one of the group plays over Wi-Fi: that one stops", "");
    set_wifi(true); R[D].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(10); assert(R[OLD].playing && R[D].playing);
    assert(!control_set_interface("en3", &e) && !R[D].playing);
    { int n = R[D].opens; run(20); assert(R[OLD].playing && !R[D].playing && R[D].opens == n); }
    puts("     any path again: it is back");
    assert(!control_set_interface("auto", &e)); run(10); assert(R[OLD].playing && R[D].playing);

    /* ---- SPEC 11.7: ETA's defaults are being tried ---- */
#define TRYING(what) do { begin(what, ""); settings(2000); R[OLD].how = ONLY_DEFAULTS; R[D].on = true; music = true; WAIT(c.trial.st == TRY_ON && R[OLD].playing); assert(cycle_now() == 500); } while (0)
    TRYING("another receiver is chosen while ETA's defaults are tried: the user's cycle is used for it");
    choose(KITCHEN); run(20); assert(R[D].playing && R[D].cycle == 2000 && cycle_now() == 2000);
    TRYING("the same, unpaired");
    assert(!control_pair_reset()); off(OLD); run(20); assert(R[D].playing && R[D].cycle == 2000 && cycle_now() == 2000);
    TRYING("the same, put in a group");
    choose(BETA "," KITCHEN); run(5); assert(R[D].playing && R[D].cycle == 2000 && cycle_now() == 2000 && c.trial.st == TRY_OFF);
    TRYING("the same, and a buffer is chosen by hand");
    assert(!control_rx_set(100000, NULL, &e)); run(10); assert(R[OLD].buffer == 100000 && cycle_now() == 2000 && c.trial.st == TRY_OFF);
    TRYING("a buffer only the cycle being tried fits in: that cycle is kept");
    assert(!control_rx_set(3000, NULL, &e)); run(10); assert(R[OLD].buffer == 3000 && cycle_now() == 500);
    { char p[512], v[16] = ""; path(p, sizeof p, "cycle_us"); assert(eta_state_load(p, v, sizeof v - 1) > 0 && !strcmp(v, "500\n")); }

    begin("the DAC's clock: another DAC doesn't start with what was measured for this one", "");
    c.saved_ppb = 80000; c.saved_integral = 80; strcpy(c.dac_name, "the one before"); rx_says(OLD, ETA_T_CAPS); assert(!c.dac_name[0] && c.saved_ppb != 80000);
    puts("     nor does the first receiver with what was measured for the one that led the group");
    c.saved_ppb = 1000; autoswitch(false); R[D].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(5); grp.leader = 1; c.clk.ppb = 90000; music = false; run(1); assert(!c.sp.live && c.saved_ppb == 1000);
    puts("     nor the cable with what was measured over Wi-Fi");
    choose(BETA); run(12); hop(OLD, true); R[OLD].ifi = 1; run(20); assert(c.pinned == 1 && c.on_wifi == 1); music = true; run(5); c.clk.ppb = 70000; music = false; run(5); assert(c.saved_ppb == 70000);
    hop(OLD, false); R[OLD].ifi = 0; run(8); assert(c.pinned == 0 && !c.on_wifi && c.saved_ppb != 70000); autoswitch(true);

    autoswitch(false);
    begin("lost on Wi-Fi, just after the cable was asked: it is called at once all the same", "");
    hop(OLD, true); R[OLD].ifi = 1; run(20); music = true; run(5); assert(R[OLD].playing && c.pinned == 1);
    { int n = hellos; while (hellos == n) run(.1); off(OLD); while (c.st != FAULT) run(.1); n = hellos; run(.2); assert(hellos > n); }
    autoswitch(true);

    begin("another interface is chosen while an OPEN is out, and the answer to that comes after it: looked for as before", "");
    R[OLD].how = NEVER; music = true; while (!R[OLD].opens) run(.1);
    assert(!control_set_interface("en3", &e) && c.st == DISCOVERING); R[OLD].err = ETA_ERR_UNSUPPORTED_FORMAT; rx_says(OLD, ETA_T_ERROR); assert(c.st == DISCOVERING);
    R[OLD].how = 0; run(3); assert(R[OLD].playing); assert(!control_set_interface("auto", &e)); run(3);

    autoswitch(false);
    begin("an old one is a group's second: it waits for the next stream, which has the 500 us cycle for all", "");
    settings(2000); R[D].on = true; run(2); choose(BETA "," KITCHEN); R[D].old = true; music = true; run(20);
    assert(R[OLD].playing && R[OLD].opens == 1 && R[OLD].cycle == 2000 && !R[D].playing && R[D].opens == 1 && strstr(g[1].last_error, "needs the 500 us cycle"));
    music = false; run(12); music = true; run(5); assert(R[OLD].playing && R[D].playing && R[OLD].cycle == 500 && R[D].cycle == 500);
    puts("     it is taken out: the user's cycle again from the next stream on");
    choose(BETA); run(2); music = false; run(12); music = true; run(5); assert(ng == 1 && R[OLD].playing && R[OLD].cycle == 2000);
    begin("it is updated and restarts, or the user sets another cycle: asked again", "");
    settings(2000); R[D].on = true; run(2); choose(BETA "," KITCHEN); R[D].old = true; music = true; run(5); assert(!R[D].playing);
    off(D); run(1); R[D].on = true; R[D].old = false; R[D].epoch = 0x55; run(8); assert(R[D].playing && R[D].cycle == 2000 && R[OLD].opens == 1);
    R[D].old = true; R[D].playing = false; run(5); assert(!control_set_cycle(500, &e)); run(5); assert(R[D].playing && R[D].cycle == 500 && R[OLD].playing);
    autoswitch(true);
    begin("one that joins the music by itself changes nobody's cycle", "");
    settings(2000); music = true; run(5); R[D].old = R[D].on = true; run(20); music = false; run(12); music = true; run(5); assert(R[OLD].playing && R[OLD].cycle == 2000 && !R[D].playing);

    begin("another sender took it, and nothing plays here: that is said until the other one stops", "");
    music = true; run(5); takes_over(OLD); music = false; run(20); assert(says_error("another sender")); R[OLD].other = false; run(2); assert(!c.last_error[0]);
    begin("the same, and this Mac's music waited for a while", "");
    music = true; run(5); takes_over(OLD); run(5); assert(says_error("waiting")); music = false; run(20); assert(says_error("waiting")); R[OLD].other = false; run(2); assert(!c.last_error[0]);
    begin("and in a group", "");
    autoswitch(false); R[D].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(5); takes_over(D); music = false; run(20);
    assert(strstr(g[1].last_error, "another sender")); R[D].other = false; run(2); assert(!g[1].last_error[0]); autoswitch(true);

    begin("one from before revision 1.6: it gets the 500 us cycle; another in its place gets the user's", "");
    settings(2000); R[OLD].old = true; music = true; run(5); assert(R[OLD].playing && R[OLD].cycle == 500 && R[OLD].opens == 2);
    off(OLD); run(20); R[NEW].on = true; run(6); ON("Lyte-OS"); assert(R[NEW].playing && R[NEW].cycle == 2000 && R[NEW].opens == 1);
    begin("the user chooses another", "");
    autoswitch(false); settings(2000); R[OLD].old = true; music = true; run(5); R[D].on = true; run(1); choose(KITCHEN); run(5); assert(ng == 1 && R[D].playing && R[D].cycle == 2000); autoswitch(true);
    begin("another had joined by itself, and the old one is taken out: the stream goes on as it is, the next one has the user's cycle", "");
    settings(2000); R[OLD].old = true; music = true; run(5); R[D].on = true; run(20); assert(R[D].playing); choose(KITCHEN); run(5); assert(R[D].playing && R[D].opens == 1 && !R[OLD].playing);
    music = false; run(12); music = true; run(5); assert(R[D].playing && R[D].cycle == 2000);
    begin("it is updated and restarts: the user's cycle", "");
    settings(2000); R[OLD].old = true; music = true; run(5); assert(R[OLD].cycle == 500);
    off(OLD); run(2); R[OLD].on = true; R[OLD].old = false; R[OLD].epoch = 0x55; run(6); assert(R[OLD].playing && R[OLD].cycle == 2000);
    autoswitch(false);
    begin("it is a group's first one, and on again while the others play: it waits for the next stream, and says so", "");
    settings(2000); R[D].on = true; run(2); choose(BETA "," KITCHEN); off(OLD); run(3); music = true; run(8); R[OLD].old = R[OLD].on = true; run(20);
    assert(R[D].playing && R[D].opens == 1 && R[D].cycle == 2000 && !R[OLD].playing && R[OLD].opens == 1 && says_error("needs the 500 us cycle"));
    rx_says(OLD, ETA_T_CAPS); run(5); assert(R[OLD].opens == 1 && says_error("needs the 500 us cycle"));
    music = false; run(12); music = true; run(5); assert(R[OLD].playing && R[D].playing && R[OLD].cycle == 500 && R[D].cycle == 500);
    autoswitch(true);

    static const struct { const char *what; bool udp; uint32_t mtu, room, size; } lost[] = {
        { "three PROBEs are lost on UDP: what fits there, and the user's cycle", true, 1500, 1452, 1452 },
        { "larger packets on both sides, and not on the way: UDP's own headers count", true, 9000, 8952, 1452 },
        { "the same on raw Ethernet", false, 9000, 8960, 1500 } };
    for (int k = 0; k < 3; k++) {
        ifs[0].mtu = mtu = lost[k].mtu; udp = lost[k].udp;
        begin(lost[k].what, "");
        autoswitch(false); R[D].on = true; run(2); choose(BETA "," KITCHEN); settings(4000);
        R[OLD].room = R[D].room = lost[k].room; rx_says(OLD, ETA_T_CAPS); rx_says(D, ETA_T_CAPS); R[OLD].deaf = R[D].deaf = 3; music = true; run(5);
        assert(R[OLD].playing && R[OLD].opens == 1 && R[OLD].size == lost[k].size && R[OLD].cycle == 4000);
        assert(R[D].playing && R[D].opens == 1 && R[D].size == lost[k].size && R[D].cycle == 4000);
        autoswitch(true);
    }
    ifs[0].mtu = mtu = 1500; udp = false;

    static const uint32_t slow[] = { 300, 900 };
    for (int k = 0; k < 2; k++) {
        begin(k ? "0.9 s" : "its DAC takes 0.3 s to open, and it says nothing meanwhile: the music plays, in one stream", "");
        R[OLD].slow = slow[k]; music = true; while (!R[OLD].opens) run(.1);
        uint64_t t0 = T;
        while (c.st != STREAMING && T - t0 < 5 * SWITCH_SEC) run(.1);
        assert(c.st == STREAMING && T - t0 <= slow[k] * 1000000ull && R[OLD].opens == (k ? 5 : 2)); run(20); assert(R[OLD].playing && c.st == STREAMING && R[OLD].opens == (k ? 5 : 2));
    }
    begin("the music ends while it opens: closed again, and open for the next", "");
    R[OLD].slow = 900; music = true; while (!R[OLD].opens) run(.1);
    run(.3); music = false; run(5); assert(!R[OLD].playing && c.st == READY); music = true; run(3); assert(R[OLD].playing && c.st == STREAMING);
    begin("in a group: it joins the others once it is open", "");
    R[D].on = true; R[D].slow = 900; run(2); choose(BETA "," KITCHEN); run(2); music = true; run(20);
    assert(R[OLD].playing && R[D].playing && R[OLD].opens == 1 && R[D].opens == 5 && c.st == STREAMING && g[1].st == STREAMING);
    begin("it is gone while it opens: found again when it is back", "");
    R[OLD].slow = 900; music = true; while (!R[OLD].opens) run(.1);
    off(OLD); run(3); assert(c.st == FAULT || c.st == DISCOVERING); R[OLD].slow = 0; R[OLD].on = true; run(5); assert(R[OLD].playing && c.st == STREAMING);

    autoswitch(false);
    begin("a group, and `pair` with one of it: all play on", "");
    R[D].on = R[C].on = true; run(2); choose(BETA "," KITCHEN); music = true; run(5); assert(!control_pair(KITCHEN, &e)); run(60);
    assert(R[OLD].playing && R[D].playing && R[OLD].opens == 1 && R[D].opens == 1 && saved_choice(BETA "," KITCHEN));
    puts("     with another one: it plays in the first one's place, also after a restart");
    rx_says(C, ETA_T_CAPS); assert(!control_pair(BEDROOM, &e)); run(5); assert(R[C].playing && R[D].playing && !R[OLD].playing && saved_choice(BEDROOM "," KITCHEN));
    autoswitch(true); run(30); assert(!R[OLD].playing && chosen() == 2);
    puts("     with one that was taken out a moment ago");
    choose(BEDROOM); run(2); assert(!R[D].playing); rx_says(D, ETA_T_CAPS); assert(!control_pair(KITCHEN, &e)); run(10); assert(R[D].playing && !R[C].playing && saved_choice(KITCHEN));
    begin("nobody was chosen and another joined by itself, and `pair` with a third: that one is the user's choice", "");
    R[D].on = true; music = true; run(20); assert(R[D].playing && c.any); autoswitch(false); R[C].on = true; run(1); rx_says(C, ETA_T_CAPS);
    assert(!control_pair(BEDROOM, &e)); run(5); assert(R[C].playing && !R[OLD].playing && saved_choice(BEDROOM)); autoswitch(true);

    begin("the music stops for a moment and another has joined by itself: both keep their stream, silent, as one alone does", "");
    music = true; run(5); R[D].on = true; run(20); assert(R[D].playing && g[1].aut);
    music = false; run(2.5); assert(silent && R[OLD].playing && R[D].playing); music = true; run(5); assert(!silent && R[OLD].opens == 1 && R[D].opens == 1 && R[D].playing && chosen() == 2);
    music = false; run(2.5); assert(R[OLD].playing && R[D].playing); run(1); assert(!R[OLD].playing && !R[D].playing);

    begin("it answers on another interface than last time: others are still heard there too", "");
    R[OLD].ifi = 1; c.pinned = -1; go(DISCOVERING); run(12); ON("Beta-OS"); assert(c.pinned == 1 && !only_ours[1]);
    autoswitch(false); assert(only_ours[1]); autoswitch(true); assert(!only_ours[1]);

    begin("the receiver chosen by name: the choice moves too, for the next start", "Beta-OS");
    off(OLD); R[NEW].on = true; run(3); ON("Lyte-OS");
    char f[80], v[80] = "", want[33];
    snprintf(f, sizeof f, "%s/group", dir);
    assert(eta_state_load(f, v, sizeof v - 1) > 0);
    memset(want, 0, sizeof want);
    for (int i = 0; i < 32; i += 2) memcpy(want + i, "b1", 2);
    assert(!strncmp(v, want, 32) && !strcmp(g[0].sel, want));

    begin("the network changed too (cable swapped): looks everywhere, still switches", "");
    off(OLD); run(2); c.pinned = -1; go(DISCOVERING); run(10); R[NEW].on = true; run(3); ON("Lyte-OS");

    begin("the same Pi, paired over Wi-Fi: its new card is found on the cable", "");
    off(OLD); strcpy(c.pr.ifname, "en0"); c.pinned = -1; go(DISCOVERING); R[NEW].on = true; run(4); ON("Lyte-OS");

    begin("a second receiver turned on right after the app stopped its sound: the group isn't silent", "");
    music = true; run(3); assert(R[OLD].playing && !silent);
    R[NEW].mac = 5; R[NEW].on = true; run(2);
    c.sp.hold = true; stream_publish(&c.sp);   /* a short stop */
    choose("Beta-OS,Lyte-OS"); run(5);
    assert(R[OLD].playing && R[NEW].playing && c.sp.live && !silent);

    begin("that group's music stops: the sender gets time to fade out, then both are given back; a restart in between plays on", "");
    music = true; R[NEW].mac = 5; R[NEW].on = true; run(2); choose("Beta-OS,Lyte-OS"); run(5); assert(R[OLD].playing && R[NEW].playing && !silent);
    int opens = R[OLD].opens;
    music = false; T += 10 * MS; tick(); assert(silent && c.sp.live && R[OLD].playing && R[NEW].playing);
    music = true; T += 10 * MS; tick(); assert(!silent && c.sp.live && R[OLD].opens == opens);
    music = false; T += 10 * MS; tick(); T += 100 * MS; tick(); assert(!c.sp.live && !R[OLD].playing && !R[NEW].playing);
    run(2); music = true; run(5); assert(!silent && R[OLD].playing && R[NEW].playing);

    begin("ETA Player stops while another app holds the output open, silent: no stream for that; its sound starts one", "");
    static uint8_t ring_was[48000];
    shm->ring_frames = 12000; memset(shm->ring, 7, sizeof ring_was); atomic_store(&shm->write_pos, 12000);   /* the player's last music */
    atomic_store(&shm->io_running, 1);
    music = true; run(3); assert(R[OLD].playing);
    opens = R[OLD].opens; music = false;
    for (int i = 0; i < 20; i++) {   /* the other app's silence, as the plug-in writes it */
        uint64_t w = atomic_load(&shm->write_pos);
        for (int k = 0; k < 4800; k++) memset(shm->ring + (w + (uint64_t)k) % 12000 * 4, 0, 4);
        atomic_store(&shm->write_pos, w + 4800); atomic_fetch_add(&shm->plugin_heartbeat, 1); run(.11);
    }
    assert(!R[OLD].playing && R[OLD].opens == opens);
    memset(shm->ring, 7, sizeof ring_was); atomic_fetch_add(&shm->write_pos, 4800); atomic_fetch_add(&shm->plugin_heartbeat, 1); run(.5);
    assert(R[OLD].opens == opens + 1);
    atomic_store(&shm->io_running, 0); run(5);

    begin("standby: nothing is sent until play is pressed; any other mode stays", "");
    assert(!control_set_sender_mode("standby", &e)); music = true; run(3); assert(!R[OLD].opens);
    control_play(); assert(control_sender_mode() == SENDER_NORMAL); run(3); assert(R[OLD].playing);
    assert(!control_set_sender_mode("priority", &e)); control_play(); assert(control_sender_mode() == SENDER_PRIORITY);
    puts("     a song that plays is paused by it, so that the next press plays it");
    pauses = 0; assert(!control_set_sender_mode("normal", &e) && !pauses); assert(!control_set_sender_mode("standby", &e) && pauses == 1);
    assert(!control_set_sender_mode("normal", &e));
    { char p[512]; path(p, sizeof p, "sender_mode"); assert(!unlink(p)); }

    begin("unpaired by the user: nothing to tell any more", "");
    off(OLD); R[NEW].on = true; run(3); ON("Lyte-OS"); assert(says_switched()[0]); unpair_now(T); assert(!says_switched()[0]);
    DIR *d = opendir(dir);
    for (struct dirent *e; (e = readdir(d));) { char p[512]; path(p, sizeof p, e->d_name); unlink(p); }
    closedir(d);
    assert(!rmdir(dir));
    printf("ok   etad: a new receiver in the place of one that is gone\n");
}
