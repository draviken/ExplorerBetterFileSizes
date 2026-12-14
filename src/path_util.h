#pragma once

#include <windows.h>

// Removes the \\?\ or \\?\UNC\ native path prefix in place.
void strip_native_prefix(WCHAR *path);

// Final path (following links), without the \\?\ prefix. Caller frees.
WCHAR *resolve_final_path(const WCHAR *path);
