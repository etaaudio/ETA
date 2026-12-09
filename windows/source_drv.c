/* The ETA speaker driver as eta-send's source. SPDX-License-Identifier: MIT */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "source_drv.h"
#include "driver/Source/Inc/eta_drv.h"

/* From ks.h / ksmedia.h, which MinGW's user-mode headers don't fully carry. */
static const GUID KSCATEGORY_AUDIO_ = { 0x6994ad04, 0x93ef, 0x11d0, { 0xa3, 0xcc, 0x00, 0xa0, 0xc9, 0x22, 0x31, 0x96 } };
static const GUID ETA_SET = { ETA_DRV_PROPSET };
#define IOCTL_KS_PROPERTY_ CTL_CODE(0x2f /* FILE_DEVICE_KS */, 0x000, METHOD_NEITHER, FILE_ANY_ACCESS)
#define KSPROPERTY_TYPE_GET_ 1
#define KSPROPERTY_TYPE_SET_ 2
typedef struct { GUID set; ULONG id, flags; } ksprop;

#define TARGET_MS 8.0   /* how far behind the driver's write point we read: its position moves in 1 ms ticks */
#define LOW_MS    2.0
#define HIGH_MS   40.0
#define MAX_READ  (1u << 20)

static HANDLE h = INVALID_HANDLE_VALUE;
static uint8_t buf[sizeof(eta_drv_read) + MAX_READ];
static uint64_t rpos = UINT64_MAX;   /* byte position we read next; MAX = resync */
static uint32_t gen;
static int64_t ppb_set = INT64_MIN;
static drv_stats st;
static drv_format cur;

/* One READ: header, and up to `want_bytes` from `from`. */
static const eta_drv_read *read_prop(uint64_t from, uint32_t want_bytes)
{
    struct { ksprop p; uint64_t from; } in = { { ETA_SET, ETA_PROP_READ, KSPROPERTY_TYPE_GET_ }, from };
    DWORD got = 0;
    if (want_bytes > MAX_READ) want_bytes = MAX_READ;
    if (!DeviceIoControl(h, IOCTL_KS_PROPERTY_, &in, sizeof in, buf, (DWORD)(sizeof(eta_drv_read) + want_bytes), &got, NULL) ||
        got < sizeof(eta_drv_read))
        return NULL;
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
    cur.running = r->running;
    if (r->rate && phys_of(r, &p)) { cur.rate = r->rate; cur.phys = p; cur.known = true; }
}

int drv_open(void)
{
    HDEVINFO set = SetupDiGetClassDevsW(&KSCATEGORY_AUDIO_, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) { fprintf(stderr, "eta-send: can't list audio devices\n"); return -1; }
    SP_DEVICE_INTERFACE_DATA d = { .cbSize = sizeof d };
    for (DWORD i = 0; h == INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(set, NULL, &KSCATEGORY_AUDIO_, i, &d); i++) {
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W det; uint8_t raw[1024]; } u;
        u.det.cbSize = sizeof u.det;
        if (!SetupDiGetDeviceInterfaceDetailW(set, &d, &u.det, sizeof u, NULL, NULL)) continue;
        size_t n = wcslen(u.det.DevicePath);
        if (n < 12 || _wcsicmp(u.det.DevicePath + n - 12, L"\\wavespeaker")) continue;
        HANDLE c = CreateFileW(u.det.DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (c == INVALID_HANDLE_VALUE) continue;
        h = c;
        if (!read_prop(UINT64_MAX, 0)) { CloseHandle(c); h = INVALID_HANDLE_VALUE; }   /* another driver's speaker */
    }
    SetupDiDestroyDeviceInfoList(set);
    if (h == INVALID_HANDLE_VALUE) {
        static bool said;
        if (!said) fprintf(stderr, "eta-send: no ETA speaker yet (is the driver installed? install.ps1); waiting\n");
        said = true;
        return -1;
    }
    const eta_drv_read *r = read_prop(UINT64_MAX, 0);
    if (r) { note_format(r); gen = r->gen; }
    return 0;
}

drv_format drv_get_format(void)
{
    const eta_drv_read *r = read_prop(UINT64_MAX, 0);
    if (r) note_format(r);
    return cur;
}

void drv_read(eta_format w, uint8_t *out, uint32_t frames)
{
    uint32_t wbpf = eta_bytes_per_frame(w);
    memset(out, 0, (size_t)frames * wbpf);
    const eta_drv_read *r = read_prop(UINT64_MAX, 0);
    if (!r) { st.silent += frames; return; }
    note_format(r);
    uint32_t ba = r->block_align;
    eta_phys p;
    if (!ba || !r->rate || !phys_of(r, &p) || r->rate != cur.rate || p != cur.phys) { st.silent += frames; return; }
    double bytes_per_ms = (double)ba * r->rate / 1000.0;
    if (r->gen != gen) { gen = r->gen; rpos = UINT64_MAX; }
    double level = rpos <= r->write_pos ? (double)(r->write_pos - rpos) / bytes_per_ms : -1;
    if (r->running && (rpos == UINT64_MAX || level < LOW_MS || level > HIGH_MS)) {
        uint64_t back = (uint64_t)(TARGET_MS * bytes_per_ms) / ba * ba;
        uint64_t np = r->write_pos > back ? r->write_pos - back : 0;
        if (rpos != UINT64_MAX) st.resyncs++;
        rpos = np;
        level = (double)(r->write_pos - rpos) / bytes_per_ms;
    }
    st.level_ms = level < 0 ? 0 : level;
    if (rpos == UINT64_MAX) { st.silent += frames; return; }
    uint32_t want = frames * ba;
    const eta_drv_read *d = read_prop(rpos, want);
    uint32_t have = d && d->start == rpos && d->gen == gen ? d->bytes / ba : 0;
    if (have > frames) have = frames;
    if (have && eta_convert(p, w, (const uint8_t *)(d + 1), out, have)) have = 0;
    st.silent += frames - have;
    rpos += (uint64_t)frames * ba;   /* keep time even across a gap; the level check resyncs */
}

void drv_set_ppb(int64_t ppb)
{
    if (ppb == ppb_set || h == INVALID_HANDLE_VALUE) return;
    if (ppb > ETA_DRV_PPB_CAP) ppb = ETA_DRV_PPB_CAP;
    if (ppb < -ETA_DRV_PPB_CAP) ppb = -ETA_DRV_PPB_CAP;
    ksprop in = { ETA_SET, ETA_PROP_PPB, KSPROPERTY_TYPE_SET_ };
    LONG v = (LONG)ppb;
    DWORD got;
    if (DeviceIoControl(h, IOCTL_KS_PROPERTY_, &in, sizeof in, &v, sizeof v, &got, NULL)) ppb_set = ppb;
}

drv_stats drv_get_stats(void) { return st; }
