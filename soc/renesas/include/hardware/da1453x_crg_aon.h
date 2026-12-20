/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define DA1453X_CRG_AON_HWR_CTRL_OFFSET  0x00U
#define DA1453X_CRG_AON_PAD_LATCH_OFFSET 0x0cU
#define DA1453X_CRG_AON_GP_DATA_OFFSET   0x24U

#define CRG_AON_HWR_CTRL_DISABLE_HWR PBL_BIT(0)

#define CRG_AON_PAD_LATCH_EN PBL_BIT(0)

#define CRG_AON_GP_DATA_FORCE_RCX_VREF PBL_BIT(5)
#define CRG_AON_GP_DATA_FORCE_RCX_VDD  PBL_BIT(6)
