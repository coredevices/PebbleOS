/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/animation/original.h>

PBL_WEAK const AnimationOriginalScheduler *animation_get_original_scheduler(void) {
  return nullptr;
}
