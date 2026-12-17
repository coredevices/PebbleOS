/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/accel_manager.h>

PBL_WEAK struct pbl_wire_channel accel_shake_chan;
PBL_WEAK struct pbl_wire_channel accel_double_tap_chan;
PBL_WEAK struct pbl_wire_channel accel_motion_backlight_chan;
