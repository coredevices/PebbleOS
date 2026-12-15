/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32F4_ADC_SR_OFFSET    0x0000
#define STM32F4_ADC_CR1_OFFSET   0x0004
#define STM32F4_ADC_CR2_OFFSET   0x0008
#define STM32F4_ADC_SMPR1_OFFSET 0x000c
#define STM32F4_ADC_SMPR2_OFFSET 0x0010
#define STM32F4_ADC_SQR1_OFFSET  0x002c
#define STM32F4_ADC_SQR3_OFFSET  0x0034
#define STM32F4_ADC_DR_OFFSET    0x004c

// Common registers, from the base of the ADC block
#define STM32F4_ADC_CCR_OFFSET 0x0304

#define ADC_SR_EOC PBL_BIT(1)

#define ADC_CR2_ADON    PBL_BIT(0)
#define ADC_CR2_SWSTART PBL_BIT(30)

#define ADC_SMPR_SMP_BITS 3U
#define ADC_SMPR_SMP_MAX  7U

#define ADC_SQR3_SQ1_MASK PBL_GENMASK(4, 0)

#define ADC_DR_DATA_MASK PBL_GENMASK(11, 0)

#define ADC_CCR_ADCPRE_MASK PBL_GENMASK(17, 16)
#define ADC_CCR_VBATE       PBL_BIT(22)
#define ADC_CCR_TSVREFE     PBL_BIT(23)
