/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32L5_FLASH_ACR_OFFSET 0x0000

/* Register bit definitions */

#define FLASH_ACR_LATENCY_MASK PBL_GENMASK(3, 0)

/* The wait states HCLK at 110 MHz needs, in range 0 */
#define FLASH_ACR_LATENCY_110MHZ 5U
