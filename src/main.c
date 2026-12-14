#include "app.h"
#include "runtime.h"
#include "size_cache.h"

#include <olectl.h>
#include <shlobj.h>
#include <string.h>
#include <wchar.h>

HMODULE g_self;
enum process_kind g_process;

static BOOL CALLBACK init_process(INIT_ONCE *once, void *param, void **ctx)
{
    (void)once;
    (void)param;
    (void)ctx;
    runtime_start();
    return TRUE;
}

// ---- Entry points

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **ppv)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

    if (ppv)
        *ppv = NULL;
    if (g_process == PROC_EXPLORER || g_process == PROC_EVERYTHING)
        InitOnceExecuteOnce(&once, init_process, NULL, NULL);
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return S_FALSE;
}

// regsvr32 [/u]. Never change the CLSID: every version must be able to
// unregister every other.
#define CLSID_KEY L"SOFTWARE\\Classes\\CLSID\\{B8C4F290-3A71-4D82-9F1E-65C2A10E8B01}"
#define EXT_KEY   L"SOFTWARE\\Classes\\Drive\\shellex\\FolderExtensions\\{B8C4F290-3A71-4D82-9F1E-65C2A10E8B01}"

static LSTATUS set_value(const WCHAR *key, const WCHAR *name, DWORD type, const void *data, DWORD size)
{
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, key, name, type, data, size);
}

static LSTATUS set_string(const WCHAR *key, const WCHAR *name, const WCHAR *s)
{
    return set_value(key, name, REG_SZ, s, (DWORD)(wcslen(s) + 1) * sizeof *s);
}

HRESULT WINAPI DllRegisterServer(void)
{
    static const DWORD all_drives = 0xFF;
    WCHAR dll[MAX_PATH];
    DWORD n = GetModuleFileNameW(g_self, dll, MAX_PATH);

    if (!n || n >= MAX_PATH)
        return E_FAIL;
    if (set_string(CLSID_KEY, NULL, L"ExplorerBetterFileSizes") ||
        set_string(CLSID_KEY L"\\InProcServer32", NULL, dll) ||
        set_string(CLSID_KEY L"\\InProcServer32", L"ThreadingModel", L"Apartment") ||
        set_string(EXT_KEY, NULL, L"ExplorerBetterFileSizes") ||
        set_value(EXT_KEY, L"DriveMask", REG_DWORD, &all_drives, sizeof all_drives)) {
        DllUnregisterServer();
        return SELFREG_E_CLASS;
    }
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void)
{
    LSTATUS a = RegDeleteTreeW(HKEY_LOCAL_MACHINE, EXT_KEY);
    LSTATUS b = RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLSID_KEY);

    return (a && a != ERROR_FILE_NOT_FOUND) || (b && b != ERROR_FILE_NOT_FOUND) ? SELFREG_E_CLASS : S_OK;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved)
{
    WCHAR exe[MAX_PATH];
    const WCHAR *name;
    DWORD n;

    switch (reason) {
    case DLL_PROCESS_ATTACH:
        g_self = inst;
        n = GetModuleFileNameW(NULL, exe, MAX_PATH);
        name = n && n < MAX_PATH && wcsrchr(exe, L'\\') ? wcsrchr(exe, L'\\') + 1 : L"";
        g_process = !_wcsicmp(name, L"explorer.exe")     ? PROC_EXPLORER
                  : !_wcsicmp(name, L"Everything.exe")   ? PROC_EVERYTHING
                  : !_wcsicmp(name, L"Everything64.exe") ? PROC_EVERYTHING
                  : !_wcsicmp(name, L"rundll32.exe")     ? PROC_HELPER
                  : !_wcsicmp(name, L"regsvr32.exe")     ? PROC_HELPER
                  :                                        PROC_OTHER;
        // Every program that browses drives loads us: refuse where we have no job.
        return g_process != PROC_OTHER;

    case DLL_THREAD_DETACH:
        size_cache_thread_cleanup();
        break;
    }
    return TRUE;
}
