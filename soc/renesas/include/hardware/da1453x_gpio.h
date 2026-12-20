/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define DA1453X_GPIO_DATA_OFFSET       0x00U
#define DA1453X_GPIO_SET_DATA_OFFSET   0x02U
#define DA1453X_GPIO_RESET_DATA_OFFSET 0x04U
#define DA1453X_GPIO_MODE_OFFSET(pin)  (0x06U + 2U * (pin))

#define GPIO_MODE_PID_MASK      PBL_GENMASK(4, 0)
#define GPIO_MODE_PID_GPIO      0U
#define GPIO_MODE_PUPD_MASK     PBL_GENMASK(9, 8)
#define GPIO_MODE_PUPD_INPUT    0U
#define GPIO_MODE_PUPD_PULLUP   1U
#define GPIO_MODE_PUPD_PULLDOWN 2U
#define GPIO_MODE_PUPD_OUTPUT   3U
