/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/time.h>

#include <pebble/apps/system/launcher/default/launcher.h>
#include <pebble/process_management/pebble_process_md.h>

#define RETURN_TIMEOUT_TICKS (5 * PBL_TICK_HZ)

const PebbleProcessMd *launcher_menu_app_get_app_info(void);
