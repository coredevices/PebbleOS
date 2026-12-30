/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

// Ring oscillator, 20 MHz untrimmed, which runs everything out of reset
#define PAC55XX_ROSC_HZ 20000000U
// Trimmed RC oscillator
#define PAC55XX_CLKREF_HZ 4000000U

#define PAC55XX_SCC_CCSCTL_OFFSET    0x0000U
#define PAC55XX_SCC_CCSPLLCTL_OFFSET 0x0004U

#define PAC55XX_SCC_PXMUXSEL_OFFSET(port) (0x000cU + 4U * (port))
#define PAC55XX_SCC_PXPUEN_OFFSET(port)   (0x0028U + 4U * (port))
#define PAC55XX_SCC_PXPDEN_OFFSET(port)   (0x0044U + 4U * (port))
#define PAC55XX_SCC_PXDS_OFFSET(port)     (0x0060U + 4U * (port))

#define SCC_CCSCTL_FRCLKMUXSEL_MASK   PBL_GENMASK(1, 0)
#define SCC_CCSCTL_FRCLKMUXSEL_ROSC   0U
#define SCC_CCSCTL_FRCLKMUXSEL_CLKREF 1U
#define SCC_CCSCTL_FRCLKMUXSEL_EXTCLK 3U
#define SCC_CCSCTL_ROSCEN             PBL_BIT(2)
#define SCC_CCSCTL_SCLKMUXSEL         PBL_BIT(4)
#define SCC_CCSCTL_PCLKDIV_MASK       PBL_GENMASK(18, 16)
#define SCC_CCSCTL_ACLKDIV_MASK       PBL_GENMASK(22, 20)
#define SCC_CCSCTL_HCLKDIV_MASK       PBL_GENMASK(26, 24)
#define SCC_CCSCTL_USAMODE            PBL_BIT(28)

#define SCC_CCSPLLCTL_PLLEN          PBL_BIT(0)
#define SCC_CCSPLLCTL_PLLBP          PBL_BIT(1)
#define SCC_CCSPLLCTL_PLLOUTDIV_MASK PBL_GENMASK(3, 2)
#define SCC_CCSPLLCTL_PLLINDIV_MASK  PBL_GENMASK(7, 4)
#define SCC_CCSPLLCTL_PLLFBDIV_MASK  PBL_GENMASK(21, 8)
#define SCC_CCSPLLCTL_PLLLOCK        PBL_BIT(24)

#define SCC_PXMUXSEL_MASK(pin) (PBL_GENMASK(2, 0) << (4U * (pin)))
#define SCC_PXDS_DS_MASK(pin)  (PBL_GENMASK(2, 0) << (4U * (pin)))
#define SCC_PXDS_ST(pin)       PBL_BIT(3U + 4U * (pin))
