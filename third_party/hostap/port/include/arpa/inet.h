/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/byteorder.h>

#define htons(v) PBL_CPU_TO_BE16(v)
#define ntohs(v) PBL_CPU_TO_BE16(v)
#define htonl(v) PBL_CPU_TO_BE32(v)
#define ntohl(v) PBL_CPU_TO_BE32(v)
