// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "explorer/folder_views.h"

#include <string.h>
#include <wchar.h>

#include "hooks.h"
#include "win_util.h"

// ---- Folder sizes in other views
//
// Adds System.Size to the property lists of the Tiles and Content views, the
// details pane and the status bar.
// https://github.com/ramensoftware/windhawk-mods/issues/2491#issuecomment-3762519795
struct view_prop_rule {
    const WCHAR *name;
    const WCHAR *subkey;    // under HKCR
    const WCHAR *from;      // "" also matches a missing value
    const WCHAR *to;
};

static const struct view_prop_rule view_props[] = {
    { L"ContentViewModeForBrowse", L"Folder",
      L"prop:~System.ItemNameDisplay;~System.LayoutPattern.PlaceHolder;~System.LayoutPattern.PlaceHolder;~System.LayoutPattern.PlaceHolder;System.DateModified",
      L"prop:~System.ItemNameDisplay;~System.LayoutPattern.PlaceHolder;~System.LayoutPattern.PlaceHolder;~System.LayoutPattern.PlaceHolder;System.DateModified;System.Size" },
    { L"ContentViewModeForSearch", L"Folder",
      L"prop:~System.ItemNameDisplay;System.DateModified;~System.ItemFolderPathDisplay",
      L"prop:~System.ItemNameDisplay;System.DateModified;~System.ItemFolderPathDisplay;System.Size" },
    { L"TileInfo", L"Folder",
      L"prop:System.Title",
      L"prop:System.Title;System.Size" },
    { L"TileInfo", L"Folder",
      L"prop:System.Title;System.HomeGroupSharingStatus",
      L"prop:System.Title;System.HomeGroupSharingStatus;System.Size" },
    { L"PreviewDetails", L"Directory",
      L"prop:System.DateModified;*System.SharedWith;*System.StorageProviderState;*System.OfflineAvailability;*System.OfflineStatus",
      L"prop:System.DateModified;System.Size;System.DateCreated;*System.SharedWith;*System.StorageProviderState;*System.OfflineAvailability;*System.OfflineStatus" },
    { L"StatusBar", L"Directory",
      L"",
      L"prop:~System.StatusBarViewItemCount;~System.Size;~System.StatusBarSelectedItemCount;~System.StatusBarItemAvailability;System.StatusBarStorageProviderError;System.StatusIcons;System.Sync.ItemState;~System.Sync.GlobalActivityMessage;~System.Sync.LastSyncedMessage" },
};

static const struct view_prop_rule *view_prop_find(const WCHAR *name, const WCHAR *from)
{
    for (size_t i = 0; i < ARRAYSIZE(view_props); i++) {
        if (_wcsicmp(name, view_props[i].name))
            continue;
        if (!from || !wcscmp(from, view_props[i].from))
            return &view_props[i];
    }
    return NULL;
}

static const WCHAR *view_prop_replacement(const WCHAR *name, const WCHAR *from)
{
    const struct view_prop_rule *rule = view_prop_find(name, from);
    return rule ? rule->to : NULL;
}

static const WCHAR *view_prop_subkey(const WCHAR *name)
{
    const struct view_prop_rule *rule = view_prop_find(name, NULL);
    return rule ? rule->subkey : NULL;
}

static DWORD view_prop_max_size(const WCHAR *name)
{
    DWORD max = 0;

    for (size_t i = 0; i < ARRAYSIZE(view_props); i++) {
        DWORD n = (DWORD)(wcslen(view_props[i].to) + 1) * sizeof(WCHAR);
        if (!_wcsicmp(name, view_props[i].name) && n > max)
            max = n;
    }
    return max;
}

// Is key HKLM\SOFTWARE\Classes\<subkey> or HKU\<SID>_Classes\<subkey>?
static BOOL is_class_key(HKEY key, const WCHAR *subkey)
{
    static const WCHAR machine[] = L"\\REGISTRY\\MACHINE\\SOFTWARE\\Classes\\";
    static const WCHAR user[] = L"\\REGISTRY\\USER\\";
    static LONG (NTAPI *NtQueryKey)(HANDLE, int, void *, ULONG, ULONG *);
    union {
        struct { ULONG len; WCHAR name[1]; } info; // KEY_NAME_INFORMATION
        BYTE space[sizeof(ULONG) + 512 * sizeof(WCHAR)];
    } buf;
    ULONG size;
    const WCHAR *name, *end, *sep;
    size_t n;

    if (!NtQueryKey)
        NtQueryKey = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryKey");
    // Longer names fail here; they are not ours anyway.
    if (!key || !NtQueryKey || NtQueryKey(key, 3, &buf, sizeof buf, &size) < 0 ||
        size < sizeof(ULONG) || buf.info.len > size - sizeof(ULONG))
        return FALSE;
    name = buf.info.name;
    end = name + buf.info.len / sizeof(WCHAR);

    if ((size_t)(end - name) >= wcslen(machine) && !_wcsnicmp(name, machine, wcslen(machine))) {
        name += wcslen(machine);
    } else if ((size_t)(end - name) >= wcslen(user) && !_wcsnicmp(name, user, wcslen(user))) {
        name += wcslen(user);
        for (sep = name; sep < end && *sep != L'\\'; sep++)
            ;
        if (sep == end || sep - name <= 8 || _wcsnicmp(sep - 8, L"_Classes", 8))
            return FALSE;
        name = sep + 1;
    } else {
        return FALSE;
    }
    n = wcslen(subkey);
    return (size_t)(end - name) == n && !_wcsnicmp(name, subkey, n);
}

static LSTATUS synthesize_value(const WCHAR *to, LPDWORD type, LPBYTE data, LPDWORD cb,
                                DWORD buf_size)
{
    DWORD need = (DWORD)(wcslen(to) + 1) * sizeof(WCHAR);

    if (type)
        *type = REG_SZ;
    if (!data || !cb) {
        if (data) // invalid per the docs
            return ERROR_FILE_NOT_FOUND;
        if (cb)
            *cb = need;
        return ERROR_SUCCESS;
    }
    if (buf_size < need) {
        *cb = need;
        return ERROR_MORE_DATA;
    }
    memcpy(data, to, need);
    *cb = need;
    return ERROR_SUCCESS;
}

static LSTATUS replace_value(const WCHAR *to, LPBYTE data, LPDWORD cb, DWORD buf_size,
                             LSTATUS ret)
{
    DWORD need = (DWORD)(wcslen(to) + 1) * sizeof(WCHAR);

    if (buf_size < need) {
        *cb = need;
        return ERROR_MORE_DATA;
    }
    memcpy(data, to, need);
    *cb = need;
    return ret;
}

static __typeof__(&RegQueryValueExW) RegQueryValueExW_orig;
static LSTATUS WINAPI RegQueryValueExW_hook(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type,
                                            LPBYTE data, LPDWORD cb)
{
    DWORD buf_size = data && cb ? *cb : 0;
    LSTATUS ret = RegQueryValueExW_orig(key, name, reserved, type, data, cb);
    const WCHAR *subkey, *value, *to;

    if ((ret != ERROR_SUCCESS && ret != ERROR_MORE_DATA && ret != ERROR_FILE_NOT_FOUND) ||
        !name || !(subkey = view_prop_subkey(name)))
        return ret;
    if (ret == ERROR_FILE_NOT_FOUND && !(to = view_prop_replacement(name, L"")))
        return ret;
    if (!is_class_key(key, subkey))
        return ret;

    if (ret == ERROR_FILE_NOT_FOUND)
        return synthesize_value(to, type, data, cb, buf_size);

    if (ret == ERROR_MORE_DATA || !data || !cb) {
        // Make the caller's next buffer big enough for the replacement.
        DWORD max = view_prop_max_size(name);
        if (cb && *cb < max)
            *cb = max;
        return ret;
    }

    value = (const WCHAR *)data;
    if (*cb < sizeof(WCHAR) || value[*cb / sizeof(WCHAR) - 1])
        return ret; // not NUL-terminated
    if (!(to = view_prop_replacement(name, value)))
        return ret;
    return replace_value(to, data, cb, buf_size, ret);
}

enum hook_result folder_views_install(const wchar_t *feature)
{
    return hooks_install_one(feature, win_kernel_export("RegQueryValueExW"),
                             RegQueryValueExW_hook, &RegQueryValueExW_orig);
}
