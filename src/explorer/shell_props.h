#pragma once

#include <windows.h>
#include <propsys.h>

extern const PROPERTYKEY PKEY_SIZE;

BOOL is_size_key(const PROPERTYKEY *key);
