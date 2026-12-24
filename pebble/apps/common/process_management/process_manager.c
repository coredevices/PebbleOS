/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/debug.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/types.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/accel_service_private.h>
#include <pebble/applib/app_logging.h>
#include <pebble/applib/platform.h>
#include <pebble/apps/system/app_fetch_ui.h>
#include <pebble/core/main_queue.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/process_regions.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/process_state/process_state.h>
#include <pebble/services/animation_service.h>
#include <pebble/services/app_cache.h>
#include <pebble/services/ble_central.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/data_logging/data_logging_service.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/persist.h>
#include <pebble/services/plugin_service.h>
#include <pebble/services/tick_timer.h>
#include <pebble/services/touch/touch.h>
#include <pebble/services/voice/voice.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/syscalls.h>
#include <pebble/ui/dialogs/dialog.h>
#include <pebble/ui/dialogs/expandable_dialog.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

struct pbl_process_manager__deinit_timer {
  struct pbl_delayed_work work;
  void (*fn)(PebbleTask task);
  PebbleTask task;
};

static struct pbl_process_manager__deinit_timer s_app_deinit_timer = {.task = PebbleTask_App};
static struct pbl_process_manager__deinit_timer s_worker_deinit_timer = {
  .task = PebbleTask_Worker,
};

static uint8_t s_last_generation;

// Held while sending to a process, so its cleanup can't let the event reach the next process
static PBL_MUTEX_DEFINE(s_app_send_mutex);
static PBL_MUTEX_DEFINE(s_worker_send_mutex);

// Held while releasing a process' metadata, so other tasks can read it
static PBL_MUTEX_DEFINE(s_md_mutex);

// -------------------------------------------------------------------------------------------
static ProcessContext *prv_get_context_for_task(PebbleTask task) {
  if (task == PebbleTask_App) {
    return app_manager_get_task_context();
  } else {
    PBL_ASSERTN(task == PebbleTask_Worker);
    return worker_manager_get_task_context();
  }
}

// -------------------------------------------------------------------------------------------
static ProcessContext *prv_get_context(void) {
  return prv_get_context_for_task(pebble_task_get_current());
}

// --------------------------------------------------------------------------------------------------
// This timer callback gets called if the process doesn't finish it's deinit within the required
// timeout (currently 3 seconds).
static void prv_graceful_close_timeout(PebbleTask task) {
  PBL_LOG_DBG("deinit timeout expired, killing app forcefully");

  process_manager_put_kill_process_event(task, false /*gracefully*/);
}

// ---------------------------------------------------------------------------------------------
static bool prv_force_stop_task_if_unprivileged(ProcessContext *context) {
  pbl_thread_suspend(context->task_handle);

  struct pbl_thread_saved_regs regs;
  pbl_thread_saved_regs(context->task_handle, &regs);
  if (!regs.unprivileged) {
    // We're priviledged, it's not safe to just kill the app task.
    pbl_thread_resume(context->task_handle);
    return false;
  }

  context->safe_to_kill = true;
  return true;
}

// --------------------------------------------------------------------------------------------------
static void prv_force_close_timeout(PebbleTask task) {
  ProcessContext *context = prv_get_context_for_task(task);

  if (!prv_force_stop_task_if_unprivileged(context)) {
    pbl_panic("task stuck inside privileged code!");
  }
  process_manager_put_kill_process_event(task, false /*graceful*/);
}

static struct pbl_process_manager__deinit_timer *prv_get_deinit_timer(PebbleTask task) {
  return (task == PebbleTask_App) ? &s_app_deinit_timer : &s_worker_deinit_timer;
}

static struct pbl_mutex *prv_get_send_mutex(PebbleTask task) {
  return (task == PebbleTask_App) ? &s_app_send_mutex : &s_worker_send_mutex;
}

static void prv_deinit_timer_fn(struct pbl_work *work) {
  struct pbl_process_manager__deinit_timer *timer =
      PBL_CONTAINER_OF(work, struct pbl_process_manager__deinit_timer, work.work);

  // Once safe to kill, the process has posted its own kill
  if (prv_get_context_for_task(timer->task)->safe_to_kill) {
    return;
  }

  timer->fn(timer->task);
}

//! Replaces any timeout running for the process of @p task.
static void prv_start_deinit_timer(void (*fn)(PebbleTask task), PebbleTask task) {
  struct pbl_process_manager__deinit_timer *timer = prv_get_deinit_timer(task);

  pbl_delayed_work_cancel(&timer->work);
  timer->fn = fn;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &timer->work, PBL_SEC(3));
}

// ---------------------------------------------------------------------------------------------
// Right before a syscall drops privilege: a safe point to suspend a process the
// kernel is trying to kill.
void pbl_kernel_syscall_exit(void) {
  PebbleTask task = pebble_task_get_current();
  ProcessContext *context = prv_get_context_for_task(task);

  if (context->closing_state == ProcessRunState_ForceClosing) {
    PBL_LOG_DBG("Hit syscall exit trap!");
    context->safe_to_kill = true;
    process_manager_put_kill_process_event(task, false);

    pbl_thread_suspend(nullptr);
  }
}

static void prv_send_deinit(PebbleTask task);

// ---------------------------------------------------------------------------------------------
void process_manager_init(void) {
  pbl_delayed_work_init(&s_app_deinit_timer.work, prv_deinit_timer_fn);
  pbl_delayed_work_init(&s_worker_deinit_timer.work, prv_deinit_timer_fn);
}

// -----------------------------------------------------------------------------------------------------------
static void *prv_close_pack(PebbleTask task, bool gracefully, uint8_t generation) {
  return (void *)(uintptr_t)(task | ((uint32_t)gracefully << 8) | ((uint32_t)generation << 16));
}

static void prv_close(void *data) {
  const uint32_t v = (uint32_t)(uintptr_t)data;
  process_manager_close_process((PebbleTask)(v & 0xff), (v >> 8) & 1, (v >> 16) & 0xff);
}

static void prv_put_kill_process_event(PebbleTask task, bool gracefully, uint8_t generation) {
  ProcessContext *context = prv_get_context_for_task(task);
  if (generation != context->generation) {
    return;
  }

  // The process is about to exit, it doesn't need to handle what is queued for it
  if (context->to_process_queue) {
    pbl_msgq_purge(context->to_process_queue);
  }

  // Make the close the next (only) call from the process to expedite exiting it
  main_queue_reset_process(task);
  main_queue_call_after_process(task, prv_close, prv_close_pack(task, gracefully, generation));
}

void process_manager_put_kill_process_event(PebbleTask task, bool gracefully) {
  prv_put_kill_process_event(task, gracefully, prv_get_context_for_task(task)->generation);
}

// ---------------------------------------------------------------------------------------------
//! Init the context variables for a task.
void process_manager_init_context(ProcessContext *context, const PebbleProcessMd *app_md,
                                  const void *args) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  PBL_ASSERTN(context->task_handle == nullptr);
  PBL_ASSERTN(context->to_process_queue == nullptr);

  context->app_md = app_md;

  AppInstallId install_id = app_install_get_id_for_uuid(&app_md->uuid);
  context->install_id = install_id;

  // we are safe to kill until the app main starts
  context->safe_to_kill = true;
  context->closing_state = ProcessRunState_Running;
  context->kill_requested = false;
  context->exited = false;
  context->generation = ++s_last_generation;
  context->args = args;
  context->user_data = 0;

  // get app launch reason and wakeup_info
  context->launch_reason = app_manager_get_launch_reason();
  context->launch_button = app_manager_get_launch_button();
  context->wakeup_info = app_manager_get_app_wakeup_state();

  // set the default exit reason
  context->exit_reason = APP_EXIT_NOT_SPECIFIED;
}

#ifdef CONFIG_APP_INSTALL
bool process_manager_check_SDK_compatible(const AppInstallId id) {
  AppInstallEntry entry;
  if (!app_install_get_entry_for_install_id(id, &entry)) {
    return false;
  }

  if (app_install_entry_is_SDK_compatible(&entry)) {
    return true;
  }

  PBL_LOG_WRN("App requires support for SDK version (%" PRIu8 ".%" PRIu8
              "), "
              "we only support version (%" PRIu8 ".%" PRIu8 ").",
              entry.sdk_version.major, entry.sdk_version.minor,
              (uint8_t)PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR,
              (uint8_t)PROCESS_INFO_CURRENT_SDK_VERSION_MINOR);

  ExpandableDialog *expandable_dialog = expandable_dialog_create("Incompatible SDK");
  Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
  const char *error_text =
      pbl_i18n_noop("This app requires a newer version of the Pebble firmware.");
  dialog_set_text(dialog, pbl_i18n_get(error_text, expandable_dialog));
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_WARNING_SMALL);
  pbl_i18n_free(error_text, expandable_dialog);

  if (pebble_task_get_current() == PebbleTask_Main) {
    WindowStack *window_stack = modal_manager_get_window_stack(ModalPriorityAlert);
    expandable_dialog_push(expandable_dialog, window_stack);
  } else {
    app_expandable_dialog_push(expandable_dialog);
  }

  return false;
}

static bool prv_needs_fetch(AppInstallId id, const PebbleProcessMd **md, bool is_worker) {
  PBL_ASSERTN(md);

  if (!app_cache_entry_exists(id)) {
    PBL_LOG_DBG("Cache entry did not exist on launch attempt");
    return true;
  }

  *md = app_install_get_md(id, is_worker);

  // The cache is keyed on the install ID alone, and IDs are recycled. An entry orphaned by a
  // previous install leaves a stale binary at this ID, whose metadata comes from its own header --
  // so without this check we would silently launch the wrong app. Drop it and fetch the real one.
  AppDBEntry entry;
  if (*md && (app_db_get_app_entry_for_install_id(id, &entry) == 0) &&
      !uuid_equal(&(*md)->uuid, &entry.uuid)) {
    char cached_uuid[UUID_STRING_BUFFER_LENGTH];
    char expected_uuid[UUID_STRING_BUFFER_LENGTH];
    uuid_to_string(&(*md)->uuid, cached_uuid);
    uuid_to_string(&entry.uuid, expected_uuid);
    PBL_LOG_WRN("Stale app cache entry for id %" PRId32 ": cached %s, expected %s. Refetching.", id,
                cached_uuid, expected_uuid);
    app_install_release_md(*md);
    *md = nullptr;
    app_cache_remove_entry(id);
    return true;
  }

  return false;
}

#endif

void process_manager_launch_process(const ProcessLaunchConfig *config) {
  PBL_ASSERT_TASK(PebbleTask_Main);
  const AppInstallId id = config->id;
  const bool is_worker = config->worker;

  if (id == INSTALL_ID_INVALID) {
    PBL_LOG_DBG("Invalid ID");
    return;
  }

  const PebbleProcessMd *md = nullptr;
#ifdef CONFIG_APP_INSTALL
  if (app_install_id_from_app_db(id)) {
    if (!process_manager_check_SDK_compatible(id)) {
      return;
    }

    // This is a third party flash 3.0 app install
    if (prv_needs_fetch(id, &md, is_worker)) {
      PBL_LOG_DBG("Cache entry did not exist on launch attempt");

      // Freed in app_fetch_ui.c
      AppFetchUIArgs *fetch_args = pbl_malloc_check(sizeof(AppFetchUIArgs));
      *fetch_args = (AppFetchUIArgs){};
      fetch_args->common = config->common;
      fetch_args->app_id = id;
      fetch_args->forcefully = config->forcefully;
      fetch_args->kill_requested = config->kill_requested;

      // if the data is wakeup info, then copy out that information.
      if ((config->common.reason == APP_LAUNCH_WAKEUP) && (config->common.args != nullptr)) {
        fetch_args->wakeup_info = *(WakeupInfo *)config->common.args;
        fetch_args->common.args = &fetch_args->wakeup_info;
      }

      app_manager_fetch_app(id, fetch_args);
      return;
    } else {
      // tell the app cache that we are launching this application.
      app_cache_app_launched(id);
    }
  }
#endif
  // we either came here if PRF or if we didn't start a fetch
  // md is either already initialized, or we took a code path that didn't try
  if (!md) {
    md = app_install_get_md(id, is_worker);
  }

  if (!md) {
    PBL_LOG_ERR("Tried to launch non-existant app!");
#ifdef CONFIG_APP_INSTALL
    // A watchface that cannot be read must not stay the default, or the launcher is never left
    if (!is_worker && app_install_id_from_app_db(id) && id == watchface_get_default_install_id()) {
      watchface_set_default_install_id(INSTALL_ID_INVALID);
      // Unless the default could not be changed
      if (watchface_get_default_install_id() != id) {
        watchface_launch_default(nullptr);
      }
    }
#endif
    return;
  }

#ifdef CONFIG_APP_INSTALL
  // What installed it should not have offered a binary that requires a feature this watch lacks
  if (!process_metadata_has_required_features(md, platform_get_features())) {
    PBL_LOG_WRN("Tried to launch an app that requires features this watch does not have.");
    if (!is_worker) {
      AppInstallEntry entry;
      if (app_install_get_entry_for_install_id(id, &entry) &&
          app_install_entry_is_watchface(&entry)) {
        watchface_set_default_install_id(INSTALL_ID_INVALID);
        watchface_launch_default(nullptr);
      }

      ExpandableDialog *expandable_dialog = expandable_dialog_create("Unsupported App");
      Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
      const char *error_text = pbl_i18n_noop("This app needs hardware this watch does not have.");
      dialog_set_text(dialog, pbl_i18n_get(error_text, expandable_dialog));
      dialog_set_icon(dialog, RESOURCE_ID_GENERIC_WARNING_SMALL);
      pbl_i18n_free(error_text, expandable_dialog);

      WindowStack *window_stack = modal_manager_get_window_stack(ModalPriorityAlert);
      expandable_dialog_push(expandable_dialog, window_stack);
    }
    app_install_release_md(md);
    return;
  }

  if (!is_worker) {
    // Check if the app ram size is valid in order to determine if its SDK version is supported.
    if (!app_manager_is_app_supported(md)) {
      PBL_LOG_WRN("Tried to launch an app with an unsupported SDK version.");
      AppInstallEntry entry;
      if (!app_install_get_entry_for_install_id(id, &entry)) {
        // can't retrieve app install entry for id
        PBL_LOG_ERR("Failed to get entry for id %" PRId32, id);
      } else if (app_install_entry_is_watchface(&entry)) {
        // If the watchface is for an unsupported SDK version, we need to switch the default
        // watchface back to tictoc. Otherwise, we will be stuck in the launcher forever.
        watchface_set_default_install_id(INSTALL_ID_INVALID);
        watchface_launch_default(nullptr);
      }

      // Not going to launch this, release the allocated memory
      app_install_release_md(md);

      return;
    }

    // RockyJS is no longer supported. Show a dialog to the user and, if it's a watchface,
    // revert to the default watchface so the user isn't stuck in the launcher.
    if (md->is_rocky_app) {
      PBL_LOG_WRN("Tried to launch an unsupported RockyJS app.");
      AppInstallEntry entry;
      if (app_install_get_entry_for_install_id(id, &entry) &&
          app_install_entry_is_watchface(&entry)) {
        watchface_set_default_install_id(INSTALL_ID_INVALID);
        watchface_launch_default(nullptr);
      }

      ExpandableDialog *expandable_dialog = expandable_dialog_create("Unsupported App");
      Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
      const char *error_text = pbl_i18n_noop("This app uses RockyJS which is no longer supported.");
      dialog_set_text(dialog, pbl_i18n_get(error_text, expandable_dialog));
      dialog_set_icon(dialog, RESOURCE_ID_GENERIC_WARNING_SMALL);
      pbl_i18n_free(error_text, expandable_dialog);

      WindowStack *window_stack = modal_manager_get_window_stack(ModalPriorityAlert);
      expandable_dialog_push(expandable_dialog, window_stack);

      app_install_release_md(md);
      return;
    }
  }
#endif

  if (is_worker) {
    worker_manager_launch_new_worker_with_args(md, nullptr);
  } else {
    app_manager_launch_new_app(&(AppLaunchConfig){
      .md = md,
      .common = config->common,
      .forcefully = config->forcefully,
      .kill_requested = config->kill_requested,
    });
  }
}

// ---------------------------------------------------------------------------------------------
//! This method returns true if the process is safe to kill (it has exited out of it's main
//! function). If the the process is not already safe to kill, it will "prod" it to exit, set a
//! timer, and return false.
//!
//! The app manager and worker manager MUST call this before they call the code to kill the task and
//! clean it up (most of that work is done by process_manager_process_cleanup()). If it returns
//! false, they should abort the current process exit operation and wait for another KILL event to
//! get posted.
//!
//! If the task does eventually fall through it's main function, the exit handling code will set the
//! safe to kill boolean and post another KILL event to the Main which will result in this
//! method being called again, and this time it will see the safe to kill is set and return true
//!
//! If the task does not exit by itself before the timer expires, then the timer will post another
//! KILL event with graceful set to false. This will result in this method being called again with
//! gracefully = false. When we see this, we just try and make sure the app is not stuck in
//! privilege code. If it's not, we return true and allow the caller to kill the task.
//!
//! If however, the task is in privilege mode, we tell the syscall machinery to set the safe to kill
//! boolean as soon as the current syscall returns and set another timer. Once that timer expires,
//! if the task is no longer in privilege mode we post another KILL event (graceful = false). If the
//! task is still in privilege mode then, we panic.
bool process_manager_make_process_safe_to_kill(PebbleTask task, bool gracefully) {
  PBL_ASSERT_TASK(PebbleTask_Main);
  ProcessContext *context = prv_get_context_for_task(task);

  // If already safe to kill, we're done
  if (context->safe_to_kill) {
#ifdef CONFIG_SHELL_NORMAL
    // Stop per-watchface time tracking if this was a watchface
    if (context->app_md->process_type == ProcessTypeWatchface) {
      PBL_ANALYTICS_TIMER_STOP(watchface_time_ms);
    }
#endif

    return true;
  }

  PBL_LOG_DBG("make %s process safe to kill: state %u", pebble_task_get_name(task),
              context->closing_state);

  if (gracefully) {
    if (context->closing_state == ProcessRunState_Running) {
      context->closing_state = ProcessRunState_GracefullyClosing;

      PBL_LOG_DBG("Attempting to gracefully deinit %s", pebble_task_get_name(task));

      prv_send_deinit(task);

      // Set a timer to forcefully close the app in 3 seconds if it doesn't respond by then. The app
      // can respond within 3 seconds by calling sys_process_exit(), which will
      // result in app_manager_close_current_app() being called, which in turn calls this method
      // with graceful = true.
      prv_start_deinit_timer(prv_graceful_close_timeout, task);
    }
    // Else we're already in the gracefully closing state, just let the timer run out or the
    // app to mark itself as safe_to_kill.
  } else {
    PBL_LOG_DBG("Check if we can force stop the %s task", pebble_task_get_name(task));

    if (prv_force_stop_task_if_unprivileged(context)) {
      PBL_LOG_DBG("Got it");

#ifdef CONFIG_SHELL_NORMAL
      // Stop per-watchface time tracking if this was a watchface
      if (context->app_md->process_type == ProcessTypeWatchface) {
        PBL_ANALYTICS_TIMER_STOP(watchface_time_ms);
      }
#endif

      return true;
    }

    // Non-graceful close
    if (context->closing_state == ProcessRunState_Running ||
        context->closing_state == ProcessRunState_GracefullyClosing) {
      // Right before a syscall drops privilege, it calls
      // process_manager_force_close_syscall_exit_trap to check whether
      // it is about to return control to a misbehaving app. This
      // function checks the process context's closing state and makes
      // the process safe to kill if its state is set to ForceClosing.
      // All we have to do is set the state and wait.
      context->closing_state = ProcessRunState_ForceClosing;
      PBL_LOG_DBG("task is privileged, setting the syscall exit trap");

      // Send a deinit to wake up the process if it's blocked waiting for calls
      // (e.g., in sys_process_get_call). This allows the syscall to return and
      // trigger pbl_kernel_syscall_exit() which will mark the process
      // as safe to kill.
      PBL_LOG_DBG("Sending deinit to wake %s from syscall", pebble_task_get_name(task));
      prv_send_deinit(task);

      prv_start_deinit_timer(prv_force_close_timeout, task);
    }
  }
  return false;
}

// -----------------------------------------------------------------------------------------------------------
// This is designed to be called from the task itself, in privilege mode, after it exits. It is
// called from app_task_exit for app tasks and worker_task_exit from worker tasks
[[noreturn]] void process_manager_task_exit(void) {
  PebbleTask task = pebble_task_get_current();
  ProcessContext *context = prv_get_context_for_task(task);

  // If this is not a system app, output its heap usage stats.
  if (context->app_md->process_storage == ProcessStorageFlash) {
    const struct pbl_heap *heap = process_state_get_heap(task);

    // FIXME: We cast heap_size's size_t result to int because for some reason our printf doesn't
    // like the %zd formatter
    APP_LOG(APP_LOG_LEVEL_INFO,
            "Heap Usage for %s: Total Size <%dB> Used <%uB> Still allocated <%uB>",
            pebble_task_get_name(task), (int)pbl_heap_size(heap), heap->high_water_mark,
            heap->current_size);
  }

  // Let the task manager know we're done cleaning up.
  context->exited = true;
  context->safe_to_kill = true;

  // Tell the task manager that we want to be killed. This may be redundant if we're responding to a
  // DEINIT message, but just in case we're exiting on our own (someone found the sys_exit syscall
  // and called in when we weren't expecting it?) we should let the app manager know.
  process_manager_put_kill_process_event(task, true);

  // Better to die in our sleep ...
  pbl_thread_suspend(nullptr /* self */);

  // We don't expect someone to resume us.
  pbl_panic("");
}

PBL_SYSCALL_NORETURN(sys_exit) {
  process_manager_task_exit();
}

// ---------------------------------------------------------------------------------------------
// Get the args for the current process
const void *process_manager_get_current_process_args(void) {
  return prv_get_context()->args;
}

// ---------------------------------------------------------------------------------------------
// Setup the system services required for this process. Called by app_manager and worker_manager
// right before we launch the task for the new process.
void process_manager_process_setup(PebbleTask task) {
  ProcessContext *context = prv_get_context_for_task(task);
  persist_service_client_open(&context->app_md->uuid);
}

// ---------------------------------------------------------------------------------------------
// The app's calls to the system wait for each other rather than take the system's slots.
static PBL_WORK_POOL_DEFINE(s_app_work_pool, 8);

struct pbl_thread *process_manager_thread_create(PebbleTask task, struct pbl_thread_attr *attr) {
  static struct pbl_thread s_app_thread;
  static struct pbl_thread s_worker_thread;

  const bool is_app = (task == PebbleTask_App);
  PBL_ASSERTN(is_app || task == PebbleTask_Worker);

  struct pbl_mpu_region app_region = *process_region_app();
  struct pbl_mpu_region worker_region = *process_region_worker();
  struct pbl_mpu_region *user_region = is_app ? &app_region : &worker_region;
  user_region->attr = (user_region->attr & ~PBL_MPU_ACCESS_MSK) | PBL_MPU_P_RW_U_RW;
  attr->regions[PROCESS_REGIONS_THREAD_APP] = &app_region;
  attr->regions[PROCESS_REGIONS_THREAD_WORKER] = &worker_region;

#ifdef CONFIG_USERSPACE
  attr->user_start = user_region->base;
  attr->user_end = user_region->base + user_region->size;
#endif

  attr->work_pool = is_app ? &s_app_work_pool : nullptr;

  struct pbl_thread *thread = is_app ? &s_app_thread : &s_worker_thread;
  int rc = pbl_thread_create(thread, attr);
  PBL_ASSERTN(rc == 0);
  pebble_task_register(task, thread);
  return thread;
}

// ---------------------------------------------------------------------------------------------
//! Kills the process, giving it no chance to clean things up or exit gracefully. The process must
//! already be in a state where it's safe to exit, so the caller must call
//! process_manager_make_process_safe_to_kill() first and only call this method if
//! process_manager_make_process_safe_to_kill() returns true;
void process_manager_process_cleanup(PebbleTask task) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  ProcessContext *context = prv_get_context_for_task(task);
  PBL_ASSERTN(context->safe_to_kill);

  PBL_LOG_DBG("%s is getting cleaned up", pebble_task_get_name(task));

  // A deinit timeout must not post a kill once the next process may be running
  pbl_delayed_work_cancel_sync(&prv_get_deinit_timer(task)->work);

  // Shutdown services that may be running. Do this before we destroy the task and clear the queue
  // just in case other services are still in flight.
  accel_service_cleanup_task_session(task);
  animation_service_cleanup(task);
  persist_service_client_close(&context->app_md->uuid);
  main_queue_reset_process(task);
  evented_timer_clear_process_timers(task);
  pbl_wire_domain_clear(pebble_task_wire_domain(task));
#ifdef CONFIG_SERVICE_PLUGIN_SERVICE
  plugin_service_clear_task(task);
#endif

#ifdef CONFIG_SERVICE_HRM
  hrm_manager_process_cleanup(task, context->install_id);
#endif

#ifdef CONFIG_SERVICE_BLE_CENTRAL
  ble_central_service_process_cleanup(task);
#endif

#ifdef CONFIG_SERVICE_TOUCH
  touch_process_cleanup(task);
#endif
  tick_timer_process_cleanup(task);

#ifdef CONFIG_SERVICE_VOICE
  voice_kill_app_session(task);
#endif
#ifdef CONFIG_SERVICE_DATA_LOGGING
  dls_inactivate_sessions(task);
#endif

  // Unregister the task
  pebble_task_unregister(task);

  if (context->task_handle) {
    pbl_thread_abort(context->task_handle);
    context->task_handle = nullptr;
  }

  process_manager_release_md(task);
  context->install_id = INSTALL_ID_INVALID;

  struct pbl_mutex *send_mutex = prv_get_send_mutex(task);
  pbl_mutex_lock(send_mutex, PBL_FOREVER);
  struct pbl_msgq *queue = context->to_process_queue;
  context->to_process_queue = nullptr;
  pbl_mutex_unlock(send_mutex);

  if (queue) {
    pbl_msgq_purge(queue);
  }
}

void process_manager_release_md(PebbleTask task) {
  ProcessContext *context = prv_get_context_for_task(task);

  pbl_mutex_lock(&s_md_mutex, PBL_FOREVER);
  const PebbleProcessMd *app_md = context->app_md;
  context->app_md = nullptr;
  pbl_mutex_unlock(&s_md_mutex);

  app_install_release_md(app_md);
}

bool process_manager_get_uuid(PebbleTask task, Uuid *uuid) {
  ProcessContext *context = prv_get_context_for_task(task);

  pbl_mutex_lock(&s_md_mutex, PBL_FOREVER);
  const bool running = (context->app_md != nullptr);
  if (running) {
    *uuid = context->app_md->uuid;
  }
  pbl_mutex_unlock(&s_md_mutex);

  return running;
}

// -----------------------------------------------------------------------------------------------------------
static void prv_close_process(PebbleTask task, bool gracefully) {
  if (task == PebbleTask_App) {
    // This will tell the app manager to switch to the last registered app.
    app_manager_close_current_app(gracefully);

  } else if (task == PebbleTask_Worker) {
    worker_manager_close_current_worker(gracefully);

  } else {
    pbl_panic();
  }
}

void process_manager_close_process(PebbleTask task, bool gracefully, uint8_t generation) {
  ProcessContext *context = prv_get_context_for_task(task);

  if (generation != context->generation) {
    PBL_LOG_DBG("Dropped a close for an earlier %s", pebble_task_get_name(task));
    return;
  }

  // A deinit timeout may race with a clean exit and replace its close
  prv_close_process(task, gracefully || context->exited);
}

uint8_t process_manager_get_generation(PebbleTask task) {
  return prv_get_context_for_task(task)->generation;
}

// ----------------------------------------------------------------------------------------------
// Returns -ENOENT when the process has no queue, with the generation the result is for
static int prv_put(PebbleTask task, const struct pbl_task_call *call, pbl_timeout_t timeout,
                   uint8_t *generation) {
  ProcessContext *context = prv_get_context_for_task(task);
  struct pbl_mutex *send_mutex = prv_get_send_mutex(task);

  pbl_mutex_lock(send_mutex, PBL_FOREVER);
  *generation = context->generation;
  if (context->to_process_queue == nullptr) {
    pbl_mutex_unlock(send_mutex);
    return -ENOENT;
  }

  const int rc = pbl_msgq_put(context->to_process_queue, call, timeout);
  pbl_mutex_unlock(send_mutex);

  return rc;
}

static void prv_send_deinit(PebbleTask task) {
  const struct pbl_task_call call = {};
  uint8_t generation;
  if (prv_put(task, &call, PBL_MSEC(1000), &generation) != 0) {
    prv_put_kill_process_event(task, false, generation);
  }
}

bool process_manager_call(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
  PBL_ASSERTN(fn != nullptr);
  const struct pbl_task_call call = {.fn = fn, .data = data};
  uint8_t generation;
  const int rc = prv_put(task, &call, PBL_MSEC(1000), &generation);
  if (rc == -ENOENT) {
    // Not running, or still loading: there is nothing to close
    PBL_LOG_WRN("Dropped a call for %s", pebble_task_get_name(task));
    return false;
  }
  if (rc != 0) {
    PBL_LOG_ERR("Failed to call %p on %s! Closing it!", (void *)fn, pebble_task_get_name(task));
    // We could be called from a timer task callback, so queue the close rather than call
    // process_manager_close_process directly.
    prv_put_kill_process_event(task, false, generation);
    return false;
  }
  return true;
}

bool process_manager_try_call(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
  PBL_ASSERTN(fn != nullptr);
  const struct pbl_task_call call = {.fn = fn, .data = data};
  uint8_t generation;
  return prv_put(task, &call, PBL_NO_WAIT, &generation) == 0;
}

// ----------------------------------------------------------------------------------------------
void *process_manager_address_to_offset(PebbleTask task, void *system_address) {
  ProcessContext *context = prv_get_context_for_task(task);
  if (system_address >= context->load_start && system_address < context->load_end) {
    return (void *)((uintptr_t)system_address - (uintptr_t)context->load_start);
  }
  // Not in app space:
  return system_address;
}

// ----------------------------------------------------------------------------------------------

extern char __APP_RAM__[];
extern char __APP_RAM_end__[];
extern char __WORKER_RAM__[];
extern char __WORKER_RAM_end__[];

static uintptr_t prv_get_region_end(PebbleTask task, const void *lower_bound) {
  void *ram_start = nullptr, *ram_end = nullptr;
  if (task == PebbleTask_App) {
    ram_start = __APP_RAM__;
    ram_end = __APP_RAM_end__;
  } else if (task == PebbleTask_Worker) {
    ram_start = __WORKER_RAM__;
    ram_end = __WORKER_RAM_end__;
  } else {
    pbl_panic();
  }

  if (lower_bound < ram_start) {
    return false;
  }

  return (uintptr_t)ram_end;
}

bool process_manager_is_range_in_region(PebbleTask task, const void *buf, size_t num_bytes,
                                        const void *lower_bound) {
  const uintptr_t start = (uintptr_t)buf;
  const uintptr_t end = prv_get_region_end(task, lower_bound);
  return (start >= (uintptr_t)lower_bound) && (start <= end) && (num_bytes <= end - start);
}

size_t process_manager_region_bytes_from(PebbleTask task, const void *buf,
                                         const void *lower_bound) {
  const uintptr_t start = (uintptr_t)buf;
  const uintptr_t end = prv_get_region_end(task, lower_bound);
  if (start < (uintptr_t)lower_bound || start > end) {
    return 0;
  }
  return end - start;
}

void process_manager_exit_current_process(void) {
  const PebbleTask task = pebble_task_get_current();

  main_queue_call_from_process(
      prv_close, prv_close_pack(task, true, prv_get_context_for_task(task)->generation));
}

void process_manager_get_current_process_call(struct pbl_task_call *call) {
  // A forced close suspends the task to read its registers. Resuming it ends this wait with
  // -EINTR and no call, so wait again rather than hand the process an empty call, which would
  // deinit it.
  while (pbl_msgq_get(prv_get_context()->to_process_queue, call, PBL_FOREVER) != 0) {
  }
}

AppLaunchReason process_manager_get_current_process_launch_reason(void) {
  return prv_get_context()->launch_reason;
}

ButtonId process_manager_get_current_process_launch_button(void) {
  return prv_get_context()->launch_button;
}

AppExitReason process_manager_get_current_process_exit_reason(void) {
  return prv_get_context()->exit_reason;
}

void process_manager_set_current_process_exit_reason(AppExitReason exit_reason) {
  if (exit_reason >= NUM_EXIT_REASONS) {
    return;
  }
  prv_get_context()->exit_reason = exit_reason;
}

void process_manager_get_current_process_wakeup_info(WakeupInfo *info) {
  *info = prv_get_context()->wakeup_info;
}

const PebbleProcessMd *process_manager_get_current_process_md(void) {
  return prv_get_context()->app_md;
}

ProcessAppSDKType process_manager_get_current_process_sdk_type(void) {
  const PebbleProcessMd *app_md = prv_get_context()->app_md;
  if (!app_md) {
    return ProcessAppSDKType_System;
  }
  return process_metadata_get_app_sdk_type(app_md);
}

AppInstallId process_manager_get_current_process_id(void) {
  return prv_get_context()->install_id;
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(void, sys_process_exit) {
  process_manager_exit_current_process();
}

PBL_SYSCALL(void, sys_process_get_call, (OUT, struct pbl_task_call *, call)) {
  process_manager_get_current_process_call(call);
}

PBL_SYSCALL(void, sys_current_process_schedule_callback, (VAL, pbl_work_call_fn_t, fn),
            (VAL, void *, data)) {
  // The kernel never accesses data, so it needs no check.
  const PebbleTask task = pebble_task_get_current();
  PBL_ASSERTN(task == PebbleTask_App || task == PebbleTask_Worker);
  // A call without a function asks the process to deinit
  if (from_user && (fn == nullptr)) {
    pbl_syscall_fail();
  }
  process_manager_call(task, fn, data);
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(AppLaunchReason, sys_process_get_launch_reason) {
  return process_manager_get_current_process_launch_reason();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(ButtonId, sys_process_get_launch_button) {
  return process_manager_get_current_process_launch_button();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(uint32_t, sys_process_get_launch_args) {
  if (process_manager_get_current_process_launch_reason() != APP_LAUNCH_TIMELINE_ACTION) {
    return 0;
  }
  return (uint32_t)(uintptr_t)process_manager_get_current_process_args();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(AppQuickLaunchAction, sys_process_get_quick_launch_action) {
  if (process_manager_get_current_process_launch_reason() != APP_LAUNCH_QUICK_LAUNCH) {
    return APP_QUICK_LAUNCH_ACTION_NONE;
  }
  return (AppQuickLaunchAction)(uintptr_t)process_manager_get_current_process_args();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(AppExitReason, sys_process_get_exit_reason) {
  return process_manager_get_current_process_exit_reason();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(void, sys_process_set_exit_reason, (VAL, AppExitReason, exit_reason)) {
  process_manager_set_current_process_exit_reason(exit_reason);
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(void, sys_process_get_wakeup_info, (OUT, WakeupInfo *, info)) {
  process_manager_get_current_process_wakeup_info(info);
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(const PebbleProcessMd *, sys_process_manager_get_current_process_md) {
  return process_manager_get_current_process_md();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(ProcessAppSDKType, sys_process_manager_get_current_process_sdk_type) {
  return process_manager_get_current_process_sdk_type();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(bool, sys_process_manager_get_current_process_uuid, (OUT, Uuid *, uuid_out)) {
  return process_manager_get_uuid(pebble_task_get_current(), uuid_out);
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(AppInstallId, sys_process_manager_get_current_process_id) {
  return process_manager_get_current_process_id();
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(bool, process_manager_compiled_with_legacy2_sdk) {
  PebbleTask task = pebble_task_get_current();
  if (task != PebbleTask_App && task != PebbleTask_Worker) {
    return false;
  }

  const ProcessAppSDKType sdk_type =
      process_metadata_get_app_sdk_type(process_manager_get_current_process_md());

  return sdk_type == ProcessAppSDKType_Legacy2x;
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(bool, process_manager_compiled_with_legacy3_sdk) {
  PebbleTask task = pebble_task_get_current();
  if (task != PebbleTask_App && task != PebbleTask_Worker) {
    return false;
  }

  const ProcessAppSDKType sdk_type =
      process_metadata_get_app_sdk_type(process_manager_get_current_process_md());

  return sdk_type == ProcessAppSDKType_Legacy3x;
}

// -------------------------------------------------------------------------------------------
PBL_SYSCALL(bool, process_manager_expects_legacy_tm_gmtoff) {
  PebbleTask task = pebble_task_get_current();
  if (task != PebbleTask_App && task != PebbleTask_Worker) {
    return false;
  }

  // SDK rev 89, the last frozen revision
  const Version last_legacy_version = {.major = 0x5, .minor = 0x56};
  const Version sdk_version =
      process_metadata_get_sdk_version(process_manager_get_current_process_md());
  return version_compare(sdk_version, last_legacy_version) <= 0;
}

PBL_SYSCALL(PlatformType, process_manager_current_platform) {
  PebbleTask task = pebble_task_get_current();
  if (task != PebbleTask_App && task != PebbleTask_Worker) {
    return PBL_PLATFORM_TYPE_CURRENT;
  }

  const PebbleProcessMd *const md = process_manager_get_current_process_md();
  return process_metadata_get_app_sdk_platform(md);
}
