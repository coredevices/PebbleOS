/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define RP2350_IO_BANK0_GPIO_STATUS_OFFSET(pin) ((pin) * 8U)
#define RP2350_IO_BANK0_GPIO_CTRL_OFFSET(pin)   (((pin) * 8U) + 4U)
#define RP2350_IO_BANK0_INTR_OFFSET(reg)        (0x0230U + ((reg) * 4U))
#define RP2350_IO_BANK0_PROC0_INTE_OFFSET(reg)  (0x0248U + ((reg) * 4U))
#define RP2350_IO_BANK0_PROC0_INTS_OFFSET(reg)  (0x0278U + ((reg) * 4U))

#define IO_BANK0_GPIO_CTRL_FUNCSEL_MASK PBL_GENMASK(4, 0)
#define IO_BANK0_GPIO_CTRL_FUNCSEL_SIO  5U

#define IO_BANK0_INT_LEVEL_LOW  PBL_BIT(0)
#define IO_BANK0_INT_LEVEL_HIGH PBL_BIT(1)
#define IO_BANK0_INT_EDGE_LOW   PBL_BIT(2)
#define IO_BANK0_INT_EDGE_HIGH  PBL_BIT(3)
#define IO_BANK0_INT_EDGES      (IO_BANK0_INT_EDGE_LOW | IO_BANK0_INT_EDGE_HIGH)
#define IO_BANK0_INT_ALL        0x0fU
#define IO_BANK0_INT_SHIFT(pin) (((pin) % 8U) * 4U)
