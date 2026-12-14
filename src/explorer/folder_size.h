#pragma once

#include <windows.h>
#include "hooks.h"
#include "symbols/symbol_ids.h"

enum hook_result folder_size_install(const wchar_t *feature, HMODULE storage,
                                     const DWORD rva[SYM_COUNT]);
