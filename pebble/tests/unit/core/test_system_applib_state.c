/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/sched.h>

#include <fake_mutex.h>
#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>

static struct pbl_thread *s_main_thread;
static PebbleTask s_current_task;
static bool s_kernel_running;
static bool s_irq_locked;

struct pbl_thread *pebble_task_get_thread(PebbleTask task) {
  return (task == PebbleTask_Main) ? s_main_thread : nullptr;
}

PebbleTask pebble_task_get_current(void) {
  return s_current_task;
}

bool pbl_kernel_is_running(void) {
  return s_kernel_running;
}

bool pbl_irq_is_locked(void) {
  return s_irq_locked;
}

void connection_service_state_init(ConnectionServiceState *state) {
}

void battery_state_service_state_init(BatteryStateServiceState *state) {
}

PBL_TEST_SETUP(system_applib_state) {
  fake_mutex_reset(false);
  s_main_thread = nullptr;
  s_current_task = PebbleTask_Main;
  s_kernel_running = false;
  s_irq_locked = false;
}

PBL_TEST_TEARDOWN(system_applib_state) {
  pbl_test_assert(fake_mutex_all_unlocked());
}

static void prv_boot(void) {
  s_kernel_running = true;
  s_main_thread = (struct pbl_thread *)&s_main_thread;
  system_applib_init();
}

PBL_TEST(system_applib_state, log_before_the_kernel_takes_no_mutex) {
  LogState *state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  pbl_test_assert(fake_mutex_all_unlocked());
  system_applib_release_log_state(state);
}

PBL_TEST(system_applib_state, log_of_a_thread_holds_the_mutex) {
  prv_boot();
  s_current_task = PebbleTask_SysWorkq;

  LogState *state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  pbl_test_assert(!fake_mutex_all_unlocked());
  pbl_test_assert(system_applib_get_log_state() == nullptr);

  system_applib_release_log_state(state);
  pbl_test_assert(fake_mutex_all_unlocked());
}

PBL_TEST(system_applib_state, log_with_interrupts_locked_takes_no_mutex) {
  prv_boot();
  s_irq_locked = true;

  LogState *state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  pbl_test_assert(fake_mutex_all_unlocked());

  s_irq_locked = false;
  system_applib_release_log_state(state);
}

PBL_TEST(system_applib_state, log_across_start_releases_what_it_took) {
  s_kernel_running = true;
  s_current_task = PebbleTask_SysWorkq;

  LogState *state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  pbl_test_assert(fake_mutex_all_unlocked());

  s_main_thread = (struct pbl_thread *)&s_main_thread;
  system_applib_init();

  system_applib_release_log_state(state);

  state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  system_applib_release_log_state(state);

  s_current_task = PebbleTask_Main;
  state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  system_applib_release_log_state(state);
}

PBL_TEST(system_applib_state, log_of_a_thread_without_a_task) {
  prv_boot();
  s_current_task = PebbleTask_Unknown;

  LogState *state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  pbl_test_assert(!fake_mutex_all_unlocked());
  pbl_test_assert(system_applib_get_log_state() == nullptr);

  system_applib_release_log_state(state);
  pbl_test_assert(fake_mutex_all_unlocked());

  state = system_applib_get_log_state();
  pbl_test_assert(state != nullptr);
  system_applib_release_log_state(state);
}
