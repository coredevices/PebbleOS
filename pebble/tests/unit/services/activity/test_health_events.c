/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/syscalls.h>

// Stubs

static PebbleTask s_current_task;
PebbleTask pebble_task_get_current(void) {
  return s_current_task;
}

const char *pebble_task_get_name(PebbleTask task) {
  return "task";
}

static bool s_allowed;
bool health_permission_allowed(PebbleTask task) {
  return s_allowed || (task == PebbleTask_Main);
}

static int s_notify_count;
static void *s_last_id;
void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  pbl_test_assert_ptr_eq(subscribers, &health_event_chan);
  s_notify_count++;
  s_last_id = data;
}

PBL_TEST_SETUP(health_events) {
  s_current_task = PebbleTask_Main;
  s_allowed = true;
  s_notify_count = 0;
  s_last_id = nullptr;
}

PBL_TEST_TEARDOWN(health_events) {
}

static void prv_notify_steps(uint32_t steps) {
  health_events_notify(&(struct health_event){
    .type = HealthEventMovementUpdate,
    .data.movement_update.steps = steps,
  });
}

PBL_TEST(health_events, every_task_reads_the_event) {
  prv_notify_steps(42);
  pbl_test_assert_eq(s_notify_count, 1);

  struct health_event event;
  const PebbleTask tasks[] = {PebbleTask_Main, PebbleTask_App, PebbleTask_Worker};
  for (unsigned int i = 0; i < 3; i++) {
    s_current_task = tasks[i];
    event = (struct health_event){};
    pbl_test_assert_eq(sys_health_events_get(s_last_id, &event), 0);
    pbl_test_assert_eq(event.type, HealthEventMovementUpdate);
    pbl_test_assert_eq(event.data.movement_update.steps, 42);
  }
}

PBL_TEST(health_events, events_are_read_in_order) {
  void *ids[3];
  for (unsigned int i = 0; i < 3; i++) {
    prv_notify_steps(i);
    ids[i] = s_last_id;
  }

  for (unsigned int i = 0; i < 3; i++) {
    struct health_event event;
    pbl_test_assert_eq(sys_health_events_get(ids[i], &event), 0);
    pbl_test_assert_eq(event.data.movement_update.steps, i);
  }
}

PBL_TEST(health_events, overwritten_events_are_not_read) {
  prv_notify_steps(1);
  void *first = s_last_id;
  for (unsigned int i = 0; i < 16; i++) {
    prv_notify_steps(2);
  }

  struct health_event event = {.type = HealthEventSleepUpdate};
  pbl_test_assert_eq(sys_health_events_get(first, &event), -ENOENT);
  pbl_test_assert_eq(event.type, HealthEventSleepUpdate);
  pbl_test_assert_eq(sys_health_events_get(s_last_id, &event), 0);
  pbl_test_assert_eq(event.type, HealthEventMovementUpdate);
}

PBL_TEST(health_events, no_permission_reads_nothing) {
  s_allowed = false;
  prv_notify_steps(7);

  // Whether the event is kept or not
  void *const ids[] = {s_last_id, (void *)(uintptr_t)0x7fffffff};
  for (unsigned int i = 0; i < 2; i++) {
    struct health_event event = {.type = HealthEventSleepUpdate};
    s_current_task = PebbleTask_App;
    pbl_test_assert_eq(sys_health_events_get(ids[i], &event), -EPERM);
    pbl_test_assert_eq(event.type, HealthEventSleepUpdate);
    pbl_test_assert_eq(event.data.movement_update.steps, 0);
    s_current_task = PebbleTask_Worker;
    pbl_test_assert_eq(sys_health_events_get(ids[i], &event), -EPERM);
    pbl_test_assert_eq(event.type, HealthEventSleepUpdate);
    pbl_test_assert_eq(event.data.movement_update.steps, 0);
  }

  struct health_event event;
  s_current_task = PebbleTask_Main;
  pbl_test_assert_eq(sys_health_events_get(s_last_id, &event), 0);
  pbl_test_assert_eq(event.data.movement_update.steps, 7);
}
