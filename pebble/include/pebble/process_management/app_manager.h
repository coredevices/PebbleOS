/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/types.h>

#include <pebble/apps/system/app_fetch_ui.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/launch_config.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/resource/resource.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/wakeup.h>

typedef enum {
  AppTaskCtxIdxLauncher = 0,
  AppTaskCtxIdxApp,
  AppTaskCtxIdxCount,
  AppTaskCtxIdxInvalid = -1,
} AppTaskCtxIdx;

typedef struct AppLaunchConfig {
  LaunchConfigCommon common;
  const PebbleProcessMd *md;
  bool restart;        //!< Allows the current app to be restarted
  bool forcefully;     //!< Causes the current app to be forcefully closed
  bool kill_requested; //!< The forced close was requested, so it isn't a crash
} AppLaunchConfig;

typedef struct AppLaunchEventConfig {
  LaunchConfigCommon common;
  AppInstallId id;
} AppLaunchEventConfig;

// App management functions
void app_manager_init(void);

bool app_manager_is_initialized(void);

void app_manager_start_first_app(void);

bool app_manager_is_first_app_launched(void);

//! Start up a new application with the given metadata. This will kill the currently running app.
//! May only be called from the Main task
bool app_manager_launch_new_app(const AppLaunchConfig *config);

//! Fetch an app's binaries from the phone, on Main. With @p fetch_args, also show the fetch UI,
//! which takes ownership of them.
void app_manager_fetch_app(AppInstallId id, AppFetchUIArgs *fetch_args);

//! Close the currently running app. This will cause the next app in the
//! system app state machine to automatically get launched.
//! May only be called from the Main task
void app_manager_close_current_app(bool gracefully);

//! Stop the current app, and bring up the launcher.
void app_manager_force_quit_to_launcher(void);

//! Sets a minimum run level for app launches that interrupt the current running app. Any app below
//! the specified will be ignored when trying to launch. The minimum run level will be reset to the
//! incoming app whenever an app is launched. This function just allows an app to modify the minimum
//! level between app changes.
void app_manager_set_minimum_run_level(ProcessAppRunLevel run_level);

//! Gets the wakeup info the app was launched with
WakeupInfo app_manager_get_app_wakeup_state(void);

//! @return Whether or not we support an app execution environment for this app.
bool app_manager_is_app_supported(const PebbleProcessMd *md);

// Send App Management Events To The Launcher
///////////////////////////////////////////////////////////////////////////////

//! Launches an app on Main; callable from any task
void app_manager_put_launch_app_event(const AppLaunchEventConfig *config);

// Getters For App Management State
///////////////////////////////////////////////////////////////////////////////

const PebbleProcessMd *app_manager_get_current_app_md(void);

AppInstallId app_manager_get_current_app_id(void);

ProcessContext *app_manager_get_task_context(void);

bool app_manager_is_watchface_running(void);

//! Records, if the current app is a watchface, that it asked for ticks every second. Analytics
//! report it with the watchface's name, also once it exited, until another watchface starts.
void app_manager_record_second_ticks(void);

ResAppNum app_manager_get_current_resource_num(void);

AppLaunchReason app_manager_get_launch_reason(void);

ButtonId app_manager_get_launch_button(void);

void app_manager_get_framebuffer_size(GSize *size);

//! Exit the application. Do some cleanup to make sure things close nicely.
//! Called from the app task
[[noreturn]] void app_task_exit(void);
