// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#define COBJMACROS
#include "explorer/folder_size.h"

#include <olectl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propsys.h>
#include <propvarutil.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "config.h"
#include "everything/everything.h"
#include "explorer/shell_props.h"
#include "hooks.h"
#include "path_util.h"
#include "size_cache.h"
#include "symbols/symbols.h"

static _Thread_local BOOL tl_in_prepare, tl_in_do, tl_in_getsize;

static struct size_result *cache_lookup(IShellFolder2 *folder, PCUITEMID_CHILD child, int *fresh)
{
    PIDLIST_ABSOLUTE id = NULL;
    UINT len = 0;
    struct size_result *result;

    if (SUCCEEDED(SHGetIDListFromObject((IUnknown *)folder, &id)))
        len = ILGetSize(id);
    result = size_cache_lookup(id, len, child, ILGetSize((PCUIDLIST_RELATIVE)child),
                               GetTickCount(), fresh);
    CoTaskMemFree(id);
    return result;
}

struct walker {
    INamespaceWalkCB2 iface;
    ULONGLONG total;
};

static HRESULT STDMETHODCALLTYPE walker_QueryInterface(INamespaceWalkCB2 *self, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_INamespaceWalkCB) ||
        IsEqualIID(riid, &IID_INamespaceWalkCB2)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

// The walker lives on walk_size's stack.
static ULONG STDMETHODCALLTYPE walker_AddRef(INamespaceWalkCB2 *self) { return 2; }
static ULONG STDMETHODCALLTYPE walker_Release(INamespaceWalkCB2 *self) { return 1; }

static HRESULT STDMETHODCALLTYPE walker_FoundItem(INamespaceWalkCB2 *self, IShellFolder *psf, PCUITEMID_CHILD pidl)
{
    struct walker *w = (struct walker *)self;
    IShellFolder2 *sf2;
    VARIANT v;
    HRESULT hr = IShellFolder_QueryInterface(psf, &IID_IShellFolder2, (void **)&sf2);

    if (FAILED(hr))
        return hr;
    VariantInit(&v);
    if (SUCCEEDED(IShellFolder2_GetDetailsEx(sf2, pidl, &PKEY_SIZE, &v)) && V_VT(&v) == VT_UI8)
        w->total += V_UI8(&v);
    VariantClear(&v);
    IShellFolder2_Release(sf2);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE walker_EnterFolder(INamespaceWalkCB2 *self, IShellFolder *psf, PCUITEMID_CHILD pidl) { return S_OK; }
static HRESULT STDMETHODCALLTYPE walker_LeaveFolder(INamespaceWalkCB2 *self, IShellFolder *psf, PCUITEMID_CHILD pidl) { return S_OK; }
static HRESULT STDMETHODCALLTYPE walker_InitializeProgressDialog(INamespaceWalkCB2 *self, LPWSTR *title, LPWSTR *cancel) { return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE walker_WalkComplete(INamespaceWalkCB2 *self, HRESULT hr) { return S_OK; }

static INamespaceWalkCB2Vtbl walker_vtbl = {
    .QueryInterface = walker_QueryInterface,
    .AddRef = walker_AddRef,
    .Release = walker_Release,
    .FoundItem = walker_FoundItem,
    .EnterFolder = walker_EnterFolder,
    .LeaveFolder = walker_LeaveFolder,
    .InitializeProgressDialog = walker_InitializeProgressDialog,
    .WalkComplete = walker_WalkComplete,
};

static BOOL walk_size(IShellFolder2 *folder, ULONGLONG *size)
{
    struct walker w = { { &walker_vtbl }, 0 };
    INamespaceWalk *walk;
    HRESULT hr = CoCreateInstance(&CLSID_NamespaceWalker, NULL, CLSCTX_INPROC,
                                  &IID_INamespaceWalk, (void **)&walk);

    if (FAILED(hr))
        return FALSE;
    hr = INamespaceWalk_Walk(walk, (IUnknown *)folder,
                             NSWF_DONT_ACCUMULATE_RESULT | NSWF_DONT_TRAVERSE_LINKS, 255,
                             (INamespaceWalkCB *)&w.iface);
    INamespaceWalk_Release(walk);
    *size = w.total;
    return SUCCEEDED(hr);
}

// Caller frees.
static WCHAR *folder_path(IShellFolder2 *folder)
{
    PIDLIST_ABSOLUTE id;
    WCHAR *path = NULL, *p;
    DWORD cch;

    if (FAILED(SHGetIDListFromObject((IUnknown *)folder, &id)))
        return NULL;
    for (cch = MAX_PATH; cch <= 2 * 32768; cch *= 2) {
        if (!(p = realloc(path, cch * sizeof *path)))
            break;
        path = p;
        if (SHGetPathFromIDListEx(id, path, cch, GPFIDL_DEFAULT)) {
            CoTaskMemFree(id);
            strip_native_prefix(path);
            return path;
        }
    }
    CoTaskMemFree(id);
    free(path);
    return NULL;
}

static BOOL folder_size(IShellFolder2 *parent, PCUITEMID_CHILD child, ULONGLONG *size)
{
    IShellFolder2 *folder;
    WCHAR *path;
    BOOL ok = FALSE;

    if (FAILED(IShellFolder2_BindToObject(parent, child, NULL, &IID_IShellFolder2, (void **)&folder)))
        return FALSE;
    if (g_config.folder_size_mode != FOLDER_SIZES_EVERYTHING) {
        ok = walk_size(folder, size);
    } else if ((path = folder_path(folder))) {
        ok = everything_folder_size(path, size);
        free(path);
    }
    IShellFolder2_Release(folder);
    return ok;
}

static HRESULT (WINAPI *GetSize_orig)(void *, PCUITEMID_CHILD, const void *, PROPVARIANT *);
static HRESULT WINAPI GetSize_hook(void *fsfolder, PCUITEMID_CHILD child, const void *idfolder, PROPVARIANT *pv)
{
    HRESULT ret = GetSize_orig(fsfolder, child, idfolder, pv);
    IShellFolder2 *sf;
    struct size_result *e;
    int fresh;

    // Only sizeless items, and never during copy or delete. Not while sizing a
    // folder either: a nested lookup could free e.
    if (tl_in_prepare || tl_in_do || tl_in_getsize || ret != S_OK || pv->vt != VT_EMPTY)
        return ret;
    if (g_config.folder_size_mode == FOLDER_SIZES_DISABLED ||
        (g_config.folder_size_mode == FOLDER_SIZES_SHIFT && GetAsyncKeyState(VK_SHIFT) >= 0))
        return ret;

    if (FAILED(IUnknown_QueryInterface((IUnknown *)fsfolder, &IID_IShellFolder2, (void **)&sf)))
        return S_OK;
    e = cache_lookup(sf, child, &fresh);
    if (e && fresh) {
        tl_in_getsize = TRUE;
        ULONGLONG size;
        e->known = folder_size(sf, child, &size);
        if (e->known)
            e->size = size;
        tl_in_getsize = FALSE;
    }
    if (e && e->known) {
        pv->uhVal.QuadPart = e->size;
        pv->vt = VT_UI8;
    }
    IShellFolder2_Release(sf);
    return S_OK;
}

static HRESULT (HOOK_THISCALL *Prepare_orig)(void *);
static HRESULT HOOK_THISCALL Prepare_hook(void *self)
{
    HRESULT ret;
    BOOL prev = tl_in_prepare;

    tl_in_prepare = TRUE;
    ret = Prepare_orig(self);
    tl_in_prepare = prev;
    return ret;
}

static HRESULT (HOOK_THISCALL *Do_orig)(void *);
static HRESULT HOOK_THISCALL Do_hook(void *self)
{
    HRESULT ret;
    BOOL prev = tl_in_do;

    tl_in_do = TRUE;
    ret = Do_orig(self);
    tl_in_do = prev;
    return ret;
}

enum hook_result folder_size_install(const wchar_t *feature, HMODULE storage,
                                     const DWORD rva[SYM_COUNT])
{
    const struct hook_spec specs[] = {
        { symbol_address(storage, rva, SYM_PREPARE), Prepare_hook, &Prepare_orig },
        { symbol_address(storage, rva, SYM_DO), Do_hook, &Do_orig },
        { symbol_address(storage, rva, SYM_GETSIZE), GetSize_hook, &GetSize_orig },
    };
    return hooks_install(feature, specs, ARRAYSIZE(specs));
}
