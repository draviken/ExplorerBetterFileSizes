#include "config.h"

#include "app.h"
#include "log.h"

#include <string.h>
#include <wchar.h>

struct config g_config;

// <dll dir>\file
static void self_path(WCHAR *buf, DWORD cch, const WCHAR *file)
{
    DWORD n = GetModuleFileNameW(g_self, buf, cch);
    WCHAR *slash;

    if (!n || n >= cch || !(slash = wcsrchr(buf, L'\\'))) {
        *buf = 0;
        return;
    }
    slash[1] = 0;
    wcscat_s(buf, cch, file);
}

void config_load(void)
{
    WCHAR file[MAX_PATH], v[32];

    self_path(file, MAX_PATH, L"config.ini");

    GetPrivateProfileStringW(L"config", L"folderSizeMode", L"disabled", v, 32, file);
    g_config.folder_size_mode = !_wcsicmp(v, L"everything")     ? FOLDER_SIZES_EVERYTHING
                              : !_wcsicmp(v, L"scanWithShift") ? FOLDER_SIZES_SHIFT
                              : !_wcsicmp(v, L"scan")          ? FOLDER_SIZES_ALWAYS
                              :                                  FOLDER_SIZES_DISABLED;
    if (g_config.folder_size_mode == FOLDER_SIZES_DISABLED && _wcsicmp(v, L"disabled"))
        dbg(L"config: invalid folderSizeMode=%ls; using disabled", v);

    g_config.mix_folders =
        GetPrivateProfileIntW(L"config", L"mixFilesAndFoldersWhenSortingBySize", 1, file) != 0;

    GetPrivateProfileStringW(L"config", L"fileSizeUnits", L"adaptive", v, 32, file);
    g_config.units = !_wcsicmp(v, L"adaptive") ? FILE_UNITS_ADAPTIVE
                   : !_wcsicmp(v, L"kb")       ? FILE_UNITS_KB
                   :                             FILE_UNITS_DEFAULT;
    if (g_config.units == FILE_UNITS_DEFAULT && _wcsicmp(v, L"system"))
        dbg(L"config: invalid fileSizeUnits=%ls; using system", v);

    g_config.iec = GetPrivateProfileIntW(L"config", L"useIecTerms", 0, file) != 0;
    g_config.bytes_as_b = GetPrivateProfileIntW(L"config", L"bytesAsB", 1, file) != 0;
}
