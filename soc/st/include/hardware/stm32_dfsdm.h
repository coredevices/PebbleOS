/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Channels and filters, from the base of the block */
#define STM32_DFSDM_CH_OFFSET(n)  (0x0000 + (n) * 0x20)
#define STM32_DFSDM_FLT_OFFSET(n) (0x0100 + (n) * 0x80)

/* Register offsets within a channel */
#define STM32_DFSDM_CHCFGR1_OFFSET 0x0000
#define STM32_DFSDM_CHCFGR2_OFFSET 0x0004

/* Global fields, in the CHCFGR1 of channel 0 */
#define DFSDM_CHCFGR1_DFSDMEN       PBL_BIT(31)
#define DFSDM_CHCFGR1_CKOUTSRC      PBL_BIT(30)
#define DFSDM_CHCFGR1_CKOUTDIV_MASK PBL_GENMASK(23, 16)

#define DFSDM_CHCFGR1_CHINSEL       PBL_BIT(8)
#define DFSDM_CHCFGR1_CHEN          PBL_BIT(7)
#define DFSDM_CHCFGR1_SPICKSEL_MASK PBL_GENMASK(3, 2)
#define DFSDM_CHCFGR1_SITP_MASK     PBL_GENMASK(1, 0)

#define DFSDM_CHCFGR2_DTRBS_MASK PBL_GENMASK(7, 3)

/* Register offsets within a filter */
#define STM32_DFSDM_FLTCR1_OFFSET    0x0000
#define STM32_DFSDM_FLTCR2_OFFSET    0x0004
#define STM32_DFSDM_FLTISR_OFFSET    0x0008
#define STM32_DFSDM_FLTICR_OFFSET    0x000c
#define STM32_DFSDM_FLTFCR_OFFSET    0x0014
#define STM32_DFSDM_FLTRDATAR_OFFSET 0x001c

#define DFSDM_FLTCR1_FAST     PBL_BIT(29)
#define DFSDM_FLTCR1_RCH_MASK PBL_GENMASK(26, 24)
#define DFSDM_FLTCR1_RDMAEN   PBL_BIT(21)
#define DFSDM_FLTCR1_RCONT    PBL_BIT(18)
#define DFSDM_FLTCR1_RSWSTART PBL_BIT(17)
#define DFSDM_FLTCR1_DFEN     PBL_BIT(0)

#define DFSDM_FLTICR_ALL 0xffff000cU

#define DFSDM_FLTFCR_FORD_MASK PBL_GENMASK(31, 29)
#define DFSDM_FLTFCR_FOSR_MASK PBL_GENMASK(25, 16)
#define DFSDM_FLTFCR_IOSR_MASK PBL_GENMASK(7, 0)

/* The data of a conversion, above the channel it comes from */
#define DFSDM_FLTRDATAR_RDATA_SHIFT 8
