// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "explorer/folder_properties.h"

#include <propsys.h>
#include <propvarutil.h>

#include "explorer/shell_props.h"
#include "symbols/symbols.h"

static _Thread_local BOOL tl_in_item_getvalue_size;

static HRESULT (WINAPI *Item_GetValue_orig)(void *, const void *, int, const PROPERTYKEY *, PROPVARIANT *, int *);
static HRESULT WINAPI Item_GetValue_hook(void *self, const void *item, int mode, const PROPERTYKEY *key,
                                         PROPVARIANT *pv, int *state)
{
    BOOL prev = tl_in_item_getvalue_size;
    HRESULT ret;

    tl_in_item_getvalue_size = is_size_key(key);
    ret = Item_GetValue_orig(self, item, mode, key, pv, state);
    tl_in_item_getvalue_size = prev;
    return ret;
}

#define GIPTYPE_EXTRACT 0 // extract unless cached and clean

static HRESULT (HOOK_THISCALL *GetItemProperty_orig)(void *, void *, const void *, int, const PROPERTYKEY *, int *, PROPVARIANT *);
static HRESULT HOOK_THISCALL GetItemProperty_hook(void *self, void *store, const void *item, int type,
                                                  const PROPERTYKEY *key, int *dirty, PROPVARIANT *pv)
{
    HRESULT ret = GetItemProperty_orig(self, store, item, type, key, dirty, pv);

    // On a cache miss Item_GetValue takes the size from WIN32_FIND_DATA,
    // which has none for folders. Extract it instead, through _GetSize.
    if (!tl_in_item_getvalue_size || type == GIPTYPE_EXTRACT ||
        (SUCCEEDED(ret) && !(dirty && *dirty)) || !is_size_key(key))
        return ret;

    PropVariantClear(pv);
    ret = GetItemProperty_orig(self, store, item, GIPTYPE_EXTRACT, key, NULL, pv);
    if (SUCCEEDED(ret) && dirty)
        *dirty = 0;
    return ret;
}

enum hook_result folder_properties_install(const wchar_t *feature, HMODULE storage,
                                           const DWORD rva[SYM_COUNT])
{
    // Item_GetValue sets tl_in_item_getvalue_size, which GetItemProperty reads.
    const struct hook_spec properties[] = {
        { symbol_address(storage, rva, SYM_ITEM_GETVALUE), Item_GetValue_hook, &Item_GetValue_orig },
        { symbol_address(storage, rva, SYM_GETITEMPROPERTY), GetItemProperty_hook, &GetItemProperty_orig },
    };
    return hooks_install(feature, properties, ARRAYSIZE(properties));
}
