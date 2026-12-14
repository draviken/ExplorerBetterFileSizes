// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp
//
// Everything SDK3 IPC protocol portions:
// Copyright (C) 2024 David Carpenter / voidtools
// Licensed under the MIT License; see LICENSES/Everything-SDK-MIT.txt.
// https://www.voidtools.com/forum/viewtopic.php?t=15853

#include "everything/everything_ipc.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define TIMEOUT 1000 // ms, per pipe operation and per query

#define SDK3_GET_FOLDER_SIZE 18
#define SDK3_OK              200
#define SDK3_OK_MORE_DATA    100

struct sdk3_msg {
    DWORD code;
    DWORD size;
};

// Transfers exactly len bytes.
static BOOL pipe_io(HANDLE pipe, HANDLE ev, void *buf, DWORD len, BOOL write)
{
    BYTE *p = buf;

    while (len) {
        OVERLAPPED ov = { .hEvent = ev };
        DWORD n = 0;
        BOOL ok = write ? WriteFile(pipe, p, len, NULL, &ov)
                        : ReadFile(pipe, p, len, NULL, &ov);

        if (!ok && GetLastError() != ERROR_IO_PENDING)
            return FALSE;
        if (WaitForSingleObject(ev, TIMEOUT) != WAIT_OBJECT_0) {
            CancelIo(pipe);
            GetOverlappedResult(pipe, &ov, &n, TRUE); // ov is on our stack
            return FALSE;
        }
        if (!GetOverlappedResult(pipe, &ov, &n, FALSE) || !n)
            return FALSE;
        p += n;
        len -= n;
    }
    return TRUE;
}

// UTF-16 to WTF-8 (lone surrogates kept), so any NTFS name round-trips.
// With out == NULL, only counts.
static DWORD wtf8(const WCHAR *s, BYTE *out)
{
    DWORD n = 0;

    while (*s) {
        uint32_t c = *s++;

        if (c >= 0xD800 && c < 0xDC00 && *s >= 0xDC00 && *s < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (*s++ - 0xDC00);

        if (c < 0x80) {
            if (out) out[n] = (BYTE)c;
            n += 1;
        } else if (c < 0x800) {
            if (out) {
                out[n]     = (BYTE)(0xC0 | c >> 6);
                out[n + 1] = (BYTE)(0x80 | (c & 0x3F));
            }
            n += 2;
        } else if (c < 0x10000) {
            if (out) {
                out[n]     = (BYTE)(0xE0 | c >> 12);
                out[n + 1] = (BYTE)(0x80 | (c >> 6 & 0x3F));
                out[n + 2] = (BYTE)(0x80 | (c & 0x3F));
            }
            n += 3;
        } else {
            if (out) {
                out[n]     = (BYTE)(0xF0 | c >> 18);
                out[n + 1] = (BYTE)(0x80 | (c >> 12 & 0x3F));
                out[n + 2] = (BYTE)(0x80 | (c >> 6 & 0x3F));
                out[n + 3] = (BYTE)(0x80 | (c & 0x3F));
            }
            n += 4;
        }
    }
    return n;
}

// Once connected, any failure means "not indexed", as in the SDK.
static enum everything_query_result query_sdk3(const WCHAR *pipe_name, const WCHAR *path,
                                               ULONGLONG *size)
{
    enum everything_query_result r = EVERYTHING_QUERY_NO_INDEX;
    HANDLE pipe, ev = NULL;
    BYTE *req = NULL;
    DWORD len = wtf8(path, NULL);
    struct sdk3_msg msg = { SDK3_GET_FOLDER_SIZE, len };
    ULONGLONG value;

    pipe = CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                       OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (pipe == INVALID_HANDLE_VALUE)
        return EVERYTHING_QUERY_UNAVAILABLE;

    ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    req = malloc(len ? len : 1);
    if (!ev || !req)
        goto out;
    wtf8(path, req);

    if (!pipe_io(pipe, ev, &msg, sizeof msg, TRUE) ||
        !pipe_io(pipe, ev, req, len, TRUE) ||
        !pipe_io(pipe, ev, &msg, sizeof msg, FALSE))
        goto out;
    if ((msg.code != SDK3_OK && msg.code != SDK3_OK_MORE_DATA) ||
        msg.size != sizeof value ||
        !pipe_io(pipe, ev, &value, sizeof value, FALSE))
        goto out;

    if (value != UINT64_MAX) {
        *size = value;
        r = EVERYTHING_QUERY_OK;
    }
out:
    free(req);
    if (ev)
        CloseHandle(ev);
    CloseHandle(pipe);
    return r;
}

enum everything_query_result everything_ipc_query(const WCHAR *path, ULONGLONG *size)
{
    static const WCHAR *const pipes[] = {
        L"\\\\.\\PIPE\\Everything IPC",
        L"\\\\.\\PIPE\\Everything IPC (1.5a)",
    };
    enum everything_query_result r = EVERYTHING_QUERY_UNAVAILABLE;

    for (size_t i = 0; i < ARRAYSIZE(pipes) && r == EVERYTHING_QUERY_UNAVAILABLE; i++)
        r = query_sdk3(pipes[i], path, size);
    return r;
}
