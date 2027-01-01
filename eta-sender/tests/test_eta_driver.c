/* eta-driver.exe, which adds and removes Speakers (ETA): what it says and its exit code when Windows refuses, or needs a
 * restart first. Its own code (win_stub.h) with a pretend device list. SPDX-License-Identifier: MIT */
#include "win_stub.h"

typedef wchar_t WCHAR;
typedef unsigned char BYTE;
typedef struct { DWORD cbSize; int i; } SP_DEVINFO_DATA;
typedef struct { DWORD cbSize, InstallFunction; } SP_CLASSINSTALL_HEADER;
typedef struct { SP_CLASSINSTALL_HEADER ClassInstallHeader; DWORD StateChange, Scope, HwProfile; } SP_PROPCHANGE_PARAMS;
typedef struct { DWORD cbSize, Flags; } SP_DEVINSTALL_PARAMS_W;
enum { DIGCF_ALLCLASSES = 4, SPDRP_HARDWAREID = 1, DICD_GENERATE_ID = 1, DIF_REGISTERDEVICE = 25, DIF_PROPERTYCHANGE = 18, DICS_PROPCHANGE = 3, DICS_FLAG_GLOBAL = 1,
       DI_NEEDRESTART = 128, DI_NEEDREBOOT = 256, INSTALLFLAG_FORCE = 1 };

/* the devices of this PC: ours is ROOT\ETA */
static struct { const wchar_t *id; bool in_use, refuses, gone; } dev[4];
#define SetupDiGetClassDevsW(...) ((HDEVINFO)dev)
static BOOL SetupDiEnumDeviceInfo(HDEVINFO s, DWORD i, SP_DEVINFO_DATA *d) { (void)s; d->i = (int)i; return i < 4 && dev[i].id; }
static BOOL SetupDiGetDeviceRegistryPropertyW(HDEVINFO s, SP_DEVINFO_DATA *d, int what, void *type, BYTE *out, size_t cap, void *need)
{
    (void)s; (void)what; (void)type; (void)need;
    return !dev[d->i].gone && swprintf((wchar_t *)out, cap / sizeof(wchar_t), L"%ls", dev[d->i].id) > 0;
}
static BOOL SetupDiRemoveDevice(HDEVINFO s, SP_DEVINFO_DATA *d) { (void)s; return !dev[d->i].refuses && (dev[d->i].gone = true); }
static BOOL SetupDiGetDeviceInstallParamsW(HDEVINFO s, SP_DEVINFO_DATA *d, SP_DEVINSTALL_PARAMS_W *p) { (void)s; p->Flags = dev[d->i].in_use ? DI_NEEDREBOOT : 0; return TRUE; }
/* install: a driver that Windows takes */
#define SetupDiSetClassInstallParamsW(set, d, p, n) ((void)(p), TRUE)
#define SetupDiCallClassInstaller(...) TRUE
#define SetupDiGetINFClassW(inf, guid, cls, ...) ((void)(guid), (void)(cls), TRUE)
#define SetupDiCreateDeviceInfoList(...) ((HDEVINFO)dev)
#define SetupDiCreateDeviceInfoW(...) (dev[3].id = L"ROOT\\ETA", TRUE)
#define SetupDiSetDeviceRegistryPropertyW(set, d, what, ids, n) ((void)(ids), TRUE)
#define GetFullPathNameW(inf, ...) ((inf)[0])
#define UpdateDriverForPlugAndPlayDevicesW(w, id, inf, flags, reboot) (*(reboot) = dev[3].in_use, TRUE)
#include "eta_driver.c"

uint64_t win_ms;
void Sleep(unsigned long ms) { win_ms += ms; }

static int run(int argc, wchar_t *what)
{
    stays = 0;   /* a new process */
    restarted_ok = TRUE;
    return wmain(argc, (wchar_t *[]){ L"eta-driver", what, L"SimpleAudioSample.inf" });
}

#define check(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

int main(void)
{
    dev[0].id = dev[1].id = dev[2].id = L"USB\\DAC";
    check(run(2, L"remove") == 0);   /* nothing to remove */
    check(run(3, L"install") == 0 && dev[3].id && !dev[3].gone);
    check(run(2, L"remove") == 0 && dev[3].gone && !dev[0].gone);
    dev[3].gone = false;
    dev[3].refuses = true;
    check(run(2, L"remove") == 1 && !dev[3].gone);
    dev[3].refuses = false;
    dev[3].in_use = true;
    check(run(3, L"install") == 3);
    check(run(2, L"remove") == 3);
    dev[2].id = L"ROOT\\ETA";   /* two of them: what is worse counts, whichever comes first */
    dev[2].refuses = true;
    dev[3].gone = false;
    check(run(2, L"remove") == 1);
    puts("eta-driver: ok");
    return 0;
}
