/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

/* PINMUX1, HPSYS */
#define SF32LB58_PINMUX_PAD_SA_OFFSET 0x0000
#define SF32LB58_PINMUX_PAD_SB_OFFSET 0x0050
#define SF32LB58_PINMUX_PAD_PA_OFFSET 0x00a0

/* PINMUX2, LPSYS */
#define SF32LB58_PINMUX_PAD_SC_OFFSET 0x0000
#define SF32LB58_PINMUX_PAD_PB_OFFSET 0x0018

/* Register bit definitions */

#define PINMUX_PAD_FSEL_MASK PBL_GENMASK(3, 0)
#define PINMUX_PAD_PE        PBL_BIT(4)
#define PINMUX_PAD_PS        PBL_BIT(5)
#define PINMUX_PAD_IE        PBL_BIT(6)
#define PINMUX_PAD_IS        PBL_BIT(7)
#define PINMUX_PAD_SR        PBL_BIT(8)
#define PINMUX_PAD_DS_MASK   PBL_GENMASK(10, 9)
