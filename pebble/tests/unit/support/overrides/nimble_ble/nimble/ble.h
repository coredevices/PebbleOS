/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

// The NimBLE address type, for headers that only name it, without the stack.
typedef struct {
  uint8_t type;
  uint8_t val[6];
} ble_addr_t;
