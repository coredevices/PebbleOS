/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define PAC55XX_WWDT_CTL_OFFSET   0x0000U
#define PAC55XX_WWDT_CDCTL_OFFSET 0x0004U
#define PAC55XX_WWDT_CTR_OFFSET   0x0008U
#define PAC55XX_WWDT_FLAG_OFFSET  0x000cU
#define PAC55XX_WWDT_CLEAR_OFFSET 0x0010U
#define PAC55XX_WWDT_LOCK_OFFSET  0x0014U

#define WWDT_CTL_EN          PBL_BIT(0)
#define WWDT_CTL_INTEN       PBL_BIT(1)
#define WWDT_CTL_RSTEN       PBL_BIT(2)
#define WWDT_CTL_CLKSEL_ROSC PBL_BIT(3)
#define WWDT_CTL_CLKDIV_MASK PBL_GENMASK(7, 4)
#define WWDT_CTL_CLKDIV_MAX  15U

#define WWDT_CDCTL_CDV_MASK    PBL_GENMASK(15, 0)
#define WWDT_CDCTL_WINDOW_MASK PBL_GENMASK(31, 16)

#define WWDT_FLAG_RSTF PBL_BIT(1)

// The registers can be written, or only read
#define WWDT_LOCK_WRITE 0x55aa6699U
#define WWDT_LOCK_READ  0x55aa6698U
