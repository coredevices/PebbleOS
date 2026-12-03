/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32G4_FLASH_ACR_OFFSET 0x0000

/* Register bit definitions */

#define FLASH_ACR_LATENCY_MASK PBL_GENMASK(3, 0)
#define FLASH_ACR_PRFTEN       PBL_BIT(8)
#define FLASH_ACR_ICEN         PBL_BIT(9)
#define FLASH_ACR_DCEN         PBL_BIT(10)

/* The wait states HCLK at 170 MHz needs, in range 1 boost mode */
#define FLASH_ACR_LATENCY_170MHZ 4U
