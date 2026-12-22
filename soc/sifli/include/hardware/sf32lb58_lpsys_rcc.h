/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define SF32LB58_LPSYS_RCC_RSTR1_OFFSET 0x0000
#define SF32LB58_LPSYS_RCC_RSTR2_OFFSET 0x0004

/* Register bit definitions */

#define LPSYS_RCC_RSTR1_LCPU PBL_BIT(0)

#define LPSYS_RCC_RSTR2_MAC PBL_BIT(4)
