/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/msgq.h>
#include <pbl/kernel/thread.h>

#include <pebble/applib/app_exit_reason.h>
#include <pebble/applib/platform.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/process_management/launch_config.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/wakeup.h>

// Used to identify invalid or system app when using app_bank calls
#define INVALID_BANK_ID    ~0
#define SYSTEM_APP_BANK_ID (~0 - 1)

typedef enum ProcessRunState {
  ProcessRunState_Running,
  ProcessRunState_GracefullyClosing,
  ProcessRunState_ForceClosing
} ProcessRunState;

typedef struct ProcessContext {
  //! The app metadata structure if this process represents a running application (NULL otherwise).
  //! Describes the static information about the currently running app.
  const PebbleProcessMd *app_md;

  //! The app install id for this process if it represents an application.
  AppInstallId install_id;

  //! The thread running the process.
  struct pbl_thread *task_handle;

  //! The address range the process was loaded into. It is used to
  //! convert physical addresses into relative addresses in order to
  //! assist developers when debugging their apps.
  void *load_start;
  void *load_end;

  //! Calls for the process, which takes them with sys_process_get_call(). A call without a
  //! function asks the process to deinit.
  struct pbl_msgq *to_process_queue;

  //! This bool indicates that we can safely stop and delete the process without causing
  //! any instability to the rest of the system. This is set in both graceful (process closing
  //! and returning) and non-graceful (force closes or crashes) cases. The task itself
  //! is the only task that's allowed to set this to true.
  volatile bool safe_to_kill;

  //! Used to provide the application the method used to launch the application
  AppLaunchReason launch_reason;

  //! The button information that launched the app used to provide the app this information
  ButtonId launch_button;

  //! Used to allow the application to specify the reason it exited
  AppExitReason exit_reason;

  //! Used to provide the application the wakeup_event that launched the application
  WakeupInfo wakeup_info;

  //! What state the process is currently running in. Managed by the app_manager/worker_manager
  ProcessRunState closing_state;

  //! The forced close of this process was requested, so it isn't a crash
  bool kill_requested;

  //! The process returned from its main, so it closed cleanly
  bool exited;

  //! Tells this process apart from earlier ones in the same context
  uint8_t generation;

  //! Arguments passed to the process'. This is a pointer to a struct
  //! that is defined by the application.
  const void *args;

  //! Pointer to a piece of data that we hold on behalf of the process. This makes it so
  //! our first party apps don't have to keep declaring their own statics to hold a pointer
  //! to a struct to represent their app data. Third party apps don't have this issue as their
  //! globals are loaded and unloaded when they start and stop, where the globals for our first
  //! party apps are always present. See app_state_get_user_data/app_state_set_user_data
  void *user_data;
} ProcessContext;

typedef struct ProcessLaunchConfig {
  LaunchConfigCommon common;
  AppInstallId id;
  //! true if we're launching the worker for this app ID, false if we're launching the app.
  bool worker;
  //! true if the previous app should be closed forcefully, false otherwise.
  bool forcefully;
  //! true if the forced close was requested, so it isn't treated as a crash.
  bool kill_requested;
} ProcessLaunchConfig;

//! Init the process manager
void process_manager_init(void);

//! Init the context variables
void process_manager_init_context(ProcessContext *context, const PebbleProcessMd *app_md,
                                  const void *args);

//! Checks if the app referred to by the given AppInstallId is SDK compatible
//! Returns true if it is compatible, false otherwise
//! Shows an error dialog if it is not compatible
bool process_manager_check_SDK_compatible(const AppInstallId id);

//! Request that a process be launched.
//! @param config The launch configuration of the process to launch. Note that this app may not
//! be cached
void process_manager_launch_process(const ProcessLaunchConfig *config);

//! Close the process of @p generation, unless it has already been cleaned up. This is the
//! highest level call which transfers control to the manager of that type of task. That manager
//! will in turn call process_manager_make_process_safe_to_kill/process_manager_process_cleanup If
//! it's an app, this will cause the next app in the system app state machine to automatically get
//! launched. May only be called from the Main task
void process_manager_close_process(PebbleTask task, bool gracefully, uint8_t generation);

//! Generation of the process of @p task, which queued closes of it carry
uint8_t process_manager_get_generation(PebbleTask task);

//! Called from the task itself, as it exits and reenters privileged mode
[[noreturn]] void process_manager_task_exit(void);

//! Prod the given process into exiting. Returns true if it is safe to kill that task and clean it
//! up using
//!  process_manager_process_cleanup
bool process_manager_make_process_safe_to_kill(PebbleTask task, bool gracefully);

//! Setup some required state for processes
void process_manager_process_setup(PebbleTask task);

//! Creates the thread of the App or Worker @p task, confined to its own RAM; @p attr->regions and
//! the user memory bounds are filled in here.
struct pbl_thread *process_manager_thread_create(PebbleTask task, struct pbl_thread_attr *attr);

//! Kills the task and cleans it up. Must only be called if
//! process_manager_make_process_safe_to_kill() returns true.
void process_manager_process_cleanup(PebbleTask task);

//! Clears the metadata of the process of @p task and releases it. Main only.
void process_manager_release_md(PebbleTask task);

//! Copies the UUID of the process of @p task, safe from any task.
//! @return false if no process is running.
bool process_manager_get_uuid(PebbleTask task, Uuid *uuid);

//! Get the args for the current process
const void *process_manager_get_current_process_args(void);

//! Close the current process gracefully on Main, after the calls it queued so far. Only from a
//! syscall of the process.
void process_manager_exit_current_process(void);

//! Wait for the next call queued for the current process.
void process_manager_get_current_process_call(struct pbl_task_call *call);

//! Get the reason the current process was launched
AppLaunchReason process_manager_get_current_process_launch_reason(void);

//! Get the button that launched the current process
ButtonId process_manager_get_current_process_launch_button(void);

//! Get the reason the current process gave for exiting
AppExitReason process_manager_get_current_process_exit_reason(void);

//! Set the reason the current process exits for. Invalid reasons are ignored.
void process_manager_set_current_process_exit_reason(AppExitReason exit_reason);

//! Get the wakeup event that launched the current process
void process_manager_get_current_process_wakeup_info(WakeupInfo *info);

//! Get the metadata of the current process, NULL if none
const PebbleProcessMd *process_manager_get_current_process_md(void);

//! Get the SDK type of the current process, ProcessAppSDKType_System if it has no metadata
ProcessAppSDKType process_manager_get_current_process_sdk_type(void);

//! Get the install id of the current process
AppInstallId process_manager_get_current_process_id(void);

//! Call @p fn on the process' task. A process whose queue stays full for a second is closed.
//! @return false if the call was dropped.
bool process_manager_call(PebbleTask task, pbl_work_call_fn_t fn, void *data);

//! Like process_manager_call(), but drop the call if the queue is full, without closing.
bool process_manager_try_call(PebbleTask task, pbl_work_call_fn_t fn, void *data);

//! Close the process on Main once it handled the calls it queued, dropping its pending calls.
void process_manager_put_kill_process_event(PebbleTask task, bool gracefully);

//! Return true if the current process was compiled with any 2.x SDK
bool process_manager_compiled_with_legacy2_sdk(void);

//! Return true if the current process was compiled with any 3.x SDK
bool process_manager_compiled_with_legacy3_sdk(void);

//! Return true if the current process was built before localtime() included DST in tm_gmtoff
//! and expects tm_gmtoff to hold the standard time offset only
bool process_manager_expects_legacy_tm_gmtoff(void);

//! Returns platform the application was compiled against
//! Use this to test, e.g. if app is Aplite while being executed on Basalt
//! or Basalt while being executed on Emery
PlatformType process_manager_current_platform(void);

//! Check if [buf, buf + num_bytes) lies between lower_bound and the end of task's memory region.
//! lower_bound is used by pbl_syscall_verify_user to ensure that
//! the range doesn't cover the stack frame of the executing syscall
bool process_manager_is_range_in_region(PebbleTask task, const void *buf, size_t num_bytes,
                                        const void *lower_bound);

//! Number of bytes from @p buf to the end of task's memory region, or 0 if buf
//! is not between lower_bound and the end of the region.
size_t process_manager_region_bytes_from(PebbleTask task, const void *buf, const void *lower_bound);

void *process_manager_address_to_offset(PebbleTask task, void *system_address);
