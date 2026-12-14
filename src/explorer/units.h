#pragma once

#include <windows.h>
#include "hooks.h"
#include "symbols/symbol_ids.h"

void units_init(void);
enum hook_result units_install_kb(const wchar_t *feature, HMODULE storage,
                                  const DWORD rva[SYM_COUNT]);
