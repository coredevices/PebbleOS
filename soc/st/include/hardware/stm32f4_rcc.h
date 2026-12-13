/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32F4_RCC_CR_OFFSET      0x00
#define STM32F4_RCC_PLLCFGR_OFFSET 0x04
#define STM32F4_RCC_CFGR_OFFSET    0x08
#define STM32F4_RCC_CIR_OFFSET     0x0c
/* AHB1, AHB2, AHB3, a gap, APB1 and APB2, one word each */
#define STM32F4_RCC_ENR_OFFSET(n)     (0x30 + 4 * (n))
#define STM32F4_RCC_BDCR_OFFSET       0x70
#define STM32F4_RCC_PLLI2SCFGR_OFFSET 0x84
#define STM32F4_RCC_DCKCFGR_OFFSET    0x8c

/* Register bit definitions */

#define RCC_CR_HSION    PBL_BIT(0)
#define RCC_CR_HSIRDY   PBL_BIT(1)
#define RCC_CR_HSEON    PBL_BIT(16)
#define RCC_CR_HSEBYP   PBL_BIT(18)
#define RCC_CR_CSSON    PBL_BIT(19)
#define RCC_CR_PLLON    PBL_BIT(24)
#define RCC_CR_PLLRDY   PBL_BIT(25)
#define RCC_CR_PLLI2SON PBL_BIT(26)

#define RCC_PLLCFGR_PLLM_MASK  PBL_GENMASK(5, 0)
#define RCC_PLLCFGR_PLLN_MASK  PBL_GENMASK(14, 6)
#define RCC_PLLCFGR_PLLP_MASK  PBL_GENMASK(17, 16)
#define RCC_PLLCFGR_PLLSRC_HSE PBL_BIT(22)
#define RCC_PLLCFGR_PLLQ_MASK  PBL_GENMASK(27, 24)

#define RCC_CFGR_SW_MASK    PBL_GENMASK(1, 0)
#define RCC_CFGR_SWS_MASK   PBL_GENMASK(3, 2)
#define RCC_CFGR_SWS_HSI    0U
#define RCC_CFGR_SWS_PLL    2U
#define RCC_CFGR_HPRE_MASK  PBL_GENMASK(7, 4)
#define RCC_CFGR_PPRE1_MASK PBL_GENMASK(12, 10)
#define RCC_CFGR_PPRE2_MASK PBL_GENMASK(15, 13)
#define RCC_CFGR_I2SSRC     PBL_BIT(23)

#define RCC_PLLI2SCFGR_N_MASK PBL_GENMASK(14, 6)
#define RCC_PLLI2SCFGR_R_MASK PBL_GENMASK(30, 28)

#define RCC_APB1ENR_PWREN PBL_BIT(28)

/* BDCR, in the backup domain */
#define RCC_BDCR_LSEON       PBL_BIT(0)
#define RCC_BDCR_LSERDY      PBL_BIT(1)
#define RCC_BDCR_LSEBYP      PBL_BIT(2)
#define RCC_BDCR_RTCSEL_MASK PBL_GENMASK(9, 8)
#define RCC_BDCR_RTCSEL_LSE  1U
#define RCC_BDCR_RTCEN       PBL_BIT(15)

#define RCC_DCKCFGR_TIMPRE PBL_BIT(24)

/* Internal RC oscillator */
#define STM32F4_HSI_HZ 16000000U
