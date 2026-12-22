/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define SF32LB58_PMUC_CR_OFFSET      0x0000
#define SF32LB58_PMUC_WER_OFFSET     0x0004
#define SF32LB58_PMUC_WSR_OFFSET     0x0008
#define SF32LB58_PMUC_WCR_OFFSET     0x000c
#define SF32LB58_PMUC_VRET_CR_OFFSET 0x0014
#define SF32LB58_PMUC_LXT_CR_OFFSET  0x001c
#define SF32LB58_PMUC_HXT_CR1_OFFSET 0x004c

/* Register bit definitions */

#define PMUC_CR_SEL_LPCLK PBL_BIT(0)
#define PMUC_CR_HIBER_EN  PBL_BIT(1)

#define PMUC_WER_WDT1 PBL_BIT(1)

#define PMUC_WSR_RTC    PBL_BIT(0)
#define PMUC_WSR_WDT1   PBL_BIT(1)
#define PMUC_WSR_WDT2   PBL_BIT(2)
#define PMUC_WSR_PIN0   PBL_BIT(3)
#define PMUC_WSR_PIN1   PBL_BIT(4)
#define PMUC_WSR_IWDT   PBL_BIT(5)
#define PMUC_WSR_PWRKEY PBL_BIT(6)

#define PMUC_VRET_CR_VBIT_MASK PBL_GENMASK(5, 2)

#define PMUC_LXT_CR_EN          PBL_BIT(0)
#define PMUC_LXT_CR_RSN         PBL_BIT(1)
#define PMUC_LXT_CR_BM_MASK     PBL_GENMASK(5, 2)
#define PMUC_LXT_CR_AMP_BM_MASK PBL_GENMASK(7, 6)
#define PMUC_LXT_CR_CAP_SEL     PBL_BIT(14)
#define PMUC_LXT_CR_RDY         PBL_BIT(31)

#define PMUC_HXT_CR1_BUF_DLL_EN PBL_BIT(5)
