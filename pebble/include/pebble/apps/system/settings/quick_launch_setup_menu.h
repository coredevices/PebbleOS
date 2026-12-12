/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/apps/system/settings/quick_launch.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/shell/normal/quick_launch.h>

const PebbleProcessMd *quick_launch_setup_get_app_info(void);
