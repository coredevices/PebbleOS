/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/draw/alloc.h>

PBL_WEAK void graphics_alloc_failed(size_t size) {
  abort();
}
