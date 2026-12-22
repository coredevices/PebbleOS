/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define SF32LB58_HPSYS_AON_CR1_OFFSET   0x0004
#define SF32LB58_HPSYS_AON_ACR_OFFSET   0x000c
#define SF32LB58_HPSYS_AON_ISSR_OFFSET  0x0028
#define SF32LB58_HPSYS_AON_GTIMR_OFFSET 0x0030

/* Register bit definitions */

#define HPSYS_AON_CR1_GTIM_EN PBL_BIT(31)

#define HPSYS_AON_ACR_HXT48_REQ PBL_BIT(1)
#define HPSYS_AON_ACR_HXT48_RDY PBL_BIT(31)

#define HPSYS_AON_ISSR_HP2LP_REQ PBL_BIT(0)
#define HPSYS_AON_ISSR_LP_ACTIVE PBL_BIT(5)
