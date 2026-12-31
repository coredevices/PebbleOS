/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/heap.h>
#include <pbl/util/memory_segment.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/app_comm.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/graphics/ui/window_stack_private.h>
#include <pebble/popups/crashed_ui.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/app_run_state.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/vibe_pattern.h>
#include <resource/resource_ids.auto.h>
#include <stubs_thread.h>

// Fakes
#include <fake_pbl_malloc.h>
#include <fake_rtc.h>

// Stubs

// Fake "Apps"
///////////////////////////////////////////////////////////
static PebbleProcessMdSystem s_launch_app = {
  .name = "Launch App",
  .common = {
    // UUID: 7bbff9bc-b762-4219-9003-4086675d625d
    .uuid = {
      0x7b, 0xbf, 0xf9, 0xbc, 0xb7, 0x62, 0x42, 0x19, 0x90, 0x03, 0x40, 0x86, 0x67, 0x5d, 0x62, 0x5d
    },
  },
};

static PebbleProcessMdSystem s_root_app = {
  .name = "Root App",
  .common = {
    // UUID: 3fca66e2-8c66-46c6-8011-330fccc9baa9
    .uuid = {
      0x3f, 0xca, 0x66, 0xe2, 0x8c, 0x66, 0x46, 0xc6, 0x80, 0x11, 0x33, 0x0f, 0xcc, 0xc9, 0xba, 0xa9
    },
  },
};

static PebbleProcessMdSystem s_third_party_app = {
  .name = "Third Party App",
  .common = {
    .is_unprivileged = true,
    // UUID: 04c52401-4dbe-408b-b73a-0e80ef09af74
    .uuid = {
      0x04, 0xc5, 0x24, 0x01, 0x4d, 0xbe, 0x40, 0x8b, 0xb7, 0x3a, 0x0e, 0x80, 0xef, 0x09, 0xaf, 0x74
    },
  },
};

static PebbleProcessMdFlash s_borked_app = {
  .name = "Borked Mc'Rib",
  .common =
      {
        .is_unprivileged = true,
        .process_storage = ProcessStorageFlash,
        // UUID: 25a9e7ff-de9e-4dda-b745-afdd75aaa53b
        .uuid =
            {0x25, 0xa9, 0xe7, 0xff, 0xde, 0x9e, 0x4d, 0xda, 0xb7, 0x45, 0xaf, 0xdd, 0x75, 0xaa,
             0xa5, 0x3b},
      },
  .sdk_version = {
    .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR, .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR
  },
};

static PebbleProcessMdFlash s_borked_watchface = {
  .name = "Borked Watchface",
  .common =
      {
        .is_unprivileged = true,
        .process_storage = ProcessStorageFlash,
        .process_type = ProcessTypeWatchface,
        // UUID: 9d1c3e6a-0b7f-4a52-8e21-5f4c7a3d2b10
        .uuid =
            {0x9d, 0x1c, 0x3e, 0x6a, 0x0b, 0x7f, 0x4a, 0x52, 0x8e, 0x21, 0x5f, 0x4c, 0x7a, 0x3d,
             0x2b, 0x10},
      },
  .sdk_version = {
    .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR, .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR
  },
};

static PebbleProcessMdSystem s_other_watchface = {
  .name = "Other Watchface",
  .common = {
    .process_type = ProcessTypeWatchface,
    // UUID: 5e0f7a52-3c19-4d8b-a6f4-1b92c8d07e33
    .uuid = {
      0x5e, 0x0f, 0x7a, 0x52, 0x3c, 0x19, 0x4d, 0x8b, 0xa6, 0xf4, 0x1b, 0x92, 0xc8, 0xd0, 0x7e, 0x33
    },
  },
};

static bool s_deinit_sent;
static bool s_borked_watchface_loads;

// Fakes
///////////////////////////////////////////////////////////

// Just fake this to something we can use in the fake functions below
#define APP_ID_DEFAULT_WATCHFACE ((AppInstallId) - 1337)

PebbleTask pebble_task_get_current(void) {
  return PebbleTask_App;
}

AppInstallId watchface_get_default_install_id(void) {
  return APP_ID_DEFAULT_WATCHFACE;
}

const PebbleProcessMd *launcher_menu_app_get_app_info(void) {
  return (PebbleProcessMd *)&s_root_app;
}

const PebbleProcessMd *app_install_get_md(AppInstallId id, bool worker) {
  if (id == APP_ID_DEFAULT_WATCHFACE) {
    static const PebbleProcessMdSystem s_default_watchface_md = {
      .common.process_type = ProcessTypeWatchface,
      .name = "Default Watchface",
    };
    return (const PebbleProcessMd *)&s_default_watchface_md;
  } else {
    return launcher_menu_app_get_app_info();
  }
}

FAKE_VOID_FUNC(app_install_release_md, const PebbleProcessMd *);

// Stubs
///////////////////////////////////////////////////////////

char __APP_RAM__[1024 * 128];
char __APP_RAM_end__;
char __WORKER_RAM__[1024 * 12];
char __WORKER_RAM_end__;

struct pbl_memory_segment prv_get_app_ram_segment(void) {
  return (struct pbl_memory_segment){__APP_RAM__, &__APP_RAM__[1024 * 128]};
}

size_t prv_get_stack_guard_size(const PebbleProcessMd *app_md) {
  return 32;
}

void _REENT_INIT_PTR(void) {
}

void app_idle_timeout_start(uint32_t timeout_ms) {
}

void app_idle_timeout_stop(void) {
}

void app_inbox_service_unregister_all(void) {
}

void app_outbox_service_cleanup_all_pending_messages(void) {
}

AppInstallId app_install_get_id_for_uuid(const Uuid *uuid) {
  if (uuid_equal(uuid, &s_borked_watchface.common.uuid)) {
    return APP_ID_DEFAULT_WATCHFACE;
  }
  return 1;
}

void app_install_register_callback(struct AppInstallCallbackNode *callback_info) {
}

void app_install_notify_app_closed(void) {
}

void app_install_cleanup_registered_app_callbacks(void) {
}

static bool s_app_installed;

bool app_install_get_entry_for_install_id(AppInstallId id, AppInstallEntry *entry) {
  return s_app_installed;
}

bool app_install_entry_is_watchface(const AppInstallEntry *entry) {
  return true;
}

bool app_install_entry_has_worker(const AppInstallEntry *entry) {
  return false;
}

static bool s_app_running;

bool app_install_is_app_running(AppInstallId id) {
  return s_app_running;
}

static AppInstallId s_fetched_app_id;
static int s_num_app_fetches;

void app_fetch_binaries(const Uuid *uuid, AppInstallId app_id, bool has_worker) {
  s_fetched_app_id = app_id;
  s_num_app_fetches++;
}

static uint32_t s_launcher_panic_error;

uint32_t launcher_panic_get_current_error(void) {
  return s_launcher_panic_error;
}

bool app_install_entry_is_hidden(const AppInstallEntry *entry) {
  return false;
}

bool app_install_entry_is_SDK_compatible(const AppInstallEntry *entry) {
  return true;
}

bool app_install_id_from_app_db(AppInstallId id) {
  return false;
}

bool app_cache_entry_exists(AppInstallId app_id) {
  return true;
}

int app_cache_remove_entry(AppInstallId app_id) {
  return 0;
}

int app_db_get_app_entry_for_install_id(AppInstallId app_id, AppDBEntry *entry) {
  return -ENOENT;
}

const PebbleProcessMd *app_fetch_ui_get_app_info(void) {
  return nullptr;
}

void app_message_close(void) {
}

void dls_inactivate_sessions(PebbleTask task) {
}

void evented_timer_clear_process_timers(PebbleTask task) {
}

void main_work_call(void (*callback)(void *data), void *data) {
  callback(data);
}

void app_run_state_send_update(const Uuid *uuid, AppState app_state) {
  return;
}

const PebbleProcessMd *system_app_state_machine_get_default_app(void) {
  return launcher_menu_app_get_app_info();
}

void launcher_cancel_force_quit(void) {
}

void light_touch_up(void) {
}

void light_reset_user_controlled_by_task(PebbleTask task) {
}

void light_set_system_color(void) {
}

void task_init(void) {
}

void pebble_task_register(PebbleTask task, struct pbl_thread *thread) {
}

void pebble_task_unregister(PebbleTask task) {
}

const char *pebble_task_get_name(PebbleTask task) {
  return "?";
}

void *process_loader_load(const PebbleProcessMd *app_md, PebbleTask task,
                          struct pbl_memory_segment *segment) {
  if (app_md == (PebbleProcessMd *)&s_borked_app ||
      (app_md == (PebbleProcessMd *)&s_borked_watchface && !s_borked_watchface_loads)) {
    return nullptr;
  } else {
    return __APP_RAM__;
  }
}

void quick_launch_handle_analytics(void) {
}

void reboot_set_slot_of_last_launched_app(uint32_t app_slot) {
}

int app_cache_app_launched(AppInstallId id) {
  return 0;
}

const PebbleProcessMd *system_app_state_machine_system_start(void) {
  return (PebbleProcessMd *)&s_launch_app;
}
const PebbleProcessMd *system_app_state_machine_get_last_registered_app(void) {
  return (PebbleProcessMd *)&s_root_app;
}
void system_app_state_machine_register_app_launch(const PebbleProcessMd *app) {
}

void sys_vibe_history_stop_collecting(void) {
}

void vibe_pattern_clear_for_owner(VibePatternOwner owner) {
}

void speaker_service_stop_for_task(PebbleTask task) {
}

struct pbl_heap *worker_state_get_heap(void) {
  return nullptr;
}

void pbl_msgq_init(struct pbl_msgq *q, void *buf, size_t msg_size, uint32_t max_msgs) {
}

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  if (q == app_manager_get_task_context()->to_process_queue) {
    const struct pbl_task_call *call = msg;
    if (call->fn == nullptr) {
      s_deinit_sent = true;
    }
  }
  return 0;
}

int pbl_msgq_get(struct pbl_msgq *q, void *msg, pbl_timeout_t timeout) {
  return 0;
}

void pbl_msgq_purge(struct pbl_msgq *q) {
}

uint32_t pbl_msgq_num_used(const struct pbl_msgq *q) {
  return 0;
}

FAKE_VOID_FUNC(watchface_set_default_install_id, AppInstallId);

void compositor_reset_app_framebuffer_ownership(void) {
}

void status_bar_push_text(const char *text) {
}

const CompositorTransition *shell_get_open_compositor_animation(AppInstallId current_app_id,
                                                                AppInstallId next_app_id,
                                                                const LaunchConfigCommon *config) {
  return nullptr;
}

const CompositorTransition *shell_get_close_compositor_animation(AppInstallId current_app_id,
                                                                 AppInstallId next_app_id) {
  return nullptr;
}

// Both crash UI paths relaunch the default watchface once

FAKE_VOID_FUNC(watchface_launch_default, const CompositorTransition *);

void process_heap_init(struct pbl_heap *heap, PebbleTask task, void *start, void *end,
                       bool enable_heap_fuzzing, const PebbleProcessMd *app_md) {
  pbl_heap_init(heap, start, end, enable_heap_fuzzing);
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(app_manager) {
  process_manager_init();
  app_manager_init();

  s_deinit_sent = false;
  RESET_FAKE(watchface_launch_default);
  RESET_FAKE(app_install_release_md);
  RESET_FAKE(watchface_set_default_install_id);
  s_borked_watchface_loads = false;
  s_app_installed = true;
  s_app_running = false;
  s_fetched_app_id = INSTALL_ID_INVALID;
  s_num_app_fetches = 0;
  s_launcher_panic_error = 0;

  stub_thread_unprivileged(true);
}

PBL_TEST(app_manager, start_first) {
  pbl_test_assert(app_manager_get_current_app_md() == nullptr);

  app_manager_start_first_app();

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  pbl_test_assert(!s_deinit_sent);
  app_manager_get_task_context()->safe_to_kill = false;
}

PBL_TEST(app_manager, start_third_party) {
  test_app_manager__start_first();

  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_third_party_app.common,
  });

  // We've sent the deinit event to the first app, but it's going to continue running.
  pbl_test_assert(s_deinit_sent);
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  s_deinit_sent = false;

  // Now the app sets the safe_to_kill flag to true and sends a kill event back to
  // the launcher to get the app killed again. This calls close_current_app, which ends
  // up launching s_third_party_app because it's in the next app slot.
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(true /* gracefully */);

  // The second app should now be running.
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_third_party_app);
  app_manager_get_task_context()->safe_to_kill = false;
}

PBL_TEST(app_manager, start_third_party_and_crash_back_to_root) {
  test_app_manager__start_third_party();

  // Simulate a crash
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(false /* gracefully */);

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_root_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 1);
}

PBL_TEST(app_manager, start_borked_app) {
  test_app_manager__start_first();

  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_borked_app.common,
  });
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(true /* gracefully */);

  // The first app should still be running
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);

  // The borked app's md is released, not leaked
  pbl_test_assert_eq(app_install_release_md_fake.call_count, 2);
  pbl_test_assert(app_install_release_md_fake.arg0_history[1] == (PebbleProcessMd *)&s_borked_app);

  // It isn't the default watchface, so the default stays
  pbl_test_assert_eq(watchface_set_default_install_id_fake.call_count, 0);
}

// The running app is safe to kill, so the switch happens at once
static void prv_launch_borked_watchface(void) {
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_borked_watchface.common,
  });
}

// A default watchface that fails to start twice in a row is reverted, so the launcher stops
// relaunching it
PBL_TEST(app_manager, start_borked_default_watchface) {
  test_app_manager__start_first();

  prv_launch_borked_watchface();
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  pbl_test_assert_eq(watchface_set_default_install_id_fake.call_count, 0);

  prv_launch_borked_watchface();
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  pbl_test_assert_eq(watchface_set_default_install_id_fake.call_count, 1);
  pbl_test_assert_eq(watchface_set_default_install_id_fake.arg0_val, INSTALL_ID_INVALID);
}

// A start in between resets the count, so a one-off failure doesn't revert it
PBL_TEST(app_manager, default_watchface_failures_must_be_consecutive) {
  test_app_manager__start_first();

  prv_launch_borked_watchface();

  s_borked_watchface_loads = true;
  prv_launch_borked_watchface();
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_borked_watchface);

  // Back to the launcher, then the next relaunch fails again
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_launch_app.common,
  });
  s_borked_watchface_loads = false;
  s_app_installed = true;
  s_app_running = false;
  s_fetched_app_id = INSTALL_ID_INVALID;
  s_num_app_fetches = 0;
  s_launcher_panic_error = 0;
  prv_launch_borked_watchface();
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  pbl_test_assert_eq(watchface_set_default_install_id_fake.call_count, 0);
}

PBL_TEST(app_manager, start_third_party_and_force_close_back_to_first) {
  test_app_manager__start_third_party();

  s_deinit_sent = false;

  // Make the app get stuck in a syscall. This will indicate that the app is running
  // privileged.
  stub_thread_unprivileged(false);

  // Try to close the app.
  app_manager_close_current_app(true /* gracefully */);

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_third_party_app);
  pbl_test_assert(s_deinit_sent);

  // Simulate the deinit timer timing out instead of the app actually closing.
  app_manager_close_current_app(false /* gracefully */);

  // However it's still not ready to die.
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_third_party_app);

  // The trap has been set and eventually the syscall trap finds a good place to kill
  // the app.
  stub_thread_unprivileged(true);
  app_manager_close_current_app(false /* gracefully */);

  // The app should have exited to the root app.
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_root_app);
}

// A requested forced close launches the new app, not the launcher and crash UI
PBL_TEST(app_manager, requested_forced_close_launches_the_requested_app) {
  test_app_manager__start_third_party();
  s_deinit_sent = false;

  // The app is inside a syscall, so it can't be stopped straight away
  stub_thread_unprivileged(false);
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_launch_app.common,
    .forcefully = true,
    .kill_requested = true,
  });

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_third_party_app);
  pbl_test_assert(s_deinit_sent);

  // The syscall exit trap marks it safe to kill and posts the kill
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(false /* gracefully */);

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 0);
}

// A second launch while the requested close is pending doesn't turn it into a crash
PBL_TEST(app_manager, second_launch_keeps_a_pending_request) {
  test_app_manager__start_third_party();

  stub_thread_unprivileged(false);
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_launch_app.common,
    .forcefully = true,
    .kill_requested = true,
  });
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_root_app.common,
  });
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(false /* gracefully */);

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_root_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 0);
}

// Same, with the app stoppable at once
PBL_TEST(app_manager, requested_forced_close_outside_a_syscall_launches_the_requested_app) {
  test_app_manager__start_third_party();

  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_launch_app.common,
    .forcefully = true,
    .kill_requested = true,
  });

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 0);
}

// The request covers only that close, so a later crash is still a crash
PBL_TEST(app_manager, crash_after_a_requested_forced_close_is_still_a_crash) {
  test_app_manager__requested_forced_close_outside_a_syscall_launches_the_requested_app();

  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(false /* gracefully */);

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_root_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 1);
}

PBL_TEST(app_manager, watchface_crash_on_close) {
  test_app_manager__start_first();

  // Launch a new app with a panning animation. This will kick off the closing of the
  // current app.
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_third_party_app.common,
  });

  // We've sent the deinit event to the first app, but it's going to continue running.
  pbl_test_assert(s_deinit_sent);
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_launch_app);

  // However, the poor app is going to crash on the way out.
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(false /* gracefully */);

  // Make sure we correctly launch the root app with the right to left animation as opposed
  // to the panning animation we originally requested.
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_root_app);
}

PBL_TEST(app_manager, override_next_app_with_watchface_using_action_performed_exit_reason) {
  test_app_manager__start_first();

  // Check that the default exit reason is "not specified"
  const AppExitReason default_exit_reason = app_exit_reason_get();
  pbl_test_assert_eq(default_exit_reason, APP_EXIT_NOT_SPECIFIED);

  // Check that calling app_exit_reason_set() with an invalid exit reason does not change it
  app_exit_reason_set((AppExitReason)1337);
  pbl_test_assert_eq(app_exit_reason_get(), default_exit_reason);
  app_exit_reason_set(NUM_EXIT_REASONS);
  pbl_test_assert_eq(app_exit_reason_get(), default_exit_reason);
  app_exit_reason_set((AppExitReason)-1);
  pbl_test_assert_eq(app_exit_reason_get(), default_exit_reason);

  // Specify the exit reason to be that an action was performed successfully
  app_exit_reason_set(APP_EXIT_ACTION_PERFORMED_SUCCESSFULLY);

  // Check that closing the current app takes us to the watchface
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(true /* gracefully */);
  pbl_test_assert(app_manager_is_watchface_running());

  // Check that launching a new app resets the exit reason to the default reason
  pbl_test_assert(app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_third_party_app.common,
  }));
  pbl_test_assert_eq(app_exit_reason_get(), default_exit_reason);
}

// A kill posted for an app that has since been replaced doesn't close the new one
PBL_TEST(app_manager, kill_for_an_earlier_app_is_dropped) {
  test_app_manager__start_first();
  const uint8_t first_generation = process_manager_get_generation(PebbleTask_App);

  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_launch_new_app(&(AppLaunchConfig){
    .md = &s_third_party_app.common,
  });
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_third_party_app);

  app_manager_get_task_context()->safe_to_kill = true;
  process_manager_close_process(PebbleTask_App, false, first_generation);

  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_third_party_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 0);
}

// A deinit timeout that replaces the kill of a clean exit doesn't turn it into a crash
PBL_TEST(app_manager, timeout_after_a_clean_exit_is_not_a_crash) {
  test_app_manager__start_third_party();

  app_manager_get_task_context()->exited = true;
  app_manager_get_task_context()->safe_to_kill = true;
  process_manager_close_process(PebbleTask_App, false,
                                process_manager_get_generation(PebbleTask_App));

  pbl_test_assert(app_manager_get_current_app_md() != (PebbleProcessMd *)&s_third_party_app);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 0);
}

// Launches from any task run on Main, unless the app already runs
PBL_TEST(app_manager, put_launch_app_event) {
  test_app_manager__start_first();
  s_deinit_sent = false;

  s_app_running = true;
  app_manager_put_launch_app_event(&(AppLaunchEventConfig){.id = 1});
  pbl_test_assert(!s_deinit_sent);

  s_app_running = false;
  app_manager_put_launch_app_event(&(AppLaunchEventConfig){.id = 1});
  pbl_test_assert(s_deinit_sent);
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_close_current_app(true /* gracefully */);
  pbl_test_assert(app_manager_get_current_app_md() == (PebbleProcessMd *)&s_root_app);
  app_manager_get_task_context()->safe_to_kill = false;
}

PBL_TEST(app_manager, fetch_app) {
  app_manager_fetch_app(5, nullptr);
  pbl_test_assert_eq(s_num_app_fetches, 1);
  pbl_test_assert_eq(s_fetched_app_id, 5);

  // Not when uninstalled meanwhile, or in launcher panic
  s_app_installed = false;
  app_manager_fetch_app(5, nullptr);
  s_app_installed = true;
  s_launcher_panic_error = 1;
  app_manager_fetch_app(5, nullptr);
  pbl_test_assert_eq(s_num_app_fetches, 1);
}

// Analytics
///////////////////////////////////////////////////////////

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);

static char s_reported_name[32];
static uint32_t s_reported_second_ticks;

void sys_pbl_analytics_set_string(enum pbl_analytics_key key, const char *value) {
  if (key == PBL_ANALYTICS_KEY(watchface_name)) {
    strncpy(s_reported_name, value, sizeof(s_reported_name) - 1);
  }
}

void sys_pbl_analytics_set_unsigned(enum pbl_analytics_key key, uint32_t value) {
  if (key == PBL_ANALYTICS_KEY(app_tick_timer_second_subscribed)) {
    s_reported_second_ticks = value;
  }
}

static void prv_assert_heartbeat(const char *name, bool second_ticks) {
  // Each heartbeat starts from zero
  s_reported_second_ticks = 0;
  memset(s_reported_name, 0, sizeof(s_reported_name));
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, collector) {
    collector->collect();
  }
  pbl_test_assert_str_eq(s_reported_name, name);
  pbl_test_assert_eq(s_reported_second_ticks, second_ticks ? 1 : 0);
}

static void prv_switch_to(const PebbleProcessMd *md) {
  app_manager_get_task_context()->safe_to_kill = true;
  app_manager_launch_new_app(&(AppLaunchConfig){.md = md});
  pbl_test_assert(app_manager_get_current_app_md() == md);
}

PBL_TEST(app_manager, second_ticks_are_reported_with_the_watchface) {
  s_borked_watchface_loads = true;
  test_app_manager__start_first();

  prv_switch_to(&s_borked_watchface.common);
  prv_assert_heartbeat("Borked Watchface", false);

  // On every heartbeat
  app_manager_record_second_ticks();
  prv_assert_heartbeat("Borked Watchface", true);
  prv_assert_heartbeat("Borked Watchface", true);

  // Another app is open, and the heartbeat still names the watchface
  prv_switch_to(&s_third_party_app.common);
  prv_assert_heartbeat("Borked Watchface", true);

  prv_switch_to(&s_other_watchface.common);
  prv_assert_heartbeat("Other Watchface", false);
  prv_switch_to(&s_third_party_app.common);

  // Only a watchface counts
  app_manager_record_second_ticks();
  prv_assert_heartbeat("Other Watchface", false);
  app_manager_get_task_context()->safe_to_kill = false;
}
