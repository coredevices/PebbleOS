/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define SF32LB58_HPSYS_CFG_RTC_TR_OFFSET  0x0018
#define SF32LB58_HPSYS_CFG_RTC_DR_OFFSET  0x001c
#define SF32LB58_HPSYS_CFG_CAU2_CR_OFFSET 0x0024
#define SF32LB58_HPSYS_CFG_SYSCR_OFFSET   0x0074

/* Register bit definitions */

#define HPSYS_CFG_CAU2_CR_HPBG_VDDPSW_EN PBL_BIT(0)
#define HPSYS_CFG_CAU2_CR_HPBG_EN        PBL_BIT(1)

#define HPSYS_CFG_SYSCR_WDT1_REBOOT PBL_BIT(0)
