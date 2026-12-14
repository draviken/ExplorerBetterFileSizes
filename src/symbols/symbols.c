#include "symbols/symbols.h"

#include "app.h"
#include "log.h"
#include "symbols/symbols_cache.h"
#include "symbols/symbols_pe.h"
#include "symbols/symbols_pdb.h"

#include <string.h>
#include <wchar.h>

static const struct {
    const WCHAR *key;   // in symbols.ini
    const WCHAR *name;  // decorated, in the PDB
    const WCHAR *alt;   // older builds' name, or NULL
} syms[SYM_COUNT] = {
    [SYM_GETSIZE] = { L"CFSFolder::_GetSize",
        L"?_GetSize@CFSFolder@@KAJPEAV1@PEFBU_ITEMID_CHILD@@PEFBUIDFOLDER@@PEAUtagPROPVARIANT@@@Z",
        NULL },
    [SYM_PREPARE] = { L"CRecursiveFolderOperation::Prepare",
        L"?Prepare@CRecursiveFolderOperation@@QEAAJXZ",
        NULL },
    [SYM_DO] = { L"CRecursiveFolderOperation::Do",
        L"?Do@CRecursiveFolderOperation@@UEAAJXZ",
        NULL },
    [SYM_ITEM_GETVALUE] = { L"CDefCollection::Item_GetValue",
        L"?Item_GetValue@CDefCollection@@UEAAJPEBUtagITEMKEY@@W4VALUE_ACCESS_MODE@@AEBU_tagpropertykey@@PEAUtagPROPVARIANT@@PEAW4VALUE_STATE@@@Z",
        L"?Item_GetValue@CDefCollection@@UEAAJPEBUtagITEMKEY@@W4tagACCESS_MODE@@AEBU_tagpropertykey@@PEAUtagPROPVARIANT@@PEAW4tagVALUE_STATE@@@Z" },
    [SYM_GETITEMPROPERTY] = { L"CDefCollection::_GetItemProperty",
        L"?_GetItemProperty@CDefCollection@@AEAAJPEAUIItemStore@@PEBUtagITEMKEY@@W4GIPTYPE@@AEBU_tagpropertykey@@PEAHPEAUtagPROPVARIANT@@@Z",
        NULL },
    [SYM_MAPCOLUMNTOSCID] = { L"CFSFolder::MapColumnToSCID",
        L"?MapColumnToSCID@CFSFolder@@UEAAJIPEAU_tagpropertykey@@@Z",
        NULL },
    [SYM_GETDETAILSEX] = { L"CFSFolder::GetDetailsEx",
        L"?GetDetailsEx@CFSFolder@@UEAAJPEFBU_ITEMID_CHILD@@PEBU_tagpropertykey@@PEAUtagVARIANT@@@Z",
        NULL },
    [SYM_COMPAREIDS] = { L"CFSFolder::CompareIDs",
        L"?CompareIDs@CFSFolder@@UEAAJ_JPEFBU_ITEMIDLIST_RELATIVE@@1@Z",
        NULL },
    [SYM_GETFORMATFORDISPLAYFLAGS] = { L"CFSFolder::GetFormatForDisplayFlags",
        L"?GetFormatForDisplayFlags@CFSFolder@@UEAAJAEBU_tagpropertykey@@PEAW4PROPDESC_FORMAT_FLAGS@@@Z",
        NULL },
};

const WCHAR *symbols_name(int id)
{
    return syms[id].key;
}

const WCHAR *symbols_pdb_name(int id)
{
    return syms[id].name;
}

const WCHAR *symbols_pdb_alt_name(int id)
{
    return syms[id].alt;
}

BOOL symbols_load(HMODULE storage, DWORD rva[SYM_COUNT], unsigned *known)
{
    WCHAR id[64], pdb[MAX_PATH], file[MAX_PATH];

    memset(rva, 0, SYM_COUNT * sizeof *rva);
    *known = 0;
    if (!symbols_pe_pdb_id(storage, id, pdb)) {
        dbg(L"symbols: windows.storage.dll has no PDB id");
        return FALSE;
    }
    if (!symbols_cache_path(file, L"symbols.ini") ||
        !symbols_cache_read(file, id, storage, rva, known)) {
        dbg(L"symbols: no complete entry for windows.storage.dll %ls", id);
        return FALSE;
    }
    return TRUE;
}

HANDLE symbols_request_update(void)
{
    WCHAR exe[MAX_PATH], dll[MAX_PATH], cmd[3 * MAX_PATH];
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;

    GetSystemDirectoryW(exe, MAX_PATH);
    wcscat_s(exe, MAX_PATH, L"\\rundll32.exe");
    GetModuleFileNameW(g_self, dll, MAX_PATH);
    swprintf(cmd, 3 * MAX_PATH, L"\"%ls\" \"%ls\",UpdateSymbols", exe, dll);

    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                        NULL, NULL, &si, &pi))
        return NULL;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

// ---- Only in rundll32 from here on

// NULL on success, else why not.
static const WCHAR *update(void)
{
    HMODULE mod = LoadLibraryExW(L"windows.storage.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    WCHAR id[64], pdb[MAX_PATH], dir[MAX_PATH], file[MAX_PATH];
    DWORD rva[SYM_COUNT];
    unsigned known;

    if (!mod || !symbols_pe_pdb_id(mod, id, pdb))
        return L"Cannot read the PDB id of windows.storage.dll.";
    if (!symbols_cache_path(dir, NULL) || !symbols_cache_path(file, L"symbols.ini"))
        return L"%LOCALAPPDATA% is not set.";

    if (symbols_cache_read(file, id, mod, rva, &known))
        return NULL;

    if (!symbols_pdb_discover(mod, id, pdb, rva))
        return L"Cannot get symbols for this build of windows.storage.dll "
               L"from the Microsoft symbol server (msdl.microsoft.com).";

    CreateDirectoryW(dir, NULL);
    if (!symbols_cache_write(file, id, rva))
        return L"Cannot write %LOCALAPPDATA%\\ExplorerBetterFileSizes\\symbols.ini.";
    dbg(L"symbols: saved windows.storage.dll %ls", id);
    // Symbol discovery succeeded even if a particular feature is unavailable.
    // Only the feature installer knows which settings require which symbols.
    return NULL;
}

// rundll32 ExplorerBetterFileSizes.dll,UpdateSymbols [/v]
// One run at a time. /v shows failures in a message box.
void CALLBACK UpdateSymbolsW(HWND hwnd, HINSTANCE inst, LPWSTR cmdline, int show)
{
    BOOL verbose = cmdline && wcsstr(cmdline, L"/v");
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\ExplorerBetterFileSizes.UpdateSymbols");
    const WCHAR *err;

    (void)inst; (void)show;
    if (!mutex)
        ExitProcess(1);
    DWORD waited = WaitForSingleObject(mutex, INFINITE);
    if (waited != WAIT_OBJECT_0 && waited != WAIT_ABANDONED) {
        CloseHandle(mutex);
        ExitProcess(1);
    }

    err = update();
    if (err) {
        dbg(L"symbols: %ls", err);
        if (verbose)
            MessageBoxW(hwnd, err, L"ExplorerBetterFileSizes", MB_ICONWARNING);
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    ExitProcess(err ? 1 : 0); // rundll32 /wait callers can detect update failures
}
