#include "runtime.h"

#include "MinHook.h"

#include "app.h"
#include "config.h"
#include "everything/everything_open.h"
#include "explorer/folder_properties.h"
#include "explorer/folder_size.h"
#include "explorer/folder_views.h"
#include "explorer/sorting.h"
#include "explorer/units.h"
#include "feature_plan.h"
#include "hooks.h"
#include "log.h"
#include "symbols/symbols.h"

// The initial install and the symbol-update callback can overlap. Keep
// MinHook group installation and feature state changes in one sequence.
static SRWLOCK install_lock = SRWLOCK_INIT;
static struct feature_state storage_features[FEATURE_COUNT];

static void log_storage_features(unsigned known)
{
    for (int i = 0; i < FEATURE_COUNT; i++) {
        const struct feature_state *state = &storage_features[i];
        if (state->status == FEATURE_DISABLED)
            continue;
        dbg(L"features: %ls: %ls", feature_specs[i].name, feature_status_name(state->status));
        if (state->status == FEATURE_BLOCKED) {
            enum feature_id parent = feature_specs[i].prerequisite;
            dbg(L"  requires %ls", feature_specs[parent].name);
        }
        for (int sym = 0; sym < SYM_COUNT; sym++) {
            if (state->missing & SYMBOL_BIT(sym))
                dbg(L"  %ls: %ls", symbols_name(sym),
                    known & SYMBOL_BIT(sym) ? L"absent" : L"not resolved");
        }
    }
}

static enum hook_result install_storage_feature(enum feature_id id, HMODULE storage,
                                                const DWORD rva[SYM_COUNT])
{
    const wchar_t *name = feature_specs[id].name;

    switch (id) {
    case FEATURE_FOLDER_SIZES:
        return folder_size_install(name, storage, rva);
    case FEATURE_FOLDER_PROPERTIES:
        return folder_properties_install(name, storage, rva);
    case FEATURE_MIXED_SORTING:
        return sorting_install(name, storage, rva);
    case FEATURE_FOLDER_VIEWS:
        return folder_views_install(name);
    case FEATURE_KB:
        return units_install_kb(name, storage, rva);
    case FEATURE_COUNT:
        break;
    }
    return HOOK_FAILED;
}

// Install every requested feature that has its own prerequisites. Incomplete
// caches do not hold back unrelated features. TRUE means discovery is needed.
static BOOL install_storage_features(void)
{
    static HMODULE storage;
    DWORD rva[SYM_COUNT];
    unsigned known = 0, available = 0;

    if (!storage)
        storage = LoadLibraryExW(L"windows.storage.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!storage) {
        dbg(L"features: cannot load windows.storage.dll: %lu", GetLastError());
        for (int i = 0; i < FEATURE_COUNT; i++) {
            if (storage_features[i].status != FEATURE_DISABLED)
                feature_finish(storage_features, i, HOOK_FAILED);
        }
        log_storage_features(0);
        return FALSE;
    }

    symbols_load(storage, rva, &known);
    for (int i = 0; i < SYM_COUNT; i++) {
        if (rva[i])
            available |= SYMBOL_BIT(i);
    }
    for (int i = 0; i < FEATURE_COUNT; i++) {
        if (feature_resolve(storage_features, i, known, available) == FEATURE_READY)
            feature_finish(storage_features, i, install_storage_feature(i, storage, rva));
    }
    log_storage_features(known);
    return features_waiting(storage_features);
}

// The UpdateSymbols process has exited. Retry pending features only; active
// features keep their existing trampolines even if the helper failed.
static void CALLBACK symbols_ready(PTP_CALLBACK_INSTANCE inst, void *process, PTP_WAIT wait,
                                   TP_WAIT_RESULT result)
{
    DWORD code = 0;
    if (!GetExitCodeProcess(process, &code))
        dbg(L"symbols: cannot read updater exit code: %lu", GetLastError());
    else if (code)
        dbg(L"symbols: updater failed with exit code %lu", code);
    CloseThreadpoolWait(wait);
    CloseHandle(process);
    AcquireSRWLockExclusive(&install_lock);
    if (install_storage_features())
        dbg(L"symbols: pending features remain off; rerun install.cmd to retry");
    ReleaseSRWLockExclusive(&install_lock);
}

static void init_explorer(void)
{
    HANDLE update;
    PTP_WAIT wait;

    if ((g_config.folder_size_mode != FOLDER_SIZES_DISABLED || g_config.units == FILE_UNITS_KB) &&
        install_storage_features()) {
        // New Windows build: fetch offsets in another process, hook when it exits.
        if ((update = symbols_request_update())) {
            if ((wait = CreateThreadpoolWait(symbols_ready, update, NULL)))
                SetThreadpoolWait(wait, update, NULL);
            else {
                dbg(L"symbols: cannot wait for updater: %lu; restart Explorer after it finishes", GetLastError());
                CloseHandle(update);
            }
        } else {
            dbg(L"symbols: cannot start updater: %lu", GetLastError());
        }
    }

    units_init();
}

void runtime_start(void)
{
    HMODULE pinned;
    MH_STATUS st;

    config_load();
    features_init(storage_features, g_config.folder_size_mode != FOLDER_SIZES_DISABLED,
                  g_config.mix_folders, g_config.units == FILE_UNITS_KB);
    if (g_process == PROC_EVERYTHING && g_config.folder_size_mode != FOLDER_SIZES_EVERYTHING)
        return;

    // Hooks jump into this DLL: never unload it.
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       (const WCHAR *)g_self, &pinned);

    if ((st = MH_Initialize()) != MH_OK) {
        dbg(L"MH_Initialize: %hs", MH_StatusToString(st));
        return;
    }
    AcquireSRWLockExclusive(&install_lock);
    if (g_process == PROC_EVERYTHING)
        everything_open_install();
    else
        init_explorer();
    ReleaseSRWLockExclusive(&install_lock);
}
