/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define PAC55XX_MEMCTL_MEMCTL_OFFSET    0x0000U
#define PAC55XX_MEMCTL_FLASHLOCK_OFFSET 0x0008U

#define MEMCTL_MEMCTL_WSTATE_MASK  PBL_GENMASK(3, 0)
#define MEMCTL_MEMCTL_MCLKDIV_MASK PBL_GENMASK(7, 4)
#define MEMCTL_MEMCTL_CACHEDIS     PBL_BIT(21)
#define MEMCTL_MEMCTL_MCLKSEL      PBL_BIT(22)

// Unlocks writes to MEMCTL
#define MEMCTL_FLASHLOCK_MEMCTL 0xd513b490U
