#include "symbols/symbols_pdb.h"

#include "log.h"
#include "symbols/symbols.h"
#include "symbols/symbols_pe.h"

#include <dbghelp.h>
#include <winhttp.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Typed GetProcAddress, for DLLs only UpdateSymbols loads.
#define IMPORT(mod, fn) \
    __typeof__(&fn) p##fn = (__typeof__(&fn))(void (*)(void))GetProcAddress(mod, #fn)

static BOOL http_download(const WCHAR *url, const WCHAR *dest)
{
    HMODULE wh = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    IMPORT(wh, WinHttpCrackUrl);
    IMPORT(wh, WinHttpOpen);
    IMPORT(wh, WinHttpSetTimeouts);
    IMPORT(wh, WinHttpConnect);
    IMPORT(wh, WinHttpOpenRequest);
    IMPORT(wh, WinHttpSendRequest);
    IMPORT(wh, WinHttpReceiveResponse);
    IMPORT(wh, WinHttpQueryHeaders);
    IMPORT(wh, WinHttpReadData);
    IMPORT(wh, WinHttpCloseHandle);
    WCHAR host[256], path[2048];
    URL_COMPONENTS uc = {
        .dwStructSize = sizeof uc,
        .lpszHostName = host, .dwHostNameLength = 256,
        .lpszUrlPath = path, .dwUrlPathLength = 2048,
    };
    HINTERNET ses = NULL, con = NULL, req = NULL;
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD status = 0, len = sizeof status, n, written;
    static BYTE buf[64 * 1024];
    BOOL ok = FALSE;

    if (!pWinHttpCrackUrl || !pWinHttpOpen || !pWinHttpSetTimeouts || !pWinHttpConnect ||
        !pWinHttpOpenRequest || !pWinHttpSendRequest || !pWinHttpReceiveResponse ||
        !pWinHttpQueryHeaders || !pWinHttpReadData || !pWinHttpCloseHandle)
        goto out;
    if (!pWinHttpCrackUrl(url, 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        dbg(L"symbols: not an https URL: %ls", url);
        goto out;
    }

    ses = pWinHttpOpen(L"ExplorerBetterFileSizes", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses || !pWinHttpSetTimeouts(ses, 10000, 10000, 30000, 60000))
        goto out;
    con = pWinHttpConnect(ses, host, uc.nPort, 0);
    req = con ? pWinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
    if (!req ||
        !pWinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !pWinHttpReceiveResponse(req, NULL) ||
        !pWinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX))
        goto out;
    if (status != 200) {
        dbg(L"symbols: HTTP %lu for %ls", status, url);
        goto out;
    }

    file = CreateFileW(dest, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        goto out;
    for (;;) {
        if (!pWinHttpReadData(req, buf, sizeof buf, &n))
            goto out;
        if (!n)
            break;
        if (!WriteFile(file, buf, n, &written, NULL) || written != n)
            goto out;
    }
    ok = TRUE;
out:
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
        if (!ok)
            DeleteFileW(dest);
    }
    if (req) pWinHttpCloseHandle(req);
    if (con) pWinHttpCloseHandle(con);
    if (ses) pWinHttpCloseHandle(ses);
    if (wh) FreeLibrary(wh);
    return ok;
}

// Succeeds if the PDB loaded, even with functions missing: saving that keeps
// Explorer from asking for this build again.
BOOL symbols_pdb_discover(HMODULE mod, const WCHAR *id, const WCHAR *pdb, DWORD rva[SYM_COUNT])
{
    HMODULE dh = LoadLibraryExW(L"dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    IMPORT(dh, SymSetOptions);
    IMPORT(dh, SymInitializeW);
    IMPORT(dh, SymLoadModuleExW);
    IMPORT(dh, SymFromNameW);
    IMPORT(dh, SymCleanup);
    HANDLE proc = (HANDLE)(ULONG_PTR)0xEBF5; // any unique value; no real process
    WCHAR dir[MAX_PATH] = L"", file[MAX_PATH] = L"", url[1024], image[MAX_PATH];
    union {
        SYMBOL_INFOW info;
        BYTE space[sizeof(SYMBOL_INFOW) + 1024 * sizeof(WCHAR)];
    } sym;
    DWORD64 base;
    BOOL ok = FALSE;

    memset(rva, 0, SYM_COUNT * sizeof *rva);
    if (!pSymSetOptions || !pSymInitializeW || !pSymLoadModuleExW || !pSymFromNameW || !pSymCleanup)
        goto out;

    GetTempPathW(MAX_PATH, dir);
    wcscat_s(dir, MAX_PATH, L"ebfs-");
    wcscat_s(dir, MAX_PATH, id);
    CreateDirectoryW(dir, NULL);
    swprintf(file, MAX_PATH, L"%ls\\%ls", dir, pdb);
    swprintf(url, 1024, L"https://msdl.microsoft.com/download/symbols/%ls/%ls/%ls", pdb, id, pdb);
    if (!http_download(url, file))
        goto out;

    // No SYMOPT_UNDNAME: lookups use decorated names.
    pSymSetOptions(SYMOPT_EXACT_SYMBOLS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
    if (!pSymInitializeW(proc, dir, FALSE))
        goto out;
    GetModuleFileNameW(mod, image, MAX_PATH);
    base = pSymLoadModuleExW(proc, NULL, image, NULL, 0x10000000, 0, NULL, 0);
    for (int i = 0; base && i < SYM_COUNT; i++) {
        memset(&sym, 0, sizeof sym);
        sym.info.SizeOfStruct = sizeof sym.info;
        sym.info.MaxNameLen = 1024;
        if (pSymFromNameW(proc, symbols_pdb_name(i), &sym.info) ||
            (symbols_pdb_alt_name(i) && pSymFromNameW(proc, symbols_pdb_alt_name(i), &sym.info)))
            rva[i] = (DWORD)(sym.info.Address - base);
        if (rva[i] && !symbols_pe_rva_valid(mod, rva[i])) {
            dbg(L"symbols: %ls at %lX is not a function start, ignored", symbols_name(i), rva[i]);
            rva[i] = 0;
        }
    }
    pSymCleanup(proc);
    ok = base != 0;
out:
    if (*file)
        DeleteFileW(file);
    if (*dir)
        RemoveDirectoryW(dir);
    if (dh)
        FreeLibrary(dh);
    return ok;
}
