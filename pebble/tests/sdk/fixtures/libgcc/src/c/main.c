/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble.h>

// Divisions the processor has no instruction for, which the compiler's library does.
static volatile uint64_t s_dividend = 1000000000000ULL;
static volatile uint64_t s_divisor = 1000000ULL;

int main(void) {
  psleep((int)(s_dividend / s_divisor));
}
