/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

// The ports follow each other, A to G
#define PAC55XX_GPIO_PORT_STRIDE 0x0400U

#define PAC55XX_GPIO_MODE_OFFSET 0x0000U
#define PAC55XX_GPIO_IN_OFFSET   0x000cU

#define GPIO_MODE_MASK(pin)  (PBL_GENMASK(1, 0) << (2U * (pin)))
#define GPIO_MODE_PUSH_PULL  1U
#define GPIO_MODE_OPEN_DRAIN 2U
#define GPIO_MODE_INPUT      3U
