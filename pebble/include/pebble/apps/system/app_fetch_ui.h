/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/process_management/app_install_types.h>
#include <pebble/process_management/launch_config.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/wakeup.h>

typedef struct AppFetchUIArgs {
  LaunchConfigCommon common;
  WakeupInfo wakeup_info;
  AppInstallId app_id;
  bool forcefully;     //!< whether to launch forcefully or not
  bool kill_requested; //!< whether the forced close was requested
} AppFetchUIArgs;

//! Used to launch the app_fetch_ui application
const PebbleProcessMd *app_fetch_ui_get_app_info(void);
