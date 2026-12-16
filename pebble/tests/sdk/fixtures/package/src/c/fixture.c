/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fixture.h"

// Not static, or the compiler reads them when it compiles.
int g_fixture_value = 42;
int *g_fixture_values[] = {&g_fixture_value};

int fixture_value(void) {
  return *g_fixture_values[0];
}
