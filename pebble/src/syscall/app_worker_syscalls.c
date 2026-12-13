/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <pebble/applib/app_worker.h>
#include <pebble/core/event_loop.h>
#include <pebble/popups/switch_worker_ui.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/ui/modals/modal_manager.h>

static bool prv_worker_is_current_apps(const Uuid *worker_uuid) {
  Uuid app_uuid;
  return process_manager_get_uuid(PebbleTask_App, &app_uuid) && uuid_equal(worker_uuid, &app_uuid);
}

// ---------------------------------------------------------------------------------------------------------------
// Determine if the worker for the current app is running
PBL_SYSCALL(bool, sys_app_worker_is_running) {
  Uuid worker_uuid;
  if (!process_manager_get_uuid(PebbleTask_Worker, &worker_uuid)) {
    return false;
  }
  return prv_worker_is_current_apps(&worker_uuid);
}

// ---------------------------------------------------------------------------------------------------------------
// Display the confirmation dialog for switching into the worker
static void prv_switch_worker(void *data) {
  AppInstallId install_id = (AppInstallId)(intptr_t)data;

  WindowStack *window_stack = modal_manager_get_window_stack(ModalPriorityGeneric);
  switch_worker_confirm(install_id, false /* do not set as default */, window_stack);
}

// Launch the worker for the current app
PBL_SYSCALL(AppWorkerResult, sys_app_worker_launch) {
  AppInstallId install_id = app_manager_get_task_context()->install_id;

  // Make sure there is a worker for this app
  if (!app_manager_get_task_context()->app_md->has_worker) {
    return APP_WORKER_RESULT_NO_WORKER;
  }

  // Is there a worker already running?
  Uuid worker_uuid;
  if (process_manager_get_uuid(PebbleTask_Worker, &worker_uuid)) {
    if (prv_worker_is_current_apps(&worker_uuid)) {
      return APP_WORKER_RESULT_ALREADY_RUNNING;
    }

    // We have to get confirmation first that it is OK to launch the new worker
    launcher_task_add_callback(prv_switch_worker, (void *)(intptr_t)install_id);
    return APP_WORKER_RESULT_ASKING_CONFIRMATION;
  }

  worker_manager_put_launch_worker_event(install_id);
  worker_manager_set_default_install_id(install_id);
  return APP_WORKER_RESULT_SUCCESS;
}

// ---------------------------------------------------------------------------------------------------------------
// Kill the worker for the current app
PBL_SYSCALL(AppWorkerResult, sys_app_worker_kill) {
  Uuid worker_uuid;
  if (!process_manager_get_uuid(PebbleTask_Worker, &worker_uuid)) {
    return APP_WORKER_RESULT_NOT_RUNNING;
  }
  if (!prv_worker_is_current_apps(&worker_uuid)) {
    return APP_WORKER_RESULT_DIFFERENT_APP;
  }

  process_manager_put_kill_process_event(PebbleTask_Worker, true /*graceful*/);
  return APP_WORKER_RESULT_SUCCESS;
}

// ---------------------------------------------------------------------------------------------------------------
// Launch the app for the current worker
PBL_SYSCALL(void, sys_launch_app_for_worker) {
  if (from_user && pebble_task_get_current() != PebbleTask_Worker) {
    pbl_syscall_fail();
  }

  app_manager_put_launch_app_event(&(AppLaunchEventConfig){
    .id = worker_manager_get_task_context()->install_id,
    .common.reason = APP_LAUNCH_WORKER,
  });
}
