// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp
//
// Native path handling based on Transmission's libtransmission/file-win32.cc:
// https://github.com/transmission/transmission/blob/f2aeb11b0733957d8d77d7038daa3ae88442dd5b/libtransmission/file-win32.cc
// Copyright (C) Mnemosyne LLC; used under GPL-3.0-only.

#include "path_util.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

void strip_native_prefix(WCHAR *path)
{
    if (!wcsncmp(path, L"\\\\?\\UNC\\", 8))
        memmove(path + 2, path + 8, (wcslen(path + 8) + 1) * sizeof *path);
    else if (!wcsncmp(path, L"\\\\?\\", 4))
        memmove(path, path + 4, (wcslen(path + 4) + 1) * sizeof *path);
}

WCHAR *resolve_final_path(const WCHAR *path)
{
    HANDLE h;
    DWORD n;
    WCHAR *buf = NULL;

    h = CreateFileW(path, FILE_READ_EA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;

    n = GetFinalPathNameByHandleW(h, NULL, 0, 0);
    if (n && (buf = malloc(n * sizeof *buf)) &&
        GetFinalPathNameByHandleW(h, buf, n, 0) == n - 1) {
        strip_native_prefix(buf);
    } else {
        free(buf);
        buf = NULL;
    }
    CloseHandle(h);
    return buf;
}
