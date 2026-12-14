#include "win_util.h"

void *win_proc(HMODULE mod, const char *name)
{
    return mod ? (void *)GetProcAddress(mod, name) : NULL;
}

void *win_kernel_export(const char *name)
{
    void *p = win_proc(GetModuleHandleW(L"kernelbase.dll"), name);
    return p ? p : win_proc(GetModuleHandleW(L"kernel32.dll"), name);
}
