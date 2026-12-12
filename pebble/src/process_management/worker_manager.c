/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/core/event_loop.h>
#include <pebble/observers/observers.h>
#include <pebble/process_management/process_loader.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/process_runtime.h>
#include <pebble/process_management/worker_manager.h>

// Pebble stuff
#include "process_heap.h"

#include <pbl/kernel/assert.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/memory_segment.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_init.h>
#include <pebble/popups/crashed_ui.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/light.h>
#include <pebble/services/speaker/speaker_service.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/shell/prefs.h>
#include <pebble/syscall/syscall.h>

// FreeRTOS stuff

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(CONFIG_SHELL) && defined(CONFIG_APP_INSTALL)
#include <pbl/shell/shell.h>
#endif

#define MAX_TO_WORKER_EVENTS 8
static ProcessContext s_worker_task_context;
static void *s_worker_stack_top;
static PBL_MSGQ_DEFINE(s_to_worker_event_queue, sizeof(PebbleEvent), MAX_TO_WORKER_EVENTS);

extern char __WORKER_RAM__[];
extern char __WORKER_RAM_end__[];

//! Used by the "pebble gdb" command to locate the loaded worker in memory.
void *volatile g_worker_load_address;

typedef struct NextWorker {
  const PebbleProcessMd *md;
  const void *args;
} NextWorker;

static NextWorker s_next_worker;

static bool s_workers_enabled = true;

static AppInstallId s_last_worker_crashed_install_id;
static time_t s_last_worker_crash_timestamp;
static bool s_worker_crash_relaunches_disabled;

// ---------------------------------------------------------------------------------------------
void worker_manager_init(void) {
}

// ---------------------------------------------------------------------------------------------
// This is the wrapper function for the worker. It's not allowed to return as it's the top frame on
// the stack created for the application.
static void prv_worker_task_main(void *entry_point) {
  // Init worker state variables
  worker_state_init();
  task_init();

  // about to start the worker in earnest. No longer safe to kill.
  s_worker_task_context.safe_to_kill = false;

  // Read what the runtime needs while still privileged: these are kernel variables
  const PebbleProcessMd *app_md = s_worker_task_context.app_md;
  void *stack_top = s_worker_stack_top;

#ifdef CONFIG_USERSPACE
  // Enter unprivileged mode!
  if (app_md->is_unprivileged) {
    pbl_user_mode_enter();
  }
#endif

  process_runtime_run(app_md, PebbleTask_Worker, entry_point, stack_top);

  // Clean up after the worker.  Remember to put only non-critical cleanup here,
  // as the worker may crash or otherwise misbehave. If something really needs to
  // be cleaned up, make it so the kernel can do it on the worker's behalf and put
  // the call at the bottom of prv_worker_cleanup.
  worker_state_deinit();

  sys_exit();
}

//! Heap locking function for our app heap. Our process heaps don't actually
//! have to be locked because they're the sole property of the process and no
//! other tasks should be touching it. All this function does is verify that
//! this condition is met before continuing without locking.
static void prv_heap_lock(void *unused) {
  PBL_ASSERT_TASK(PebbleTask_Worker);
}

// Undo process_manager_init_context() for a worker that never started
static void prv_abort_launch(void) {
  app_install_release_md(s_worker_task_context.app_md);
  s_worker_task_context = (ProcessContext){};
}

static size_t prv_get_worker_segment_size(const PebbleProcessMd *app_md) {
  return CONFIG_WORKER_RAM_SEGMENT_SIZE;
}

static size_t prv_get_worker_stack_size(const PebbleProcessMd *app_md) {
  return 1400;
}

static bool prv_has_user_stack(const PebbleProcessMd *app_md) {
#ifdef CONFIG_USERSPACE
  return app_md->is_unprivileged;
#else
  return false;
#endif
}

// ------------------------------------------------------------------------------------------------
bool worker_manager_launch_new_worker_with_args(const PebbleProcessMd *app_md, const void *args) {
  PBL_ASSERT_TASK(PebbleTask_Main);

#ifndef CONFIG_APP_INSTALL
  return false;
#endif

  // If workers are disabled, don't launch
  if (!s_workers_enabled) {
    PBL_LOG_WRN("Workers disabled");
    return false;
  }

  // if we are trying to start another worker, then we want to enable relaunches on crashes.
  s_worker_crash_relaunches_disabled = false;

  // If there is a different worker currently running, tell it to quit first. When it sees
  // s_next_worker set, it will call us again once it finishes closing the current worker
  if (s_worker_task_context.app_md != nullptr && s_worker_task_context.app_md != app_md) {
    s_next_worker = (NextWorker){
      .md = app_md,
      .args = args,
    };
    worker_manager_close_current_worker(true /*graceful*/);
    return true;
  }

  // Clear the next worker settings
  s_next_worker = (NextWorker){};

  // Error if a worker already launched
  if (pebble_task_get_thread(PebbleTask_Worker) != nullptr) {
    PBL_LOG_WRN("Worker already launched");
    return false;
  }

  process_manager_init_context(&s_worker_task_context, app_md, args);
  s_worker_task_context.to_process_event_queue = &s_to_worker_event_queue;

  // Set up the worker's memory and load the binary into it.
  const size_t worker_segment_size = prv_get_worker_segment_size(app_md);
  // The stack guard is counted as part of the app segment size...
  const size_t stack_guard_size = prv_has_user_stack(app_md) ? CONFIG_KERNEL_USER_STACK_GUARD_SIZE
                                                             : CONFIG_KERNEL_STACK_GUARD_SIZE;
  // ...and the smaller one is carved out of the stack, so all workers keep the same usable size.
  const size_t stack_size = prv_get_worker_stack_size(app_md) - CONFIG_KERNEL_USER_STACK_GUARD_SIZE;

  struct pbl_memory_segment worker_ram = {__WORKER_RAM__, __WORKER_RAM_end__};
  memset((char *)worker_ram.start + stack_guard_size, 0,
         pbl_memory_segment_get_size(&worker_ram) - stack_guard_size);

  struct pbl_memory_segment worker_segment;
  PBL_ASSERTN(pbl_memory_segment_split(&worker_ram, &worker_segment, worker_segment_size));
  PBL_ASSERTN(pbl_memory_segment_split(&worker_segment, nullptr, stack_guard_size));
  // No (accessible) memory segments can be placed between the top of WORKER_RAM
  // and the end of stack. Stacks always grow towards lower memory addresses, so
  // we want a stack overflow to touch the stack guard region before it begins
  // to clobber actual data. And syscalls assume that the stack is always at the
  // top of WORKER_RAM; violating this assumption will result in syscalls
  // sometimes failing when the worker hasn't done anything wrong.
  void *stack = pbl_memory_segment_split(&worker_segment, nullptr, stack_size);
  PBL_ASSERTN(stack);
  s_worker_stack_top = (char *)stack + stack_size;
  s_worker_task_context.load_start = worker_segment.start;
  g_worker_load_address = worker_segment.start;
  void *entry_point = process_loader_load(app_md, PebbleTask_Worker, &worker_segment);
  s_worker_task_context.load_end = worker_segment.start;
  if (!entry_point) {
    PBL_LOG_WRN("Tried to launch an invalid worker in bank %u!",
                process_metadata_get_code_bank_num(app_md));
    prv_abort_launch();
    return false;
  }

  // The rest of worker_ram is available for worker state to use as it sees fit.
  if (!worker_state_configure(&worker_ram)) {
    PBL_LOG_ERR("Worker state configuration failed");
    prv_abort_launch();
    return false;
  }
  // The remaining space in worker_segment is assigned to the worker's
  // heap. Worker state needs to be configured before initializing the
  // heap as the WorkerState struct holds the worker heap.
  struct pbl_heap *worker_heap = worker_state_get_heap();
  PBL_LOG_DBG("Worker heap init %p %p", worker_segment.start, worker_segment.end);
  pbl_heap_init(worker_heap, worker_segment.start, worker_segment.end,
                /* enable_heap_fuzzing */ false);
  pbl_heap_set_lock(worker_heap, (struct pbl_heap_lock){.lock = prv_heap_lock});
  process_heap_set_exception_handlers(worker_heap, app_md);

  // Init services required for this process before it starts to execute
  process_manager_process_setup(PebbleTask_Worker);

  char task_name[PBL_THREAD_NAME_LEN];
  snprintf(task_name, sizeof(task_name), "Worker <%s>",
           process_metadata_get_name(s_worker_task_context.app_md));

  struct pbl_thread_attr attr = {
    .name = task_name,
    .entry = prv_worker_task_main,
    .arg = entry_point,
    .prio = CONFIG_WORKER_THREAD_PRIO,
    .privileged = true,
    .user_stack = prv_has_user_stack(app_md),
    .stack = (char *)stack - stack_guard_size,
    .stack_size = stack_size + stack_guard_size,
  };

  PBL_LOG_DBG("Starting %s", task_name);

#ifdef CONFIG_USERSPACE
  pebble_task_attr_set_syscall_stack(PebbleTask_Worker, &attr);
#endif

  s_worker_task_context.task_handle = process_manager_thread_create(PebbleTask_Worker, &attr);

  // If no default yet, set as the default so that it can be relaunched upon system reset
  if (worker_manager_get_default_install_id() == INSTALL_ID_INVALID) {
    worker_manager_set_default_install_id(s_worker_task_context.install_id);
  }

  return true;
}

// ------------------------------------------------------------------------------------------------
// Reset the data we're tracking for workers that crash
static void prv_reset_last_worker_crashed_data(void) {
  // No need to reset s_last_worker_crash_timestamp because we always check the install id before
  // we check the timestamp
  s_last_worker_crashed_install_id = INSTALL_ID_INVALID;
}

// ------------------------------------------------------------------------------------------------
// Launch the next worker, if there is one
void worker_manager_launch_next_worker(AppInstallId previous_worker_install_id) {
  // Is there another worker set to switch to?
  if (s_next_worker.md != nullptr) {
    worker_manager_launch_new_worker_with_args(s_next_worker.md, s_next_worker.args);
  } else {
    // Do we have a default worker we should switch to that is different from the previous worker?
    AppInstallId default_id = worker_manager_get_default_install_id();
    if (default_id != INSTALL_ID_INVALID && default_id != previous_worker_install_id) {
      worker_manager_put_launch_worker_event(default_id);
    }
  }
}

// ------------------------------------------------------------------------------------------------
void worker_manager_handle_remove_current_worker(void) {
  s_worker_crash_relaunches_disabled = true;
  worker_manager_close_current_worker(true);
}
// ------------------------------------------------------------------------------------------------
void worker_manager_close_current_worker(bool gracefully) {
  // This method can be called as a result of receiving a PEBBLE_PROCESS_KILL_EVENT notification
  // from an app, telling us that it just finished it's deinit.

  // Shouldn't be called from app. Use process_manager_put_kill_process_event() instead.
  PBL_ASSERT_TASK(PebbleTask_Main);

  // If no worker running, nothing to do
  if (!s_worker_task_context.app_md) {
    return;
  }

  // Make sure the process is safe to kill. If this method returns false, it will have set a timer
  // to post another KILL event in a few seconds, thus giving the process a chance to clean up.
  if (!process_manager_make_process_safe_to_kill(PebbleTask_Worker, gracefully)) {
    // Maybe next time...
    PBL_LOG_DBG("Worker not ready to exit");
    return;
  }

  // Save which worker we are exiting
  AppInstallId closing_worker_install_id = s_worker_task_context.install_id;

  // Perform generic process cleanup
  process_manager_process_cleanup(PebbleTask_Worker);

  light_reset_user_controlled_by_task(PebbleTask_Worker);
  vibe_pattern_clear_for_owner(VibePatternOwner_Worker);
#ifdef CONFIG_SERVICE_SPEAKER
  speaker_service_stop_for_task(PebbleTask_Worker);
#endif

  // Notify the app install manager that we finally exited
  app_install_notify_worker_closed();

  // If the worker was closed gracefully, launch any next/default worker and return
  if (gracefully) {
    // Reset the data tracking the last worker that crashed since the closing worker did not crash
    prv_reset_last_worker_crashed_data();
    worker_manager_launch_next_worker(closing_worker_install_id);
    return;
  }

  // We arrive here if the worker crashed...

  // If the worker's app is in the foreground, close it
  if (closing_worker_install_id == app_manager_get_current_app_id()) {
    app_manager_force_quit_to_launcher();
  } else {
    const time_t current_time = pbl_realtime();
    const time_t WORKER_CRASH_RESET_TIMEOUT_SECONDS = 60;
    if ((closing_worker_install_id == s_last_worker_crashed_install_id) &&
        ((current_time - s_last_worker_crash_timestamp) <= WORKER_CRASH_RESET_TIMEOUT_SECONDS)) {
      // Reset the data tracking the last worker that crashed since we are going to show crash UI
      prv_reset_last_worker_crashed_data();
      // Show the crash UI, which will ask the user if they want to launch the worker's app
      crashed_ui_show_worker_crash(closing_worker_install_id);
    } else {
      // Record that this worker crashed and what time it crashed
      s_last_worker_crashed_install_id = closing_worker_install_id;
      s_last_worker_crash_timestamp = current_time;
      // Silently restart the worker if we are allowing relaunches of crashed workers
      if (!s_worker_crash_relaunches_disabled) {
        worker_manager_put_launch_worker_event(closing_worker_install_id);
      }
    }
  }
}

// ------------------------------------------------------------------------------------------------
const PebbleProcessMd *worker_manager_get_current_worker_md(void) {
  return s_worker_task_context.app_md;
}

// ------------------------------------------------------------------------------------------------
AppInstallId worker_manager_get_current_worker_id(void) {
  return s_worker_task_context.install_id;
}

// ------------------------------------------------------------------------------------------------
ProcessContext *worker_manager_get_task_context(void) {
  return &s_worker_task_context;
}

// ------------------------------------------------------------------------------------------------
OBSERVERS_DEFINE(worker_launch_observers);

static void prv_launch_on_main(void *data) {
  const AppInstallId id = (AppInstallId)(uintptr_t)data;
  if (!app_install_is_worker_running(id)) {
    process_manager_launch_process(&(ProcessLaunchConfig){
      .id = id,
      .worker = true,
    });
  }
}

void worker_manager_put_launch_worker_event(AppInstallId id) {
  PBL_ASSERTN(id != INSTALL_ID_INVALID);

  main_work_call(prv_launch_on_main, (void *)(uintptr_t)id);
  observers_notify(&worker_launch_observers, (void *)(uintptr_t)id);
}

// ------------------------------------------------------------------------------------------------
AppInstallId worker_manager_get_default_install_id(void) {
  return worker_preferences_get_default_worker();
}

// ------------------------------------------------------------------------------------------------
void worker_manager_set_default_install_id(AppInstallId id) {
  worker_preferences_set_default_worker(id);
}

// ------------------------------------------------------------------------------------------------
void worker_manager_enable(void) {
  if (!s_workers_enabled) {
    s_workers_enabled = true;
    AppInstallId id = worker_manager_get_default_install_id();
    if (id != INSTALL_ID_INVALID) {
      worker_manager_put_launch_worker_event(id);
    }
  }
}

// ------------------------------------------------------------------------------------------------
void worker_manager_disable(void) {
  if (s_workers_enabled) {
    s_workers_enabled = false;
    process_manager_put_kill_process_event(PebbleTask_Worker, true /*graceful*/);
  }
}

// ------------------------------------------------------------------------------------------------
PBL_SYSCALL(AppInstallId, sys_worker_manager_get_current_worker_id) {
  return worker_manager_get_current_worker_id();
}

#if defined(CONFIG_SHELL) && defined(CONFIG_APP_INSTALL)
static int prv_cmd_worker_kill(const struct pbl_shell *sh, size_t argc, char **argv) {
  process_manager_put_kill_process_event(PebbleTask_Worker, true /*graceful*/);
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_worker, kill, nullptr, "Kill the running worker", prv_cmd_worker_kill, 0,
                     0);
#endif
