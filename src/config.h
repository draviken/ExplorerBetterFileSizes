#pragma once

#include <windows.h>

enum folder_size_mode {
    FOLDER_SIZES_DISABLED,
    FOLDER_SIZES_EVERYTHING,
    FOLDER_SIZES_SHIFT,
    FOLDER_SIZES_ALWAYS,
};

enum file_size_units {
    FILE_UNITS_DEFAULT,
    FILE_UNITS_ADAPTIVE,
    FILE_UNITS_KB,
};

struct config {
    enum folder_size_mode folder_size_mode;
    BOOL mix_folders;           // mixFilesAndFoldersWhenSortingBySize
    enum file_size_units units; // fileSizeUnits
    BOOL iec;                   // useIecTerms
    BOOL bytes_as_b;            // bytesAsB
};

extern struct config g_config;

void config_load(void);
