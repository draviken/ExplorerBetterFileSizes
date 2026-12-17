#include "symbols/symbols_pe.h"

#include <string.h>
#include <wchar.h>

static const IMAGE_NT_HEADERS *nt_headers(HMODULE mod)
{
    const BYTE *base = (const BYTE *)mod;
    return (const IMAGE_NT_HEADERS *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
}

// "<GUID><age>" as symbol servers spell it, and the PDB file name.
BOOL symbols_pe_pdb_id(HMODULE mod, WCHAR id[64], WCHAR pdb[MAX_PATH])
{
    const BYTE *base = (const BYTE *)mod;
    const IMAGE_DATA_DIRECTORY *dir =
        &nt_headers(mod)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const IMAGE_DEBUG_DIRECTORY *d = (const void *)(base + dir->VirtualAddress);
    const struct {
        DWORD signature; // "RSDS"
        GUID guid;
        DWORD age;
        char name[];
    } *cv;
    const char *name;

    for (DWORD i = 0; i < dir->Size / sizeof *d; i++) {
        if (d[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW || !d[i].AddressOfRawData)
            continue;
        cv = (const void *)(base + d[i].AddressOfRawData);
        if (cv->signature != 0x53445352)
            continue;

        swprintf(id, 64, L"%08lX%04X%04X%02X%02X%02X%02X%02X%02X%02X%02X%lX",
                 cv->guid.Data1, cv->guid.Data2, cv->guid.Data3,
                 cv->guid.Data4[0], cv->guid.Data4[1], cv->guid.Data4[2], cv->guid.Data4[3],
                 cv->guid.Data4[4], cv->guid.Data4[5], cv->guid.Data4[6], cv->guid.Data4[7],
                 cv->age);
        name = strrchr(cv->name, '\\');
        name = name ? name + 1 : cv->name;
        return MultiByteToWideChar(CP_UTF8, 0, name, -1, pdb, MAX_PATH) > 1;
    }
    return FALSE;
}

// Is rva a function entry: in an executable section and, if present, the start
// of a .pdata entry? Keeps a bad cache from patching random code in Explorer.
BOOL symbols_pe_rva_valid(HMODULE mod, DWORD rva)
{
    const IMAGE_NT_HEADERS *nt = nt_headers(mod);
    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    BOOL exec = FALSE;

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (rva >= sec[i].VirtualAddress && rva - sec[i].VirtualAddress < sec[i].Misc.VirtualSize)
            exec = (sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
    }
    if (!exec)
        return FALSE;

#ifdef _WIN64
    {
        const IMAGE_DATA_DIRECTORY *dir =
            &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        const RUNTIME_FUNCTION *fn = (const void *)((const BYTE *)mod + dir->VirtualAddress);
        size_t n = dir->Size / sizeof *fn, lo = 0, hi = n;

        while (lo < hi) { // .pdata is sorted
            size_t mid = lo + (hi - lo) / 2;
            if (fn[mid].BeginAddress < rva)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo < n && fn[lo].BeginAddress == rva;
    }
#else
    // x86 does not use .pdata.
    return TRUE;
#endif
}
