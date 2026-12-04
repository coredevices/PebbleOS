/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32G4_PWR_CR1_OFFSET 0x0000
#define STM32G4_PWR_CR5_OFFSET 0x0080

/* Register bit definitions */

#define PWR_CR1_DBP PBL_BIT(8)

#define PWR_CR5_R1MODE PBL_BIT(8)
