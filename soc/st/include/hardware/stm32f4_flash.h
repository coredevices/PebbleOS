/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32F4_FLASH_ACR_OFFSET 0x00

/* Register bit definitions */

#define FLASH_ACR_LATENCY_MASK PBL_GENMASK(3, 0)
#define FLASH_ACR_PRFTEN       PBL_BIT(8)
#define FLASH_ACR_ICEN         PBL_BIT(9)
#define FLASH_ACR_DCEN         PBL_BIT(10)

/* Wait states for the fastest HCLK, 168 MHz, at any supply voltage */
#define FLASH_ACR_LATENCY_168MHZ 8U
