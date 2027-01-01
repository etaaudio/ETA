/* Just enough of <windows.h> and its kind to run windows/eta_direct.c, source_drv.c and proppage.c themselves in a
 * test here. SPDX-License-Identifier: MIT
 * run.sh makes every Windows header they include this file. The test itself has the clock (win_ms, Sleep), the ring's
 * file (win_file), the tab's boxes and the sockets. No thread runs: it calls publish() when a buffer is due. */
#ifndef WIN_STUB_H
#define WIN_STUB_H
#define WIN_PLAT_H   /* not windows/win_plat.h: no timers, nothing real-time */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <wchar.h>

extern uint64_t win_ms;
extern unsigned char win_file[];
void Sleep(unsigned long ms);

typedef int BOOL, LONG, HRESULT, INT_PTR, SOCKET;
typedef long long LONG64, LONG_PTR, LRESULT, LPARAM;
typedef unsigned UINT, ULONG;
typedef unsigned long DWORD;
typedef unsigned long long WPARAM;
typedef void *HANDLE, *HINSTANCE, *HWND, *HKEY, *HDEVINFO, *HPROPSHEETPAGE, *LPVOID, *PCIDLIST_ABSOLUTE;
typedef wchar_t *LPWSTR;
typedef struct { unsigned a; unsigned short b, c; unsigned char d[8]; } GUID, IID, CLSID;
typedef const GUID *REFIID, *REFCLSID;
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define WINAPI
#define CALLBACK
#define STDMETHODCALLTYPE
#define STDAPI HRESULT
#define __declspec(x)
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define MemoryBarrier() __sync_synchronize()
#define InterlockedIncrement(p) __sync_add_and_fetch(p, 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch(p, 1)
#define InterlockedAdd64(p, v) __sync_add_and_fetch(p, v)
#define InterlockedCompareExchange(p, v, was) __sync_val_compare_and_swap(p, was, v)
#define InterlockedCompareExchange64(p, v, was) __sync_val_compare_and_swap(p, was, v)

/* files, memory, threads */
enum { GENERIC_READ = 1, GENERIC_WRITE = 2, FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, OPEN_ALWAYS = 4, OPEN_EXISTING = 3, FILE_ATTRIBUTE_NORMAL = 128,
       PAGE_READWRITE = 4, FILE_MAP_ALL_ACCESS = 31, HEAP_ZERO_MEMORY = 8, INFINITE = -1, MB_OK = 0, MB_ICONINFORMATION = 64, MB_ICONWARNING = 48, DLL_PROCESS_ATTACH = 1 };
#define GetTickCount64() win_ms
#define GetLastError() 0ul
#define GetEnvironmentVariableA(name, buf, cap) ((DWORD)snprintf(buf, cap, "here"))
#define CreateDirectoryA(path, sec) ((void)(path))
#define CreateFileA(path, ...) ((path)[0] ? (HANDLE)win_file : INVALID_HANDLE_VALUE)
#define CreateFileW(path, ...) ((path)[0] ? INVALID_HANDLE_VALUE : NULL)
#define CreateFileMappingA(f, ...) (f)
#define MapViewOfFile(m, ...) ((void *)(m))
#define UnmapViewOfFile(p) ((void)(p))
#define CloseHandle(h) ((void)(h))
#define GetProcessHeap() 0
#define HeapAlloc(heap, flags, n) calloc(1, n)
#define HeapFree(heap, flags, p) free(p)
#define CreateThread(sec, stack, f, arg, flags, id) ((void)(f), (HANDLE)(arg))
#define WaitForSingleObject(h, ms) ((void)(h))
#define DisableThreadLibraryCalls(h) ((void)(h))
int MessageBoxA(HWND w, const char *text, const char *title, UINT flags);
#define plat_realtime() ((void)0)
#define plat_mono_ns() (win_ms * 1000000)
#define plat_sleep_until(t) ((void)(t))

/* COM */
enum { S_OK = 0, S_FALSE = 1, E_NOINTERFACE = -1, E_OUTOFMEMORY = -2, E_FAIL = -3, E_NOTIMPL = -4, CLASS_E_NOAGGREGATION = -5, CLASS_E_CLASSNOTAVAILABLE = -6 };
static const GUID IID_IUnknown = { 1, 0, 0, { 0 } }, IID_IClassFactory = { 2, 0, 0, { 0 } };
#define IsEqualIID(a, b) (!memcmp(a, b, sizeof(GUID)))
#define IsEqualCLSID IsEqualIID
#define COM(name, ...) typedef struct name name; typedef struct { HRESULT (*QueryInterface)(name *, REFIID, void **); ULONG (*AddRef)(name *); ULONG (*Release)(name *); __VA_ARGS__ } name##Vtbl; struct name { name##Vtbl *lpVtbl; };
COM(IUnknown, )
COM(IClassFactory, HRESULT (*CreateInstance)(IClassFactory *, IUnknown *, REFIID, void **); HRESULT (*LockServer)(IClassFactory *, BOOL);)

/* the ETA tab */
typedef struct { UINT code; } NMHDR;
typedef struct PROPSHEETPAGEW { DWORD dwSize, dwFlags; HINSTANCE hInstance; const char *pszTemplate; INT_PTR (*pfnDlgProc)(HWND, UINT, WPARAM, LPARAM); UINT (*pfnCallback)(HWND, UINT, struct PROPSHEETPAGEW *); } PROPSHEETPAGEW;
typedef BOOL (*LPFNSVADDPROPSHEETPAGE)(HPROPSHEETPAGE, LPARAM);
typedef UINT EXPPS;
typedef int IDataObject, WSADATA;
COM(IShellExtInit, HRESULT (*Initialize)(IShellExtInit *, PCIDLIST_ABSOLUTE, IDataObject *, HKEY);)
COM(IShellPropSheetExt, HRESULT (*AddPages)(IShellPropSheetExt *, LPFNSVADDPROPSHEETPAGE, LPARAM); HRESULT (*ReplacePage)(IShellPropSheetExt *, EXPPS, LPFNSVADDPROPSHEETPAGE, LPARAM);)
static const GUID IID_IShellExtInit = { 3, 0, 0, { 0 } }, IID_IShellPropSheetExt = { 4, 0, 0, { 0 } };
enum { WM_INITDIALOG = 1, WM_COMMAND, WM_NOTIFY, CB_ADDSTRING, CB_GETCURSEL, CB_RESETCONTENT, CB_SETCURSEL, CBN_SELCHANGE = 1, PSN_APPLY = 1, PSNRET_NOERROR = 0,
       PSNRET_INVALID_NOCHANGEPAGE = 2, DWLP_MSGRESULT = 0, PSPCB_ADDREF = 0, PSPCB_RELEASE = 1, PSP_USECALLBACK = 128, INVALID_SOCKET = -1 };
LRESULT SendDlgItemMessageA(HWND d, int id, UINT msg, WPARAM w, LPARAM l);
BOOL EnableWindow(HWND w, BOOL on);
#define GetDlgItem(d, id) ((HWND)(intptr_t)(id))
#define SetDlgItemTextA(d, id, text) ((void)(text))
#define GetParent(d) (d)
#define PropSheet_Changed(sheet, d) ((void)(d))
#define SetWindowLongPtrA(d, i, v) (win_result = (v))
extern LONG_PTR win_result;
#define HIWORD(w) ((w) >> 16 & 0xffff)
#define LOWORD(w) ((w) & 0xffff)
#define MAKEINTRESOURCEW(id) ""
#define CreatePropertySheetPageW(p) ((HPROPSHEETPAGE)(p))
#define DestroyPropertySheetPage(h) ((void)(h))
#define MAKEWORD(a, b) 0
#define WSAStartup(v, w) ((void)(w), 0)
#define WSACleanup() ((void)0)
#define closesocket(s) ((void)(s))

/* the speaker driver: there is none */
typedef struct { DWORD cbSize; } SP_DEVICE_INTERFACE_DATA;
typedef struct { DWORD cbSize; wchar_t DevicePath[1]; } SP_DEVICE_INTERFACE_DETAIL_DATA_W;
enum { METHOD_NEITHER = 3, FILE_ANY_ACCESS = 0, DIGCF_PRESENT = 2, DIGCF_DEVICEINTERFACE = 16 };
#define CTL_CODE(type, f, method, access) ((unsigned)(type) << 16 | (f) << 2 | (method))
#define _wcsicmp wcscasecmp
static inline HDEVINFO SetupDiGetClassDevsW(const GUID *g, void *en, HWND w, DWORD flags) { (void)g; (void)en; (void)w; (void)flags; return INVALID_HANDLE_VALUE; }
static inline BOOL SetupDiEnumDeviceInterfaces(HDEVINFO s, void *di, const GUID *g, DWORD i, SP_DEVICE_INTERFACE_DATA *d) { (void)s; (void)di; (void)g; (void)i; (void)d; return FALSE; }
static inline BOOL SetupDiGetDeviceInterfaceDetailW(HDEVINFO s, SP_DEVICE_INTERFACE_DATA *d, void *det, DWORD n, void *need, void *info) { (void)s; (void)d; (void)det; (void)n; (void)need; (void)info; return FALSE; }
static inline void SetupDiDestroyDeviceInfoList(HDEVINFO s) { (void)s; }
static inline BOOL DeviceIoControl(HANDLE h, DWORD code, void *in, DWORD n, void *out, DWORD cap, DWORD *got, void *o) { (void)h; (void)code; (void)in; (void)n; (void)out; (void)cap; (void)got; (void)o; return FALSE; }

#endif
