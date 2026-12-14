// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "explorer/units.h"

#include <propsys.h>
#include <propvarutil.h>

#include <string.h>
#include <wchar.h>

#include "config.h"
#include "explorer/shell_props.h"
#include "hooks.h"
#include "symbols/symbols.h"
#include "win_util.h"

static HMODULE g_propsys;

// The localized unit of sizes below 1 KB, e.g. "bytes".
static WCHAR g_bytes_word[16];

static BOOL in_windows_dir(HMODULE mod)
{
    WCHAR path[MAX_PATH], win[MAX_PATH];
    UINT n = GetSystemWindowsDirectoryW(win, MAX_PATH);
    DWORD len = mod ? GetModuleFileNameW(mod, path, MAX_PATH) : 0;

    return n && n < MAX_PATH && len && len < MAX_PATH &&
           !_wcsnicmp(path, win, n) && path[n] == L'\\';
}

static HMODULE module_from(void *addr)
{
    HMODULE mod;

    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              addr, &mod) ? mod : NULL;
}

// Another hook on top of ours becomes the direct caller, so check a few more
// frames, up to the first one in a system module.
static __attribute__((noinline)) BOOL called_from(void *ret_addr, const WCHAR *module)
{
    HMODULE want = GetModuleHandleW(module), mod = module_from(ret_addr);
    void *frames[4];
    WORD n;

    if (!want)
        return FALSE;
    if (mod == want)
        return TRUE;
    if (in_windows_dir(mod))
        return FALSE;

    // Skip this function, the hook and the caller.
    n = CaptureStackBackTrace(3, ARRAYSIZE(frames), frames, NULL);
    for (WORD i = 0; i < n; i++) {
        mod = module_from(frames[i]);
        if (mod == want)
            return TRUE;
        if (in_windows_dir(mod))
            return FALSE;
    }
    return FALSE;
}

// MB/GB for large files: drop PDFF_ALWAYSKB for Explorer.
static __typeof__(&PSFormatForDisplayAlloc) PSFormatForDisplayAlloc_orig;
static HRESULT WINAPI PSFormatForDisplayAlloc_hook(REFPROPERTYKEY key, REFPROPVARIANT pv,
                                                   PROPDESC_FORMAT_FLAGS flags, PWSTR *out)
{
    if ((flags & PDFF_ALWAYSKB) && called_from(__builtin_return_address(0), L"explorerframe.dll"))
        flags &= ~PDFF_ALWAYSKB;
    return PSFormatForDisplayAlloc_orig(key, pv, flags, out);
}

// The same for older file dialogs, e.g. Regedit's export dialog.
static __typeof__(&PSFormatForDisplay) PSFormatForDisplay_orig;
static HRESULT WINAPI PSFormatForDisplay_hook(REFPROPERTYKEY key, REFPROPVARIANT pv,
                                              PROPDESC_FORMAT_FLAGS flags, LPWSTR text, DWORD cch)
{
    if ((flags & PDFF_ALWAYSKB) && called_from(__builtin_return_address(0), L"shell32.dll"))
        flags &= ~PDFF_ALWAYSKB;
    return PSFormatForDisplay_orig(key, pv, flags, text, cch);
}

// Always KB: without flags from the folder, the view uses its KB-only default.
static HRESULT (WINAPI *GetFormatForDisplayFlags_orig)(void *, const PROPERTYKEY *, PROPDESC_FORMAT_FLAGS *);
static HRESULT WINAPI GetFormatForDisplayFlags_hook(void *self, const PROPERTYKEY *key, PROPDESC_FORMAT_FLAGS *flags)
{
    HRESULT ret = GetFormatForDisplayFlags_orig(self, key, flags);

    if (FAILED(ret) || !is_size_key(key))
        return ret;
    *flags = PDFF_DEFAULT;
    return E_NOTIMPL;
}

static BOOL is_unit_letter(WCHAR c)
{
    return c && wcschr(L"KMGTPE", c);
}

// "KB" -> "KiB", if it fits.
static void add_i(WCHAR *s, size_t len, size_t cch)
{
    if (cch >= len + 2) {
        s[len - 1] = L'i';
        s[len] = L'B';
        s[len + 1] = 0;
    }
}

// "123 bytes" -> "123 B"
static BOOL bytes_to_b(WCHAR *s, size_t len)
{
    size_t n = wcslen(g_bytes_word);

    if (!n || len < n || wcscmp(s + len - n, g_bytes_word))
        return FALSE;
    s[len - n] = L'B';
    s[len - n + 1] = 0;
    return TRUE;
}

// propsys ordinal 421, PSStrFormatByteSizeW
static void *(WINAPI *FormatByteSize_orig)(ULONGLONG, LPWSTR, DWORD);
static void *WINAPI FormatByteSize_hook(ULONGLONG size, LPWSTR text, DWORD cch)
{
    void *ret = FormatByteSize_orig(size, text, cch);
    size_t len;

    if (!text || !cch)
        return ret;
    len = wcslen(text);
    if (g_config.bytes_as_b && size < 1024 && bytes_to_b(text, len))
        return ret;
    if (g_config.iec && len >= 2 && text[len - 1] == L'B' && is_unit_letter(text[len - 2]))
        add_i(text, len, cch);
    return ret;
}

// propsys ordinal 422, PSStrFormatKBSizeW
static void *(WINAPI *FormatKBSize_orig)(ULONGLONG, LPWSTR, DWORD);
static void *WINAPI FormatKBSize_hook(ULONGLONG size, LPWSTR text, DWORD cch)
{
    void *ret = FormatKBSize_orig(size, text, cch);
    size_t len;

    if (!text || !cch)
        return ret;
    len = wcslen(text);
    if (len >= 2 && text[len - 2] == L'K' && text[len - 1] == L'B')
        add_i(text, len, cch);
    return ret;
}

// propsys's "%s KB" and "%s bytes" templates
static __typeof__(&LoadStringW) LoadStringW_orig;
static int WINAPI LoadStringW_hook(HINSTANCE inst, UINT id, LPWSTR buf, int cch)
{
    int ret = LoadStringW_orig(inst, id, buf, cch);
    WCHAR *p = buf;

    if (!ret || inst != g_propsys || cch == 0)
        return ret;

    // "%s[ |U+00A0][KMGTPE]B" or "%s[ |U+00A0]<bytes word>"
    if (*p++ != L'%' || *p++ != L's')
        return ret;
    if (*p == L' ' || *p == L'\u00A0')
        p++;

    if (g_config.bytes_as_b && *g_bytes_word && !wcscmp(p, g_bytes_word)) {
        p[0] = L'B';
        p[1] = 0;
        return (int)(p + 1 - buf);
    }
    if (g_config.iec && is_unit_letter(p[0]) && p[1] == L'B' && !p[2] && cch >= p + 4 - buf) {
        p[1] = L'i';
        p[2] = L'B';
        p[3] = 0;
        return (int)(p + 3 - buf);
    }
    return ret;
}

// Formats 1 byte and keeps the unit: "1 bytes" -> "bytes".
static void learn_bytes_word(void *format_byte_size)
{
    WCHAR s[64] = L"", *p = s;

    ((void *(WINAPI *)(ULONGLONG, LPWSTR, DWORD))format_byte_size)(1, s, ARRAYSIZE(s));
    while (*p >= L'0' && *p <= L'9')
        p++;
    if (*p == L' ' || *p == L'\u00A0')
        p++;
    if (p != s && *p && wcslen(p) < ARRAYSIZE(g_bytes_word) && wcscmp(p, L"B"))
        wcscpy_s(g_bytes_word, ARRAYSIZE(g_bytes_word), p);
}

enum hook_result units_install_kb(const wchar_t *feature, HMODULE storage,
                                  const DWORD rva[SYM_COUNT])
{
    return hooks_install_one(feature,
                             symbol_address(storage, rva, SYM_GETFORMATFORDISPLAYFLAGS),
                             GetFormatForDisplayFlags_hook, &GetFormatForDisplayFlags_orig);
}

void units_init(void)
{
    void *fmt_byte, *fmt_kb;

    g_propsys = LoadLibraryExW(L"propsys.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (g_config.units == FILE_UNITS_ADAPTIVE) {
        hooks_install_one(L"MB/GB formatting", win_proc(g_propsys, "PSFormatForDisplayAlloc"),
                          PSFormatForDisplayAlloc_hook, &PSFormatForDisplayAlloc_orig);
        hooks_install_one(L"legacy MB/GB formatting", win_proc(g_propsys, "PSFormatForDisplay"),
                          PSFormatForDisplay_hook, &PSFormatForDisplay_orig);
    }

    if (g_config.iec || g_config.bytes_as_b) {
        fmt_byte = win_proc(g_propsys, MAKEINTRESOURCEA(421));
        fmt_kb = win_proc(g_propsys, MAKEINTRESOURCEA(422));
        if (g_config.bytes_as_b && fmt_byte)
            learn_bytes_word(fmt_byte);
        hooks_install_one(L"byte units", fmt_byte, FormatByteSize_hook, &FormatByteSize_orig);
        if (g_config.iec)
            hooks_install_one(L"KB units", fmt_kb, FormatKBSize_hook, &FormatKBSize_orig);
        hooks_install_one(L"unit resources", win_kernel_export("LoadStringW"),
                          LoadStringW_hook, &LoadStringW_orig);
    }
}
