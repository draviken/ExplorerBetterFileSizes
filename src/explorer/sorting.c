// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "explorer/sorting.h"

#include <oleauto.h>
#include <shobjidl.h>
#include <propsys.h>
#include <propvarutil.h>

#include "config.h"
#include "explorer/shell_props.h"
#include "hooks.h"
#include "symbols/symbols.h"

typedef HRESULT (WINAPI *map_column_to_scid_fn)(void *, UINT, PROPERTYKEY *);
typedef HRESULT (WINAPI *get_details_ex_fn)(void *, PCUITEMID_CHILD, const PROPERTYKEY *, VARIANT *);

static map_column_to_scid_fn map_column_to_scid;
static get_details_ex_fn get_details_ex;

static HRESULT (WINAPI *CompareIDs_orig)(void *, LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE);
static HRESULT WINAPI CompareIDs_hook(void *self, LPARAM column, PCUIDLIST_RELATIVE id1, PCUIDLIST_RELATIVE id2)
{
    PROPERTYKEY key;
    VARIANT v1, v2;
    BOOL ok;
    HRESULT ret;

    if (!id1 || !id2 || !g_config.mix_folders ||
        FAILED(map_column_to_scid(self, (UINT)column, &key)) || !is_size_key(&key))
        return CompareIDs_orig(self, column, id1, id2);

    VariantInit(&v1);
    VariantInit(&v2);
    ok = SUCCEEDED(get_details_ex(self, (PCUITEMID_CHILD)id1, &key, &v1)) && V_VT(&v1) == VT_UI8 &&
         SUCCEEDED(get_details_ex(self, (PCUITEMID_CHILD)id2, &key, &v2)) && V_VT(&v2) == VT_UI8;
    if (!ok)
        ret = CompareIDs_orig(self, column, id1, id2);
    else
        ret = V_UI8(&v1) > V_UI8(&v2) ? 1 : V_UI8(&v1) < V_UI8(&v2) ? 0xFFFF : 0;
    VariantClear(&v1);
    VariantClear(&v2);
    return ret;
}

enum hook_result sorting_install(const wchar_t *feature, HMODULE storage,
                                 const DWORD rva[SYM_COUNT])
{
    map_column_to_scid = (map_column_to_scid_fn)symbol_address(storage, rva, SYM_MAPCOLUMNTOSCID);
    get_details_ex = (get_details_ex_fn)symbol_address(storage, rva, SYM_GETDETAILSEX);
    const struct hook_spec spec = {
        symbol_address(storage, rva, SYM_COMPAREIDS), CompareIDs_hook, &CompareIDs_orig
    };
    return hooks_install(feature, &spec, 1);
}
