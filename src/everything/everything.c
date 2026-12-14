// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "everything/everything.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "everything/everything_ipc.h"
#include "path_util.h"

static BOOL is_reparse_point(const WCHAR *path)
{
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

static BOOL is_network_path(const WCHAR *path)
{
    WCHAR root[] = { path[0], L':', L'\\', 0 };

    if (path[0] == L'\\' && path[1] == L'\\')
        return TRUE;
    return path[0] && path[1] == L':' && GetDriveTypeW(root) == DRIVE_REMOTE;
}

BOOL everything_folder_size(const WCHAR *path, ULONGLONG *size)
{
    BOOL zero_link;
    WCHAR *real;
    enum everything_query_result r = everything_ipc_query(path, size);

    // Links are indexed with size 0 and their subfolders not at all: ask
    // about the target. Unindexed network folders are slow to resolve.
    zero_link = r == EVERYTHING_QUERY_OK && *size == 0 && is_reparse_point(path);
    if (!zero_link && !(r == EVERYTHING_QUERY_NO_INDEX && !is_network_path(path)))
        return r == EVERYTHING_QUERY_OK;

    real = resolve_final_path(path);
    if (!real)
        return FALSE;
    if (wcscmp(real, path)) {
        r = everything_ipc_query(real, size);
    } else {
        // Links that resolve to themselves (OneDrive) have their real size.
        r = zero_link ? EVERYTHING_QUERY_OK : r;
        if (zero_link)
            *size = 0;
    }
    free(real);
    return r == EVERYTHING_QUERY_OK;
}
