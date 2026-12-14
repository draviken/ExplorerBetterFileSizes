#pragma once

#include <windows.h>

void *win_proc(HMODULE mod, const char *name);
void *win_kernel_export(const char *name);
