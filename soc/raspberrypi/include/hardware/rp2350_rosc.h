/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

// Nominal frequency of the ring oscillator at reset
#define RP2350_ROSC_RESET_HZ 11000000U

#define RP2350_ROSC_CTRL_OFFSET   0x0000U
#define RP2350_ROSC_STATUS_OFFSET 0x001cU

#define ROSC_CTRL_ENABLE_MASK    PBL_GENMASK(23, 12)
#define ROSC_CTRL_ENABLE_DISABLE 0xd1eU
#define ROSC_CTRL_ENABLE_ENABLE  0xfabU

#define ROSC_STATUS_ENABLED PBL_BIT(12)
#define ROSC_STATUS_STABLE  PBL_BIT(31)
