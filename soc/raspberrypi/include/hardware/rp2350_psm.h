/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define RP2350_PSM_WDSEL_OFFSET 0x0008U

#define RP2350_PSM_WDSEL_ALL  0x01ffffffU
#define RP2350_PSM_WDSEL_ROSC PBL_BIT(2)
#define RP2350_PSM_WDSEL_XOSC PBL_BIT(3)
#define RP2350_PSM_WDSEL_DEFAULT \
  (RP2350_PSM_WDSEL_ALL & ~(RP2350_PSM_WDSEL_ROSC | RP2350_PSM_WDSEL_XOSC))
