/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32L5_DAC_CR_OFFSET      0x0000
#define STM32L5_DAC_DHR12R1_OFFSET 0x0008
#define STM32L5_DAC_DHR12R2_OFFSET 0x0014
#define STM32L5_DAC_MCR_OFFSET     0x003c

/* The fields of channel 2 are those of channel 1, 16 bits up */
#define DAC_CHANNEL_SHIFT 16U

#define DAC_CR_EN1   PBL_BIT(0)
#define DAC_CR_HFSEL PBL_BIT(15)

#define DAC_MCR_MODE1_MASK PBL_GENMASK(2, 0)
/* Driving its pin through the buffer, and the peripherals on the chip */
#define DAC_MCR_MODE_PIN_CHIP_BUFFERED 1U

#define DAC_DHR12_MAX 4095U
