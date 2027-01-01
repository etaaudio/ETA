/* The ETA speaker driver, and ETA Direct (eta_direct.h), as eta-send's
 * source. SPDX-License-Identifier: MIT
 * Both are rings of what was played; the Direct one is read while a DAW or player
 * plays, the speaker otherwise. Its gen has bit 31 set, so a switch resyncs. */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "source_drv.h"
#include "drv_point.h"
#include "driver/Source/Inc/eta_drv.h"
#include "eta_direct.h"

/* From ks.h / ksmedia.h, which MinGW's user-mode headers don't fully carry. */
static const GUID KSCATEGORY_AUDIO_ = { 0x6994ad04, 0x93ef, 0x11d0, { 0xa3, 0xcc, 0x00, 0xa0, 0xc9, 0x22, 0x31, 0x96 } };
static const GUID ETA_SET = { ETA_DRV_PROPSET };
#define IOCTL_KS_PROPERTY_ CTL_CODE(0x2f /* FILE_DEVICE_KS */, 0x000, METHOD_NEITHER, FILE_ANY_ACCESS)
#define KSPROPERTY_TYPE_GET_ 1
#define KSPROPERTY_TYPE_SET_ 2
typedef struct { GUID set; ULONG id, flags; } ksprop;

#define MAX_READ  (1u << 20)
#define STALE_MS  500   /* "running" with no new audio this long: the writer is gone (ETA Direct's largest buffer is 186 ms) */

static HANDLE h = INVALID_HANDLE_VALUE;
static uint8_t buf[sizeof(eta_drv_read) + MAX_READ];
static uint64_t rpos = UINT64_MAX;   /* byte position we read next; MAX = resync */
static uint32_t gen;
static int64_t ppb_set = INT64_MIN;
static drv_stats st;
static drv_format cur;
static eta_direct_shm *shm;
static unsigned takes;   /* for shm->takes, also before shm is there */
static uint64_t kernel_retry;   /* GetTickCount64 ms of the next try at the speaker */
static uint64_t seen_wp = UINT64_MAX, seen_at;   /* the last write_pos and when it moved (0: not since we started) */

/* A DAW whose ASIO process was killed or hung while playing leaves the Direct ring's running set (it
 * lives in a file, so even across restarts): read as running it replays its last few ms forever. */
static bool live(const eta_drv_read *r)
{
    uint64_t now = GetTickCount64();
    if (r->write_pos != seen_wp) { seen_at = seen_wp == UINT64_MAX ? 0 : now; seen_wp = r->write_pos; }   /* first look: not moving yet */
    return r->running && now - seen_at < STALE_MS;
}

/* The Direct ring, served like an ETA_PROP_READ reply. */
static const eta_drv_read *read_shm(uint64_t from, uint32_t want_bytes)
{
    eta_drv_read *r = (eta_drv_read *)buf;
    *r = shm->hdr;
    MemoryBarrier();
    uint64_t wp = r->write_pos;
    r->start = wp;
    r->bytes = 0;
    if (from == UINT64_MAX || from > wp || wp - from > ETA_DRV_RING_BYTES / 2) return r;
    uint32_t n = (uint32_t)(wp - from);
    if (n > want_bytes) n = want_bytes;
    uint32_t off = (uint32_t)(from & (ETA_DRV_RING_BYTES - 1)), first = ETA_DRV_RING_BYTES - off;
    if (first > n) first = n;
    memcpy(r + 1, shm->ring + off, first);
    memcpy((uint8_t *)(r + 1) + first, shm->ring, n - first);
    MemoryBarrier();
    if (shm->hdr.gen != r->gen || shm->hdr.write_pos - from > ETA_DRV_RING_BYTES / 2) return r;   /* overwritten while we copied */
    r->start = from;
    r->bytes = n;
    return r;
}

static void open_shm(void)
{
    char path[MAX_PATH + 32];
    const char *base = getenv("LOCALAPPDATA");
    if (!base) return;
    snprintf(path, sizeof path, "%s\\ETA", base);
    CreateDirectoryA(path, NULL);
    snprintf(path, sizeof path, "%s" ETA_DIRECT_FILE, base);
    /* ponytail: always made (8 MB), so the DLL and eta-send can start in either order */
    HANDLE f = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    HANDLE m = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, sizeof(eta_direct_shm), NULL);
    CloseHandle(f);
    if (m) shm = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(eta_direct_shm));   /* kept for the process's life */
    if (shm) shm->takes = takes;
}

/* The speaker's driver failed a request (it was updated, restarted or removed): this handle never works again. */
static void lost_kernel(void)
{
    CloseHandle(h);
    h = INVALID_HANDLE_VALUE;
    cur.running = false;
    ppb_set = INT64_MIN;   /* the next one starts at the nominal rate */
    kernel_retry = GetTickCount64() + 1000;
}

/* One READ: header, and up to `want_bytes` from `from`. */
static const eta_drv_read *read_prop(uint64_t from, uint32_t want_bytes)
{
    if (want_bytes > MAX_READ) want_bytes = MAX_READ;
    if (shm && ((shm->hdr.running && live(&shm->hdr)) || h == INVALID_HANDLE_VALUE)) return read_shm(from, want_bytes);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    struct { ksprop p; uint64_t from; } in = { { ETA_SET, ETA_PROP_READ, KSPROPERTY_TYPE_GET_ }, from };
    DWORD got = 0;
    if (!DeviceIoControl(h, IOCTL_KS_PROPERTY_, &in, sizeof in, buf, (DWORD)(sizeof(eta_drv_read) + want_bytes), &got, NULL) ||
        got < sizeof(eta_drv_read)) {
        lost_kernel();
        return NULL;
    }
    return (const eta_drv_read *)buf;
}

static bool phys_of(const eta_drv_read *r, eta_phys *p)
{
    if (r->channels != 2) return false;
    if (r->is_float) { *p = ETA_PHYS_F32; return r->bits == 32; }
    if (r->bits == 16) *p = ETA_PHYS_S16;
    else if (r->bits == 24) *p = ETA_PHYS_S24_3;
    else if (r->bits == 32) *p = ETA_PHYS_S32;   /* Windows' 24-in-32 is high-aligned: a 32-bit sample, low byte 0 */
    else return false;
    return true;
}

static void note_format(const eta_drv_read *r)
{
    eta_phys p;
    cur.running = r->gen & 0x80000000u ? live(r) : r->running;   /* bit 31: the Direct ring; the speaker's clock never hangs */
    if (r->rate && phys_of(r, &p)) { cur.rate = r->rate; cur.phys = p; cur.known = true; }
}

/* The speaker driver's wave filter, if installed. */
static void open_kernel(void)
{
    kernel_retry = GetTickCount64() + 5000;
    HDEVINFO set = SetupDiGetClassDevsW(&KSCATEGORY_AUDIO_, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA d = { .cbSize = sizeof d };
    for (DWORD i = 0; h == INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(set, NULL, &KSCATEGORY_AUDIO_, i, &d); i++) {
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W det; uint8_t raw[1024]; } u;
        u.det.cbSize = sizeof u.det;
        if (!SetupDiGetDeviceInterfaceDetailW(set, &d, &u.det, sizeof u, NULL, NULL)) continue;
        size_t n = wcslen(u.det.DevicePath);
        if (n < 12 || _wcsicmp(u.det.DevicePath + n - 12, L"\\wavespeaker")) continue;
        HANDLE c = CreateFileW(u.det.DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (c == INVALID_HANDLE_VALUE) continue;
        struct { ksprop p; uint64_t from; } in = { { ETA_SET, ETA_PROP_READ, KSPROPERTY_TYPE_GET_ }, UINT64_MAX };
        eta_drv_read r;
        DWORD got = 0;
        if (DeviceIoControl(c, IOCTL_KS_PROPERTY_, &in, sizeof in, &r, sizeof r, &got, NULL) && got >= sizeof r) h = c;
        else CloseHandle(c);   /* another driver's speaker */
    }
    SetupDiDestroyDeviceInfoList(set);
}

int drv_open(void)
{
    if (!shm) open_shm();
    if (h == INVALID_HANDLE_VALUE) open_kernel();
    if (h == INVALID_HANDLE_VALUE && !shm) {
        static bool said;
        if (!said) fprintf(stderr, "eta-send: no ETA speaker or Direct ring yet (is the driver installed? install.ps1); waiting\n");
        said = true;
        return -1;
    }
    const eta_drv_read *r = read_prop(UINT64_MAX, 0);
    if (r) { note_format(r); gen = r->gen; }
    return 0;
}

drv_format drv_get_format(void)
{
    if (h == INVALID_HANDLE_VALUE && GetTickCount64() >= kernel_retry) open_kernel();   /* installed or updated after we started */
    const eta_drv_read *r = read_prop(UINT64_MAX, 0);
    if (r) note_format(r);
    return cur;
}

eta_shape *drv_shape;

void drv_read(eta_format w, uint8_t *out, uint32_t frames, uint32_t owed)
{
    uint32_t wbpf = eta_bytes_per_frame(w);
    memset(out, 0, (size_t)frames * wbpf);
    const eta_drv_read *r = read_prop(UINT64_MAX, 0);
    if (!r) { st.silent += frames; return; }
    cur.running = r->gen & 0x80000000u ? live(r) : r->running;   /* not its rate: the stream may be at the old one */
    uint32_t ba = r->block_align;
    eta_phys p;
    if (!ba || !r->rate || !phys_of(r, &p) || r->rate != cur.rate || p != cur.phys) { st.silent += frames; return; }
    double bytes_per_ms = (double)ba * r->rate / 1000.0;
    if (r->gen != gen) { gen = r->gen; rpos = UINT64_MAX; }
    double level = rpos <= r->write_pos ? (double)(r->write_pos - rpos) / bytes_per_ms : -1;
    double back_ms;
    if (cur.running && drv_jump(level, owed * 1000.0 / r->rate, r->block * 1000.0 / r->rate, &back_ms)) {
        uint64_t back = (uint64_t)(back_ms * bytes_per_ms) / ba * ba;
        if (rpos != UINT64_MAX) st.resyncs++;
        rpos = UINT64_MAX;
        if (r->write_pos < back) { st.level_ms = 0; st.silent += frames; return; }   /* just started: wait for that much */
        rpos = r->write_pos - back;
        level = (double)(r->write_pos - rpos) / bytes_per_ms;
    }
    st.level_ms = level < 0 ? 0 : level;
    if (rpos == UINT64_MAX) { st.silent += frames; return; }
    uint32_t want = frames * ba;
    const eta_drv_read *d = read_prop(rpos, want);
    uint32_t have = d && d->start == rpos && d->gen == gen ? d->bytes / ba : 0;
    if (have > frames) have = frames;
    if (have && eta_shape_run(drv_shape, p, w, r->rate, (const uint8_t *)(d + 1), out, have)) have = 0;
    st.silent += frames - have;
    rpos += (uint64_t)frames * ba;   /* keep time even across a gap; the level check resyncs */
}

void drv_set_ppb(int64_t ppb)
{
    if (ppb > ETA_DRV_PPB_CAP) ppb = ETA_DRV_PPB_CAP;
    if (ppb < -ETA_DRV_PPB_CAP) ppb = -ETA_DRV_PPB_CAP;
    if (shm) shm->ppb = ppb;
    if (ppb == ppb_set || h == INVALID_HANDLE_VALUE) return;
    ksprop in = { ETA_SET, ETA_PROP_PPB, KSPROPERTY_TYPE_SET_ };
    LONG v = (LONG)ppb;
    DWORD got;
    if (DeviceIoControl(h, IOCTL_KS_PROPERTY_, &in, sizeof in, &v, sizeof v, &got, NULL)) ppb_set = ppb;
}

void drv_takes(const eta_caps *c)
{
    takes = 0;
    for (unsigned i = 0; i < ETA_DIRECT_NRATES; i++) if (eta_choose_wire(ETA_PHYS_S32, ETA_DIRECT_RATES[i], c)) takes |= 1u << i;
    if (shm) shm->takes = takes;
}

drv_stats drv_get_stats(void) { return st; }
