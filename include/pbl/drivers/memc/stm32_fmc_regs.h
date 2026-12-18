/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32_FMC_BCR_OFFSET(b) (0x0000 + 0x8 * (b))
#define STM32_FMC_BTR_OFFSET(b) (0x0004 + 0x8 * (b))

#define FMC_BCR_MBKEN      PBL_BIT(0)
#define FMC_BCR_MUXEN      PBL_BIT(1)
#define FMC_BCR_MTYP_MASK  PBL_GENMASK(3, 2)
#define FMC_BCR_MTYP_SRAM  0U
#define FMC_BCR_MTYP_PSRAM 1U
#define FMC_BCR_MTYP_NOR   2U
#define FMC_BCR_MWID_MASK  PBL_GENMASK(5, 4)
#define FMC_BCR_FACCEN     PBL_BIT(6)
#define FMC_BCR_BURSTEN    PBL_BIT(8)
#define FMC_BCR_WAITPOL    PBL_BIT(9)
#define FMC_BCR_WAITCFG    PBL_BIT(11)
#define FMC_BCR_WREN       PBL_BIT(12)
#define FMC_BCR_WAITEN     PBL_BIT(13)
#define FMC_BCR_CBURSTRW   PBL_BIT(19)

// STM32H7: bank 1 control register only
#define FMC_BCR1_BMAP_MASK PBL_GENMASK(25, 24)
#define FMC_BCR1_BMAP_SWAP 1U
#define FMC_BCR1_FMCEN     PBL_BIT(31)

#define FMC_BTR_ADDSET_MASK  PBL_GENMASK(3, 0)
#define FMC_BTR_ADDHLD_MASK  PBL_GENMASK(7, 4)
#define FMC_BTR_DATAST_MASK  PBL_GENMASK(15, 8)
#define FMC_BTR_BUSTURN_MASK PBL_GENMASK(19, 16)
#define FMC_BTR_CLKDIV_MASK  PBL_GENMASK(23, 20)
#define FMC_BTR_DATLAT_MASK  PBL_GENMASK(27, 24)
