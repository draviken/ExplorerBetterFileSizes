// ExplorerBetterFileSizes
// Copyright (C) 2026 draviken
// SPDX-License-Identifier: GPL-3.0-only
//
// Portions adapted from "Better file sizes in Explorer details" (v1.6) by m417z:
// https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp

#include "explorer/shell_props.h"

const PROPERTYKEY PKEY_SIZE = {
    { 0xB725F130, 0x47EF, 0x101A, { 0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC } }, 12
};

BOOL is_size_key(const PROPERTYKEY *key)
{
    return key->pid == PKEY_SIZE.pid && IsEqualGUID(&key->fmtid, &PKEY_SIZE.fmtid);
}
