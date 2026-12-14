#pragma once

#include <windows.h>

extern HMODULE g_self;

enum process_kind {
    PROC_OTHER,
    PROC_EXPLORER,
    PROC_EVERYTHING,
    PROC_HELPER,
};

extern enum process_kind g_process;
