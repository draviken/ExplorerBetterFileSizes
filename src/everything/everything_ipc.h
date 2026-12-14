#pragma once

#include <windows.h>

enum everything_query_result {
    EVERYTHING_QUERY_OK,
    EVERYTHING_QUERY_NO_INDEX,
    EVERYTHING_QUERY_UNAVAILABLE,
};

enum everything_query_result everything_ipc_query(const WCHAR *path, ULONGLONG *size);
