/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define DA1453X_GPREG_SET_FREEZE_OFFSET   0x00U
#define DA1453X_GPREG_RESET_FREEZE_OFFSET 0x02U

#define GPREG_FREEZE_WKUPTIM PBL_BIT(0)
#define GPREG_FREEZE_SWTIM   PBL_BIT(1)
#define GPREG_FREEZE_BLETIM  PBL_BIT(2)
#define GPREG_FREEZE_WDOG    PBL_BIT(3)
#define GPREG_FREEZE_DMA     PBL_BIT(4)
