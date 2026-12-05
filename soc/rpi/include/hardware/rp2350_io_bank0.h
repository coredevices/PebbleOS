/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define RP2350_IO_BANK0_GPIO_STATUS_OFFSET(pin) ((pin) * 8U)
#define RP2350_IO_BANK0_GPIO_CTRL_OFFSET(pin)   (((pin) * 8U) + 4U)

#define IO_BANK0_GPIO_CTRL_FUNCSEL_MASK PBL_GENMASK(4, 0)
