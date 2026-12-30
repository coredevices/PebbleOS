/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define RP2350_PLL_CS_OFFSET        0x0000U
#define RP2350_PLL_PWR_OFFSET       0x0004U
#define RP2350_PLL_FBDIV_INT_OFFSET 0x0008U
#define RP2350_PLL_PRIM_OFFSET      0x000cU

#define PLL_CS_LOCK        PBL_BIT(31)
#define PLL_CS_REFDIV_MASK PBL_GENMASK(5, 0)

#define PLL_PWR_PD        PBL_BIT(0)
#define PLL_PWR_DSMPD     PBL_BIT(2)
#define PLL_PWR_POSTDIVPD PBL_BIT(3)
#define PLL_PWR_VCOPD     PBL_BIT(5)

#define PLL_FBDIV_INT_MASK PBL_GENMASK(11, 0)

#define PLL_PRIM_POSTDIV1_MASK PBL_GENMASK(18, 16)
#define PLL_PRIM_POSTDIV2_MASK PBL_GENMASK(14, 12)
