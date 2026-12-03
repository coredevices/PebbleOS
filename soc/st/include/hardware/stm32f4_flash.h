/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Embedded flash interface, after the RCC */
#define STM32F4_FLASH_IF_BASE 0x40023c00U

/* Register offsets */

#define STM32F4_FLASH_ACR_OFFSET 0x00

/* ACR */
#define STM32F4_FLASH_ACR_LATENCY_MASK PBL_GENMASK(3, 0)
#define STM32F4_FLASH_ACR_ICEN         PBL_BIT(9)
#define STM32F4_FLASH_ACR_DCEN         PBL_BIT(10)
