/* eta-driver: add or remove the ETA speaker device. SPDX-License-Identifier: MIT
 *
 * The driver is root-enumerated (no hardware to plug in), so something has to
 * create its device node; Windows' pnputil can't, and devcon isn't
 * redistributable. Run as administrator:
 *   eta-driver install <path\to\inf>   create ROOT\ETA (once) and install the driver on it
 *   eta-driver remove                  remove every ROOT\ETA device
 * Exit 0: done; 3: done, but Windows must restart before the device starts, or is gone; else failed. */
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <stdio.h>
#include <wchar.h>

#define HWID L"ROOT\\ETA"

/* Calls f on every device (present or not) whose hardware IDs include HWID. Returns the count. */
static int each_device(BOOL (*f)(HDEVINFO, SP_DEVINFO_DATA *))
{
    HDEVINFO set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return 0;
    SP_DEVINFO_DATA d = { .cbSize = sizeof d };
    int n = 0;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &d); i++) {
        WCHAR ids[1024] = { 0 };
        if (!SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, NULL, (BYTE *)ids, sizeof ids - 2 * sizeof(WCHAR), NULL)) continue;
        for (WCHAR *p = ids; *p; p += wcslen(p) + 1)
            if (!_wcsicmp(p, HWID)) { n++; if (f) f(set, &d); break; }
    }
    SetupDiDestroyDeviceInfoList(set);
    return n;
}

/* What was asked of the device is done only when Windows restarts: something has it open. */
static BOOL needs_restart(HDEVINFO set, SP_DEVINFO_DATA *d)
{
    SP_DEVINSTALL_PARAMS_W ip = { .cbSize = sizeof ip };
    return SetupDiGetDeviceInstallParamsW(set, d, &ip) && (ip.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART));
}

static int stays;   /* remove's exit code: 0, 3 (until Windows restarts), or 1 */

static BOOL remove_one(HDEVINFO set, SP_DEVINFO_DATA *d)
{
    if (!SetupDiRemoveDevice(set, d)) {   /* MinGW lacks DiUninstallDevice */
        fprintf(stderr, "eta-driver: can't remove the device: %lu (run as administrator)\n", GetLastError());
        stays = 1;
    } else if (!stays && needs_restart(set, d)) stays = 3;
    return TRUE;
}

static BOOL restarted_ok = TRUE;

/* Stop and start the device so the new driver loads now. */
static BOOL restart_one(HDEVINFO set, SP_DEVINFO_DATA *d)
{
    SP_PROPCHANGE_PARAMS p = { { sizeof(SP_CLASSINSTALL_HEADER), DIF_PROPERTYCHANGE }, DICS_PROPCHANGE, DICS_FLAG_GLOBAL, 0 };
    if (!SetupDiSetClassInstallParamsW(set, d, &p.ClassInstallHeader, sizeof p) || !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, d))
        restarted_ok = FALSE;
    if (needs_restart(set, d)) restarted_ok = FALSE;
    return TRUE;
}

static int install(const wchar_t *inf)
{
    WCHAR full[MAX_PATH], cls[64];
    GUID guid;
    if (!GetFullPathNameW(inf, MAX_PATH, full, NULL)) { fprintf(stderr, "eta-driver: bad path\n"); return 1; }
    if (!SetupDiGetINFClassW(full, &guid, cls, 64, NULL)) { fprintf(stderr, "eta-driver: can't read %ls: %lu\n", full, GetLastError()); return 1; }
    if (!each_device(NULL)) {   /* no device node yet: create one with our hardware ID */
        HDEVINFO set = SetupDiCreateDeviceInfoList(&guid, NULL);
        SP_DEVINFO_DATA d = { .cbSize = sizeof d };
        static const WCHAR ids[] = HWID L"\0";
        if (set == INVALID_HANDLE_VALUE || !SetupDiCreateDeviceInfoW(set, cls, &guid, NULL, NULL, DICD_GENERATE_ID, &d) ||
            !SetupDiSetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, (const BYTE *)ids, sizeof ids) ||
            !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &d)) {
            fprintf(stderr, "eta-driver: can't create the device: %lu (run as administrator)\n", GetLastError());
            return 1;
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    BOOL reboot = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(NULL, HWID, full, INSTALLFLAG_FORCE, &reboot)) {
        DWORD e = GetLastError();
        fprintf(stderr, "eta-driver: driver install failed: 0x%lx%s\n", e,
                e == 0xE0000247 || e == 0x800B0109 ? " (not trusted: is test signing on and the certificate imported?)" : "");
        return 1;
    }
    if (reboot && each_device(restart_one) && restarted_ok) reboot = FALSE;   /* in use: restart the device instead of Windows */
    printf("eta-driver: Speakers (ETA) installed%s\n", reboot ? "; restart Windows to finish" : "");
    return reboot ? 3 : 0;   /* 3: installed, Windows must restart before the device starts */
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 3 && !wcscmp(argv[1], L"install")) return install(argv[2]);
    if (argc == 2 && !wcscmp(argv[1], L"remove")) {
        int n = each_device(remove_one);
        if (stays == 1) printf("eta-driver: Speakers (ETA) is still installed\n");
        else printf("eta-driver: removed %d device(s)%s\n", n, stays ? "; restart Windows to finish" : "");
        return stays;
    }
    fprintf(stderr, "usage: eta-driver install <inf> | eta-driver remove   (as administrator)\n");
    return 2;
}
