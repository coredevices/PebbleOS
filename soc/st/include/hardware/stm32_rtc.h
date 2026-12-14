/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32_RTC_TR_OFFSET       0x0000
#define STM32_RTC_DR_OFFSET       0x0004
#define STM32_RTC_CR_OFFSET       0x0008
#define STM32_RTC_ISR_OFFSET      0x000c
#define STM32_RTC_PRER_OFFSET     0x0010
#define STM32_RTC_ALRMAR_OFFSET   0x001c
#define STM32_RTC_ALRMBR_OFFSET   0x0020
#define STM32_RTC_WPR_OFFSET      0x0024
#define STM32_RTC_SSR_OFFSET      0x0028
#define STM32_RTC_ALRMASSR_OFFSET 0x0044
#define STM32_RTC_ALRMBSSR_OFFSET 0x0048

#define RTC_TR_SU_MASK  PBL_GENMASK(3, 0)
#define RTC_TR_ST_MASK  PBL_GENMASK(6, 4)
#define RTC_TR_MNU_MASK PBL_GENMASK(11, 8)
#define RTC_TR_MNT_MASK PBL_GENMASK(14, 12)
#define RTC_TR_HU_MASK  PBL_GENMASK(19, 16)
#define RTC_TR_HT_MASK  PBL_GENMASK(21, 20)

#define RTC_DR_DU_MASK  PBL_GENMASK(3, 0)
#define RTC_DR_DT_MASK  PBL_GENMASK(5, 4)
#define RTC_DR_MU_MASK  PBL_GENMASK(11, 8)
#define RTC_DR_MT       PBL_BIT(12)
#define RTC_DR_WDU_MASK PBL_GENMASK(15, 13)
#define RTC_DR_YU_MASK  PBL_GENMASK(19, 16)
#define RTC_DR_YT_MASK  PBL_GENMASK(23, 20)

#define RTC_CR_BYPSHAD PBL_BIT(5)
#define RTC_CR_FMT     PBL_BIT(6)
#define RTC_CR_ALRAE   PBL_BIT(8)
#define RTC_CR_ALRBE   PBL_BIT(9)
#define RTC_CR_ALRAIE  PBL_BIT(12)
#define RTC_CR_ALRBIE  PBL_BIT(13)

#define RTC_ISR_ALRAWF PBL_BIT(0)
#define RTC_ISR_ALRBWF PBL_BIT(1)
#define RTC_ISR_INITF  PBL_BIT(6)
#define RTC_ISR_INIT   PBL_BIT(7)
#define RTC_ISR_ALRAF  PBL_BIT(8)
#define RTC_ISR_ALRBF  PBL_BIT(9)

/* The alarm time and date fields, of alarms A and B, are those of TR and DR, the date shifted up
 * by 24 */
#define RTC_ALRMAR_DU_MASK PBL_GENMASK(27, 24)
#define RTC_ALRMAR_DT_MASK PBL_GENMASK(29, 28)
#define RTC_ALRMAR_MSK2    PBL_BIT(15)
#define RTC_ALRMAR_MSK3    PBL_BIT(23)
#define RTC_ALRMAR_MSK4    PBL_BIT(31)

/* The sub-second fields, of alarms A and B */
#define RTC_ALRMSSR_SS_MASK     PBL_GENMASK(14, 0)
#define RTC_ALRMSSR_MASKSS_MASK PBL_GENMASK(27, 24)
#define RTC_ALRMSSR_MASKSS_ALL  15U

#define RTC_SSR_SS_MASK PBL_GENMASK(15, 0)

#define RTC_PRER_PREDIV_S_MASK PBL_GENMASK(14, 0)
#define RTC_PRER_PREDIV_A_MASK PBL_GENMASK(22, 16)

#define RTC_WPR_KEY1 0xcaU
#define RTC_WPR_KEY2 0x53U
#define RTC_WPR_LOCK 0xffU
