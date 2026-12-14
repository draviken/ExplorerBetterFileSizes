#pragma once

#include <windows.h>
#include "symbols/symbol_ids.h"

// Downloads the PDB if needed and fills rva[]; missing symbols stay 0.
BOOL symbols_pdb_discover(HMODULE mod, const WCHAR *id, const WCHAR *pdb, DWORD rva[SYM_COUNT]);
