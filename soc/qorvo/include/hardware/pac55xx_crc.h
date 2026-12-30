/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define PAC55XX_CRC_CTL_OFFSET  0x0000U
#define PAC55XX_CRC_DIN_OFFSET  0x0004U
#define PAC55XX_CRC_SEED_OFFSET 0x0008U
#define PAC55XX_CRC_OUT_OFFSET  0x000cU

#define CRC_CTL_POLYSEL_MASK   PBL_GENMASK(1, 0)
#define CRC_CTL_POLYSEL_CCITT  0U
#define CRC_CTL_POLYSEL_IBM    1U
#define CRC_CTL_POLYSEL_DALLAS 2U
#define CRC_CTL_DATAWIDTH_8    PBL_BIT(2)
#define CRC_CTL_OUTREF         PBL_BIT(3)
#define CRC_CTL_INREF          PBL_BIT(4)

#define CRC_OUT_MASK PBL_GENMASK(15, 0)
