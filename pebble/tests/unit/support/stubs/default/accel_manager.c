/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/accel_manager.h>

PBL_WEAK struct observers accel_shake_observers;
PBL_WEAK struct observers accel_double_tap_observers;
PBL_WEAK struct observers accel_motion_backlight_observers;
