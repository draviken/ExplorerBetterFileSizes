#include "log.h"

#include <stdarg.h>
#include <string.h>
#include <wchar.h>

void dbg(const WCHAR *fmt, ...)
{
    WCHAR buf[1024] = L"ExplorerBetterFileSizes: ";
    size_t n = wcslen(buf);
    va_list ap;

    va_start(ap, fmt);
    vswprintf(buf + n, 1024 - n - 1, fmt, ap);
    va_end(ap);
    wcscat_s(buf, 1024, L"\n");
    OutputDebugStringW(buf);
}
