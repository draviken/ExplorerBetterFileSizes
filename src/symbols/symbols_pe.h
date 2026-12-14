#pragma once

#include <windows.h>

BOOL symbols_pe_pdb_id(HMODULE mod, WCHAR id[64], WCHAR pdb[MAX_PATH]);
BOOL symbols_pe_rva_valid(HMODULE mod, DWORD rva);
