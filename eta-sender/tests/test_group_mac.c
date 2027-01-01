/* ETA Player on a Mac, and a receiver or an adapter goes away: the music goes on. etad's own control.c, player and sending
 * code with pretend receivers (switch_rig.h), on Linux by mac_stub.h. sh tests/run.sh
 * SPDX-License-Identifier: MIT */
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "../mac/Daemon/control.c"
#include "switch_rig.h"

/* mac_stub.h */
uint64_t mac_now(void) { return T; }
pthread_mutex_t mac_queue = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
mac_source mac_sources[8];
int mac_nsources;
void *_NSConcreteStackBlock[32], *_NSConcreteGlobalBlock[32];
void _Block_object_assign(void *to, const void *from, int flags) { (void)to; (void)from; (void)flags; }
void _Block_object_dispose(const void *o, int flags) { (void)o; (void)flags; }
const char *__asan_default_options(void) { return "detect_leaks=0"; }   /* etad ends with exit() */

/* the network */
const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static bpf_if ifs[2] = { { .fd = 1, .name = "en3", .mtu = 1500, .ufd = -1 }, { .fd = 2, .name = "en0", .wifi = true, .mtu = 1500, .ufd = -1 } };
static disc_rec none[DISC_MAX];
static int got[4], song_heard[4];   /* each receiver: packets with sound, and of which song the last was */
static void audio(int ifi, const uint8_t dst[6], const uint8_t *b, size_t n)
{
    for (int i = 0; i < 4; i++) {
        if (!R[i].on || !R[i].playing || R[i].ifi != ifi || dst[5] != R[i].mac || n <= ETA_AUDIO_HDR || !b[n - 1]) continue;
        got[i]++;
        song_heard[i] = b[n - 1];
    }
}
int bpf_send(bpf_if *t, const uint8_t dst[6], const void *b, size_t n)
{
    if (((const uint8_t *)b)[3] == ETA_T_AUDIO) audio((int)(t - ifs), dst, b, n);
    else rig_send((int)(t - ifs), dst, b);
    return 0;
}
int bpf_set_peer(bpf_if *t, const uint8_t m[6]) { (void)t; (void)m; return 0; }
static bool broken[2];   /* reading from it fails, as from an adapter that was pulled out */
int bpf_recv(bpf_if *t, uint8_t *b, size_t n, uint8_t s[6]) { (void)b; (void)n; (void)s; return broken[t - ifs] ? -ENXIO : 0; }
int iface_scan(iface_info *o, int max)
{
    (void)max;
    for (int i = 0; i < 2; i++) { o[i] = (iface_info){ .wifi = ifs[i].wifi, .link = true, .mtu = 1500 }; strcpy(o[i].name, ifs[i].name); }
    return 2;
}
void iface_refresh(const char *name, bool *link, uint32_t *m) { (void)name; *link = true; *m = 1500; }
int dnssd_start(dispatch_queue_t x) { (void)x; return 0; }
const disc_rec *dnssd_table(void) { return none; }
bool eui64_mac(const struct in6_addr *a, uint8_t m[6]) { (void)a; (void)m; return false; }

/* the songs: song n is all bytes n + 1, ten minutes long; every third one is at 44.1 kHz */
struct dec { int n; };
volatile bool eta_dec_queue = true;
dec *dec_open(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void))
{
    (void)quit; (void)err;
    dec *d = malloc(sizeof *d);
    struct stat st;
    d->n = fstat(fd, &st) ? 0 : (int)st.st_size;
    close(fd);
    *phys = ETA_SHM_PHYS_S16;
    *rate = d->n % 3 == 2 ? 44100 : 48000;
    *frames = *rate * 600ull;
    return d;
}
uint32_t dec_ready(dec *d) { (void)d; return UINT32_MAX; }
uint32_t dec_read(dec *d, uint8_t *out, uint32_t frames) { memset(out, d->n + 1, (size_t)frames * 4); return frames; }
bool dec_exact(const dec *d) { (void)d; return true; }
bool dec_lossy(const dec *d) { (void)d; return false; }
bool dec_live(const dec *d) { (void)d; return false; }
void dec_set_dop(dec *d) { (void)d; }
bool dec_set_pcm(dec *d, uint32_t phys, uint32_t rate, bool dither) { (void)d; (void)phys; (void)rate; (void)dither; return false; }
int dec_seek(dec *d, uint64_t frame) { (void)d; (void)frame; return 0; }
void dec_close(dec *d) { free(d); }

/* switch_rig.h */
static char dir[] = "/tmp/group-XXXXXX";
#define BETA_KITCHEN BETA "," KITCHEN
static void deliver(int ifi, const uint8_t *b, int len, const uint8_t mac[6]) { on_packet(ifi, b, len, mac, T); }
static void tick_sender(void)   /* and the real player and sending code run for a moment */
{
    pthread_mutex_lock(&mac_queue);
    tick();
    pthread_mutex_unlock(&mac_queue);
    for (int i = 0; i < 20; i++) { sender_cycle(T); usleep(200); }
}
static const char *playing_to(void) { for (int i = 0; i < ng; i++) if (answers(i) && !g[i].off) return i ? g[i].rx_name : c.rx_name; return ""; }
static const char *says_switched(void) { return ""; }
static const char *says_notice(void) { return ""; }
static bool says_error(const char *part) { return strstr(c.last_error, part); }
static void choose(const char *list) { const char *err; assert(!control_set_group(list, &err)); }
static int chosen(void) { return ng; }
static const char *peers_text(void) { return ""; }
static known_rx *known(void) { return &c.known; }
static const char *known_file(void) { return "/dev/null"; }
static const char *taken_out_file(void) { return "/dev/null"; }
static void wifi_checks(void) {}
static uint32_t cycle_now(void) { return c.cycle_us; }
static void settings(uint32_t us) { c.cycle_us = us; }
static void autoswitch(bool on) { no_switch = !on; }
static bool autoswitch_kept(bool on) { return no_switch != on; }
static void set_wifi(bool on) { (void)on; }
static void hop(int i, bool wifi) { (void)i; (void)wifi; }
static void start(const char *chosen_)
{
    (void)chosen_;
    memset(&c, 0, sizeof c);
    memset(g, 0, sizeof g);
    memset(&grp, 0, sizeof grp);
    ng = 1;
    grp.leader = c.pinned = -1;
    c.mode_auto = true;
    c.state_dir = dir;
    c.ifs = ifs;
    c.nifs = 2;
    c.cycle_us = 500;
}

/* `eta play` with six songs, from song n on */
static void play(int n)
{
    static play_req r = { .file = true, .n = 6 };
    const char *err;
    for (int i = 0; i < r.n; i++) {
        FILE *f = tmpfile();
        assert(f && !ftruncate(fileno(f), i));
        r.fd[i] = dup(fileno(f));
        fclose(f);
        snprintf(r.name[i], sizeof r.name[i], "song %d", i);
    }
    r.start = n;
    assert(!play_start(&r, &err));
}
static void stop(void)
{
    play_stop();
    for (int i = 0; i < 2000 && play_active(); i++) usleep(1000);
    assert(!play_active());
    run(12);   /* one receiver alone keeps its stream for a while */
}
/* Within 3 s this receiver plays that song, and goes on */
static void plays(int i, int song) { run(3); got[i] = 0; run(1); printf("       %s: %d packets of song %d\n", R[i].name, got[i], song_heard[i] - 1); assert(got[i] && song_heard[i] == song + 1); }

static void group_of_two(const char *what)
{
    begin(what, "");
    R[D].on = true; run(2); choose(BETA_KITCHEN); play(0); plays(OLD, 0); plays(D, 0);
}

static void silent_group(void)
{
    autoswitch(false);
    for (int how = 0; how < 2; how++) {
        group_of_two(how ? "two play, and the first is left out" : "two play, and the first loses its power");
        if (how) choose(KITCHEN); else off(OLD);
        plays(D, 0);
        puts("     Next"); play_skip(1); plays(D, 1);
        puts("     Next, in another format"); play_skip(1); plays(D, 2);
        puts("     a jump"); play_seek(100); plays(D, 2);
        puts("     pause and play"); play_pause(); run(2); got[D] = 0; run(1); assert(play_paused() && !got[D] && !R[D].playing); play_resume(); plays(D, 2);
        puts("     another play"); stop(); assert(!R[D].playing); play(3); plays(D, 3);
        puts("     the first is back"); if (how) choose(BETA_KITCHEN); else R[OLD].on = true;
        run(5); plays(OLD, 3); plays(D, 3); play_skip(1); plays(OLD, 4); plays(D, 4);
        puts("     the second goes"); off(D); plays(OLD, 4); play_skip(1); plays(OLD, 5);
        puts("     nobody is left"); off(OLD); run(3); assert(atomic_load(&W.shm->link_state) == ETA_LINK_FAULT);
        stop();
    }
}

/* The player has taken what was pressed, and waits for the stream to open again. The queue stands still meanwhile. */
static void taken(uint32_t epoch) { for (int i = 0; i < 2000 && atomic_load(&W.shm->format_epoch) == epoch; i++) usleep(1000); assert(atomic_load(&W.shm->format_epoch) != epoch); }

static void last_press_counts(void)
{
    autoswitch(false);
    for (int how = 0; how < 2; how++) {
        begin(how ? "Next, Next again while the stream opens, then Pause: it is paused" : "a jump, another while the stream opens, then Pause: it is paused", "");
        play(0); plays(OLD, 0);
        uint32_t e = atomic_load(&W.shm->format_epoch);
        if (how) play_skip(1); else play_seek(100);
        taken(e);
        if (how) play_skip(1); else play_seek(200);
        play_pause();
        run(3); got[OLD] = 0; run(1);
        play_status now;
        play_info(&now);
        assert(now.paused && play_paused() && !got[OLD] && !R[OLD].playing && now.index == (how ? 2 : 0) && (how || (now.position_s > 199 && now.position_s < 201)));
        puts("     play: it goes on there"); play_resume(); plays(OLD, how ? 2 : 0);
        puts("     paused, then a jump or Next: that plays"); play_pause(); run(3); assert(play_paused());
        if (how) play_skip(1); else play_seek(300);
        play_info(&now); assert(!now.paused); plays(OLD, how ? 3 : 0);
        stop();
    }
}

static void breaks(int ifi)
{
    broken[ifi] = true;
    for (int i = 0; i < mac_nsources; i++) if (mac_sources[i].fd == (uintptr_t)ifs[ifi].fd && !mac_sources[i].cancelled) mac_sources[i].run();
}
static bool listens(int ifi) { for (int i = 0; i < mac_nsources; i++) if (mac_sources[i].fd == (uintptr_t)ifs[ifi].fd) return !mac_sources[i].cancelled; return false; }

/* An adapter fails in a copy of etad, which ends then or at a quiet moment: launchd starts it again */
static void adapter_fails(void)
{
    enum { SPARE, IN_USE, OF_SECOND, OF_GONE, NOTHING_FOUND, HOWS };
    static const char *const what[] = { "an adapter nobody uses fails while music plays: it plays on, and etad restarts after it", "the one in use fails: etad restarts at once",
        "the one the second of a group plays on fails: the same", "the one the first of a group was on, who is gone: the other plays on", "one fails before a receiver is found: a restart within a few seconds" };
    autoswitch(false);
    for (int how = 0; how < HOWS; how++) {
        fflush(stdout);
        int p[2], st;
        assert(!pipe(p));
        pid_t kid = fork();
        if (!kid) {
#define NOW_IT_ENDS() assert(write(p[1], "x", 1) == 1)   /* a failed assert ends with 1 too */
            begin(what[how], "");
            if (how == SPARE) {
                play(0); plays(OLD, 0); breaks(1); assert(!listens(1)); breaks(1); plays(OLD, 0); play_skip(1); plays(OLD, 1); assert(listens(0));
                NOW_IT_ENDS(); stop(); run(5);
            } else if (how == IN_USE) { play(0); plays(OLD, 0); NOW_IT_ENDS(); breaks(0); }
            else if (how == OF_SECOND) { R[D].ifi = 1; R[D].on = true; run(2); choose(BETA_KITCHEN); play(0); plays(OLD, 0); plays(D, 0); NOW_IT_ENDS(); breaks(1); }
            else if (how == OF_GONE) {
                R[D].ifi = 1; R[D].on = true; run(2); choose(BETA_KITCHEN); play(0); plays(OLD, 0); plays(D, 0);
                off(OLD); run(1); breaks(0); assert(!listens(0)); plays(D, 0); play_skip(1); plays(D, 1);
                for (int k = 0; k < 40; k++) { play_seek(k); run(.7); }   /* no quiet moment: the other's stream only opens again */
                plays(D, 1);
                NOW_IT_ENDS(); stop(); run(5);
            } else { off(OLD); choose(KITCHEN); run(2); NOW_IT_ENDS(); breaks(1); run(5); }
            _exit(77);
        }
        assert(kid > 0 && waitpid(kid, &st, 0) == kid);
        close(p[1]);
        char x;
        int want = how == IN_USE || how == OF_SECOND, ready = (int)read(p[0], &x, 1);
        if (ready != 1 || !WIFEXITED(st) || WEXITSTATUS(st) != want) { printf("FAIL  it got %s and ended with %d, not %d\n", ready == 1 ? "that far" : "less far", WIFEXITED(st) ? WEXITSTATUS(st) : -1, want); exit(1); }
        close(p[0]);
    }
}

int main(void)
{
    freopen(LOG_TO, "w", stderr);
    setvbuf(stdout, NULL, _IOLBF, 0);
    assert(mkdtemp(dir));
    static eta_shm shm;   /* aligned as it asks */
    W.shm = &shm;
    W.shm->ring_bytes = ETA_SHM_RING_BYTES;
    etad_cfg cfg = { dir, "auto" };
    control_start(&cfg, ifs, 2);
    adapter_fails();   /* first: a copy has no other thread */
    silent_group();
    last_press_counts();
    DIR *d = opendir(dir);
    for (struct dirent *e; (e = readdir(d));) if (e->d_name[0] != '.') unlinkat(dirfd(d), e->d_name, 0);
    closedir(d);
    assert(!rmdir(dir));
    puts("ok   a receiver or an adapter goes away: ETA Player plays on");
    return 0;
}
