/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define GD32E50X_PMU_CTL0_OFFSET 0x0000U
#define GD32E50X_PMU_CS0_OFFSET  0x0004U

#define PMU_CTL0_BKPWEN PBL_BIT(8)
#define PMU_CTL0_HDEN   PBL_BIT(16)
#define PMU_CTL0_HDS    PBL_BIT(17)

#define PMU_CS0_HDRF  PBL_BIT(16)
#define PMU_CS0_HDSRF PBL_BIT(17)
