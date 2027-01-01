/* The speaker's driver goes away under eta-send (an update, a restart of the device) and comes back: its own source_drv.c with
 * a pretend driver, on a pretend clock (win_stub.h). sh tests/run.sh   SPDX-License-Identifier: MIT */
#include "win_stub.h"
#include "../windows/driver/Source/Inc/eta_drv.h"

uint64_t win_ms = 1000000;
unsigned char win_file[1];
void Sleep(unsigned long ms) { win_ms += ms; }

/* The driver: each start of it is another device, and a handle to an older one fails for good. */
static struct { bool there; int start, opened, closed, open_now, tries, ppb; bool broken; uint32_t gen; } D = { .there = true, .start = 1, .gen = 1 };
static const char wrong[] = "a handle that isn't open was used or closed";
#define check(x, what) do { if (!(x)) { printf("line %d: %s: %s\n", __LINE__, what, #x); exit(1); } } while (0)
static bool is_open[4096];
static HANDLE pretend_open(void) { D.opened++; D.open_now++; is_open[D.opened] = true; return (HANDLE)(intptr_t)(D.opened * 4096 + D.start); }
static bool pretend_close(HANDLE f)
{
    int k = (int)((intptr_t)f / 4096);
    check(f != INVALID_HANDLE_VALUE && is_open[k], wrong);
    is_open[k] = false;
    D.closed++; D.open_now--;
    return true;
}
static BOOL pretend_ioctl(HANDLE f, void *in, void *out, DWORD cap, DWORD *got)
{
    check(f != INVALID_HANDLE_VALUE && is_open[(intptr_t)f / 4096], wrong);
    if (!D.there || D.broken || (intptr_t)f % 4096 != D.start) return FALSE;
    if (((uint32_t *)in)[4] == ETA_PROP_PPB) { D.ppb = *(int32_t *)out; return TRUE; }
    eta_drv_read r = { 0 };
    r.rate = 48000; r.channels = 2; r.bits = 16; r.block_align = 4; r.gen = D.gen; r.running = 1; r.write_pos = win_ms * 192;
    uint64_t from = *(uint64_t *)((char *)in + 24);
    uint32_t n = from > r.write_pos ? 0 : (uint32_t)(r.write_pos - from);
    if (n > cap - sizeof r) n = (uint32_t)(cap - sizeof r);
    r.start = from; r.bytes = n;
    memcpy(out, &r, sizeof r);
    memset((char *)out + sizeof r, 1, n);
    *got = (DWORD)(sizeof r + n);
    return TRUE;
}
#undef CreateFileW
#undef CloseHandle
#define CreateFileW(path, ...) pretend_open()
#define CloseHandle(f) pretend_close(f)
#define DeviceIoControl(f, code, in, n, out, cap, got, o) pretend_ioctl(f, in, out, cap, got)
#define SetupDiGetClassDevsW(g, en, w, flags) (D.tries++, (HDEVINFO)&D)
#define SetupDiEnumDeviceInterfaces(set, di, g, i, d) ((void)(d), D.there && (i) == 0)
static BOOL pretend_path(wchar_t *path) { wcscpy(path, L"\\\\?\\root#eta\\wavespeaker"); return TRUE; }
#define SetupDiGetDeviceInterfaceDetailW(set, d, det, n, need, info) pretend_path((wchar_t *)((char *)(det) + offsetof(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath)))
#define getenv(name) NULL   /* no ETA Direct */
#include "../windows/source_drv.c"

/* As eta-send: a read each ms, the format every 100 ms. How many ms had sound */
static int run(int ms)
{
    int sound = 0;
    for (int i = 0; i < ms; i++, win_ms++) {
        uint8_t out[48 * 4];
        if (i % 100 == 0) { drv_get_format(); drv_set_ppb(500); }
        drv_read(ETA_FMT_S16_LE, out, 48, 0);
        sound += out[0] != 0;
    }
    return sound;
}

int main(void)
{
    check(!drv_open() && run(1000) > 900 && D.opened == 1 && D.ppb == 500, "it plays");

    D.start++; D.ppb = 0;   /* restarted; it counts its formats from 1 again, so gen says nothing */
    run(1500);
    check(run(1000) > 900 && D.opened == 2 && D.open_now == 1, "the driver restarted: the sound is back within 1.5 s");
    check(D.ppb == 500, "the new one gets the DAC's speed");

    D.there = false; D.start++;
    run(10);
    check(!cur.running && !D.open_now, "the driver is gone: nothing plays, and its handle is closed");
    D.tries = 0; run(60000);
    check(!D.open_now && D.tries >= 10 && D.tries <= 61, "a minute without it: looked for now and then");
    D.there = true; run(5500);
    check(run(1000) > 900 && D.open_now == 1, "it is there again");

    D.broken = true; run(60000);
    check(!D.open_now && D.opened == D.closed && !drv_get_format().running, "a minute of failed reads: nothing stays open");
    D.broken = false; run(5500);
    check(run(1000) > 900 && D.open_now == 1 && D.opened == D.closed + 1, "it answers again");
    puts("ok   the speaker's driver goes away and comes back");
    return 0;
}
