/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <byteswap.h>

#define __LITTLE_ENDIAN __ORDER_LITTLE_ENDIAN__
#define __BIG_ENDIAN    __ORDER_BIG_ENDIAN__
#define __BYTE_ORDER    __BYTE_ORDER__

// From the firmware's heap, as os_free() gives back, which a host C library's would not be
char *pbl_wpa__strdup(const char *s);
#define os_strdup pbl_wpa__strdup

// Configuration files the access point could read, of which there are none
#define fopen pbl_wpa__fopen

// A buffer overrun of the supplicant ends here
#define abort pbl_wpa__abort
