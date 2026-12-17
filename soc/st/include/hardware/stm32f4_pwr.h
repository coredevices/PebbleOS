/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32F4_PWR_CR_OFFSET 0x00

/* Register bit definitions */

#define PWR_CR_LPDS       PBL_BIT(0)
#define PWR_CR_PDDS       PBL_BIT(1)
#define PWR_CR_DBP        PBL_BIT(8)
#define PWR_CR_FPDS       PBL_BIT(9)
#define PWR_CR_VOS_MASK   PBL_GENMASK(15, 14)
#define PWR_CR_VOS_SCALE1 3U
