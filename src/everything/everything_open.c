// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "everything/everything_open.h"

#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "hooks.h"
#include "win_util.h"

// ---- Everything.exe
//
// Everything opens folders on its UI thread, and the new Explorer window asks
// that thread for folder sizes: a deadlock until the query times out. Open
// them on a new thread. https://voidtools.com/forum/viewtopic.php?p=71433#p71433
struct open_folder {
    PIDLIST_ABSOLUTE folder;
    UINT count;
    DWORD flags;
    PCUITEMID_CHILD items[];
};

static __typeof__(&SHOpenFolderAndSelectItems) SHOpenFolderAndSelectItems_orig;

static DWORD WINAPI open_folder_thread(void *param)
{
    struct open_folder *p = param;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SHOpenFolderAndSelectItems_orig(p->folder, p->count, p->items, p->flags);
    CoUninitialize();
    ILFree(p->folder);
    for (UINT i = 0; i < p->count; i++)
        ILFree((LPITEMIDLIST)p->items[i]);
    free(p);
    return 0;
}

static BOOL CALLBACK find_everything_window(HWND wnd, LPARAM found)
{
    static const WCHAR prefix[] = L"EVERYTHING_TASKBAR_NOTIFICATION";
    WCHAR cls[64];

    if (GetClassNameW(wnd, cls, ARRAYSIZE(cls)) && !_wcsnicmp(cls, prefix, ARRAYSIZE(prefix) - 1)) {
        *(BOOL *)found = TRUE;
        return FALSE;
    }
    return TRUE;
}

static HRESULT WINAPI SHOpenFolderAndSelectItems_hook(PCIDLIST_ABSOLUTE folder, UINT count,
                                                      PCUITEMID_CHILD_ARRAY items, DWORD flags)
{
    BOOL ui_thread = FALSE;
    struct open_folder *p;
    HANDLE thread;

    EnumThreadWindows(GetCurrentThreadId(), find_everything_window, (LPARAM)&ui_thread);
    if (!ui_thread || !(p = calloc(1, sizeof *p + count * sizeof *p->items)))
        return SHOpenFolderAndSelectItems_orig(folder, count, items, flags);

    p->folder = ILClone(folder);
    p->count = count;
    p->flags = flags;
    for (UINT i = 0; i < count; i++)
        p->items[i] = ILClone((PCUIDLIST_RELATIVE)items[i]);

    thread = CreateThread(NULL, 0, open_folder_thread, p, 0, NULL);
    if (thread)
        CloseHandle(thread);
    else
        open_folder_thread(p);
    return S_OK;
}

enum hook_result everything_open_install(void)
{
    HMODULE shell32 = LoadLibraryExW(L"shell32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);

    return hooks_install_one(L"Everything deadlock fix",
                             win_proc(shell32, "SHOpenFolderAndSelectItems"),
                             SHOpenFolderAndSelectItems_hook, &SHOpenFolderAndSelectItems_orig);
}
