/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32L5_PWR_CR1_OFFSET 0x0000
#define STM32L5_PWR_CR2_OFFSET 0x0004
#define STM32L5_PWR_SR2_OFFSET 0x0014

/* Register bit definitions */

#define PWR_CR1_DBP        PBL_BIT(8)
#define PWR_CR1_VOS_MASK   PBL_GENMASK(10, 9)
#define PWR_CR1_VOS_RANGE0 0U

#define PWR_CR2_IOSV PBL_BIT(9)
#define PWR_CR2_USV  PBL_BIT(10)

#define PWR_SR2_VOSF PBL_BIT(10)
