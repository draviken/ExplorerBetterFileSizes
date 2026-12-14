#pragma once

#include <windows.h>
#include "symbols/symbol_ids.h"

// TRUE if every symbol has a valid address or an explicit "not present" (0).
BOOL symbols_cache_read(const WCHAR *file, const WCHAR *id, HMODULE mod,
                        DWORD rva[SYM_COUNT], unsigned *known);
BOOL symbols_cache_write(const WCHAR *file, const WCHAR *id, const DWORD rva[SYM_COUNT]);

// %LOCALAPPDATA%\ExplorerBetterFileSizes[\file]
BOOL symbols_cache_path(WCHAR path[MAX_PATH], const WCHAR *file);
