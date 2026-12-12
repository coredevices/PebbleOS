/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_bootbit.h"

#include <pbl/util/bits.h>

static uint32_t s_bits;

int bootbit_set(enum bootbit bit) {
  s_bits |= PBL_BIT(bit);
  return 0;
}

int bootbit_clear(enum bootbit bit) {
  s_bits &= ~PBL_BIT(bit);
  return 0;
}

bool bootbit_test(enum bootbit bit) {
  return (s_bits & PBL_BIT(bit)) != 0U;
}

uint32_t fake_bootbit_get(void) {
  return s_bits;
}

void fake_bootbit_reset(void) {
  s_bits = 0U;
}
