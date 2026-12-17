/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>

// Worker management functions
void worker_manager_init(void);

bool worker_manager_launch_new_worker_with_args(const PebbleProcessMd *app_md, const void *args);

void worker_manager_launch_next_worker(AppInstallId previous_worker_install_id);

//! Close the worker and never try to open it again until it is asked to.
void worker_manager_handle_remove_current_worker(void);

void worker_manager_close_current_worker(bool gracefully);

const PebbleProcessMd *worker_manager_get_current_worker_md(void);

AppInstallId worker_manager_get_current_worker_id(void);

ProcessContext *worker_manager_get_task_context(void);

//! Exit the worker. Do some cleanup to make sure things close nicely.
//! Called from the worker task
[[noreturn]] void worker_task_exit(void);

void worker_manager_put_launch_worker_event(AppInstallId id);

//! Published when a worker launch is requested, with its AppInstallId as the data
PBL_WIRE_CHANNEL_DECLARE(worker_launch_chan);

//! Get the AppInstallId of the default worker to launch. Returns INSTALL_ID_INVALID if none set.
AppInstallId worker_manager_get_default_install_id(void);

void worker_manager_set_default_install_id(AppInstallId id);

//! Whether the worker of the current app is running.
bool worker_manager_is_app_worker_running(void);

//! Launch the worker of the current app. Another app's worker is only replaced once the user
//! confirms it.
//! @return 0 if the launch was queued, -ENOENT if the app has no worker, -EALREADY if it is
//! running, or -EINPROGRESS if the user is asked to replace another app's worker.
int worker_manager_launch_app_worker(void);

//! Close the worker of the current app.
//! @return 0 if the close was queued, -ESRCH if no worker runs, or -EPERM if it is another app's.
int worker_manager_kill_app_worker(void);

//! Can be called to enable worker support. Used by the watch-only mode for example
//! to re-enable workers once the battery level recovers
void worker_manager_enable(void);

//! Can be called to disable worker support. Used by the watch-only  mode for example
//! to disable workers when the battery is low. The current worker (if any) will be shut down.
void worker_manager_disable(void);
