/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define RP2350_PADS_BANK0_GPIO_OFFSET(pin) (0x0004U + ((pin) * 4U))

#define PADS_BANK0_GPIO_SLEWFAST   PBL_BIT(0)
#define PADS_BANK0_GPIO_SCHMITT    PBL_BIT(1)
#define PADS_BANK0_GPIO_PDE        PBL_BIT(2)
#define PADS_BANK0_GPIO_PUE        PBL_BIT(3)
#define PADS_BANK0_GPIO_DRIVE_MASK PBL_GENMASK(5, 4)
#define PADS_BANK0_GPIO_DRIVE_2MA  0U
#define PADS_BANK0_GPIO_DRIVE_4MA  1U
#define PADS_BANK0_GPIO_DRIVE_8MA  2U
#define PADS_BANK0_GPIO_DRIVE_12MA 3U
#define PADS_BANK0_GPIO_IE         PBL_BIT(6)
#define PADS_BANK0_GPIO_OD         PBL_BIT(7)
#define PADS_BANK0_GPIO_ISO        PBL_BIT(8)
