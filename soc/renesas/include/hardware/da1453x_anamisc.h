/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define DA1453X_ANAMISC_CLK_REF_SEL_OFFSET   0x00U
#define DA1453X_ANAMISC_CLK_REF_CNT_OFFSET   0x02U
#define DA1453X_ANAMISC_CLK_REF_VAL_L_OFFSET 0x04U
#define DA1453X_ANAMISC_CLK_REF_VAL_H_OFFSET 0x06U

#define ANAMISC_CLK_REF_SEL_REF_CLK_SEL_MASK PBL_GENMASK(1, 0)
#define ANAMISC_CLK_REF_SEL_RC32K            0U
#define ANAMISC_CLK_REF_SEL_RCX              3U
#define ANAMISC_CLK_REF_SEL_REF_CAL_START    PBL_BIT(2)
