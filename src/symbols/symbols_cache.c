#include "symbols/symbols_cache.h"

#include "log.h"
#include "symbols/symbol_cache.h"
#include "symbols/symbols.h"
#include "symbols/symbols_pe.h"

#include <string.h>
#include <wchar.h>

BOOL symbols_cache_path(WCHAR path[MAX_PATH], const WCHAR *file)
{
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);

    if (!n || n >= MAX_PATH)
        return FALSE;
    return !wcscat_s(path, MAX_PATH, L"\\ExplorerBetterFileSizes") &&
           (!file || (!wcscat_s(path, MAX_PATH, L"\\") && !wcscat_s(path, MAX_PATH, file)));
}

// TRUE if every symbol has a valid address or an explicit "not present" (0).
// Completeness describes the cache schema, not feature availability. In
// particular the optional always-KB symbol can be 0 on older Windows builds.
BOOL symbols_cache_read(const WCHAR *file, const WCHAR *id, HMODULE mod,
                        DWORD rva[SYM_COUNT], unsigned *known)
{
    WCHAR v[32];
    *known = 0;

    for (int i = 0; i < SYM_COUNT; i++) {
        uint32_t parsed;
        rva[i] = 0;
        if (!GetPrivateProfileStringW(id, symbols_name(i), L"", v, 32, file))
            continue;
        if (!symbol_rva_parse(v, &parsed)) {
            dbg(L"symbols: malformed %ls=%ls, refresh required", symbols_name(i), v);
            continue;
        }
        rva[i] = parsed;
        if (rva[i] && !symbols_pe_rva_valid(mod, rva[i])) {
            dbg(L"symbols: %ls=%ls is not a function start, ignored", symbols_name(i), v);
            rva[i] = 0;
            continue;
        }
        *known |= SYMBOL_BIT(i);
    }
    return *known == SYMBOLS_ALL;
}

BOOL symbols_cache_write(const WCHAR *file, const WCHAR *id, const DWORD rva[SYM_COUNT])
{
    WCHAR section[4096], *p = section;
    size_t remaining = ARRAYSIZE(section);

    for (int i = 0; i < SYM_COUNT; i++) {
        int n = swprintf(p, remaining, L"%ls=%lX", symbols_name(i), rva[i]);
        if (n < 0 || (size_t)n + 2 > remaining)
            return FALSE;
        p += n + 1;
        remaining -= n + 1;
    }
    *p = 0; // double NUL: publish the complete section in one profile API call
    return WritePrivateProfileSectionW(id, section, file);
}
