/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "test_alarm_common.h"

// Stubs
#include "fake_pfs.h"

#include <pbl/kernel/time.h>
#include <pbl/util/units.h>

#include <fake_work.h>

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Counter variables
static int s_alarm_timer_timeout_ms = 0;
static bool s_activity_tracking_on = true;
static ActivitySleepState s_sleep_state = ActivitySleepStateUnknown;
static int32_t s_vmc;

bool activity_tracking_on(void) {
  return s_activity_tracking_on;
}

bool activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  pbl_test_assert_eq(history_len, 1);
  if (metric == ActivityMetricSleepState) {
    *history = s_sleep_state;
    return true;
  }
  if (metric == ActivityMetricLastVMC) {
    *history = s_vmc;
    return true;
  }
  return false;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Fakes

time_t pbl_realtime(void) {
  return s_current_day + prv_hours_and_minutes_to_seconds(s_current_hour, s_current_minute);
}

uint64_t pbl_realtime_ms(void) {
  return (uint64_t)pbl_realtime() * 1000U;
}

uint64_t pbl_uptime_ticks(void) {
  return 0;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Setup

PBL_TEST_SETUP(alarm) {
  fake_work_cleanup();
  s_num_timeline_adds = 0;
  s_num_timeline_removes = 0;
  s_num_alarm_events_put = 0;
  s_alarm_timer_timeout_ms = 0;
  s_num_alarms_fired = 0;
  s_activity_tracking_on = true;
  s_sleep_state = ActivitySleepStateUnknown;
  s_vmc = 0;
  s_defer_sys_work_callbacks = false;
  s_pending_sys_work_callback = nullptr;
  s_pending_sys_work_data = nullptr;

  s_current_hour = 0;
  s_current_minute = 0;
  // Default to Thursday
  s_current_day = s_thursday;

  timeline_item_destroy(s_last_timeline_item_added);
  s_last_timeline_item_added = nullptr;
  s_last_timeline_item_removed_uuid = (Uuid){};
  memset(s_fake_pin_records, 0, sizeof(s_fake_pin_records));

  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");

  pbl_cron_init();

  alarm_init();
  alarm_service_enable_alarms(true);
}

PBL_TEST_TEARDOWN(alarm) {
  pbl_cron_deinit();
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Basic Store / Get Tests

PBL_TEST(alarm, alarm_create_recurring_daily) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 5, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 5, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 6, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
}

PBL_TEST(alarm, alarm_create_recurring_weekends) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 5, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 5, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 6, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
}

PBL_TEST(alarm, alarm_create_recurring_weekdays) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 5, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 5, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 6, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
}

PBL_TEST(alarm, alarm_create_just_once) {
  AlarmId id;
  // It's currently Thursday @ 00:00
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  id = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  id = alarm_create(&(AlarmInfo){.hour = 5, .minute = 14, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id, 5, 14, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 14, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id, 6, 14, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
}

PBL_TEST(alarm, alarm_create_recurring_custom) {
  AlarmId id;
  bool custom_schedule1[7] = {true, false, true, false, false, true, true};
  id = alarm_create(&(AlarmInfo){
    .hour = 3,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule1
  });
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_CUSTOM, custom_schedule1);

  bool custom_schedule2[7] = {false, false, false, false, false, true, false};
  id = alarm_create(&(AlarmInfo){
    .hour = 4,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule2
  });
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_CUSTOM, custom_schedule2);

  bool custom_schedule3[7] = {true, true, true, true, true, true, true};
  id = alarm_create(&(AlarmInfo){
    .hour = 5,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule3
  });
  prv_assert_alarm_config(id, 5, 14, false, ALARM_KIND_CUSTOM, custom_schedule3);

  // FIXME:
  bool custom_schedule4[7] = {false, false, false, false, false, false, false};
  id = alarm_create(&(AlarmInfo){
    .hour = 6,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule4
  });
  prv_assert_alarm_config(id, 6, 14, false, ALARM_KIND_CUSTOM, custom_schedule4);
}

PBL_TEST(alarm, alarm_set_time) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id1, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  alarm_set_time(id1, 5, 6);
  prv_assert_alarm_config(id1, 5, 6, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  id2 = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id2, 4, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  alarm_set_time(id2, 23, 56);
  prv_assert_alarm_config(id2, 23, 56, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);

  alarm_set_time(id1, 15, 16);
  prv_assert_alarm_config(id1, 15, 16, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  alarm_set_time(id2, 23, 46);
  prv_assert_alarm_config(id2, 23, 46, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
}

PBL_TEST(alarm, alarm_set_recurring_daily) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  alarm_set_kind(id, ALARM_KIND_EVERYDAY);
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  bool custom_schedule1[7] = {true, false, true, false, false, true, true};
  id = alarm_create(&(AlarmInfo){
    .hour = 4,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule1
  });
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_CUSTOM, custom_schedule1);
  alarm_set_kind(id, ALARM_KIND_EVERYDAY);
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
}

PBL_TEST(alarm, alarm_set_recurring_weekends) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  alarm_set_kind(id, ALARM_KIND_WEEKENDS);
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);

  bool custom_schedule1[7] = {true, false, true, false, false, true, true};
  id = alarm_create(&(AlarmInfo){
    .hour = 4,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule1
  });
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_CUSTOM, custom_schedule1);
  alarm_set_kind(id, ALARM_KIND_WEEKENDS);
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
}

PBL_TEST(alarm, alarm_set_recurring_weekdays) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  alarm_set_kind(id, ALARM_KIND_WEEKDAYS);
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);

  bool custom_schedule1[7] = {true, false, true, false, false, true, true};
  id = alarm_create(&(AlarmInfo){
    .hour = 4,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &custom_schedule1
  });
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_CUSTOM, custom_schedule1);
  alarm_set_kind(id, ALARM_KIND_WEEKDAYS);
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
}

PBL_TEST(alarm, alarm_set_custom) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  bool custom_schedule1[7] = {true, false, true, false, false, true, true};
  alarm_set_custom(id, custom_schedule1);
  prv_assert_alarm_config(id, 3, 14, false, ALARM_KIND_CUSTOM, custom_schedule1);

  id = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  bool custom_schedule2[7] = {true, false, false, false, false, true, false};
  alarm_set_custom(id, custom_schedule2);
  prv_assert_alarm_config(id, 4, 14, false, ALARM_KIND_CUSTOM, custom_schedule2);
}

PBL_TEST(alarm, alarm_get_custom_days) {
  AlarmId id1, id2;

  bool schedule_1[7] = {true, false, false, false, false, false, true};
  bool verify_schedule_1[7] = {false, false, false, false, false, false, false};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 3,
    .minute = 14,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 3, 14, false, ALARM_KIND_CUSTOM, schedule_1);
  alarm_get_custom_days(id1, verify_schedule_1);
  prv_assert_alarm_config(id1, 3, 14, false, ALARM_KIND_CUSTOM, verify_schedule_1);

  bool schedule_2[7] = {false, false, true, false, false, true, false};
  bool verify_schedule_2[7] = {false, false, false, false, false, false, false};
  id2 = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  alarm_set_custom(id2, schedule_2);
  prv_assert_alarm_config(id2, 4, 14, false, ALARM_KIND_CUSTOM, schedule_2);
  alarm_get_custom_days(id2, verify_schedule_2);
  prv_assert_alarm_config(id2, 4, 14, false, ALARM_KIND_CUSTOM, verify_schedule_2);
}

PBL_TEST(alarm, alarm_get_string_for_custom) {
  bool schedule_1[7] = {true, false, false, false, false, false, true};
  char alarm_day_text_1[32] = {};
  alarm_get_string_for_custom(schedule_1, alarm_day_text_1);
  pbl_test_assert_str_eq(alarm_day_text_1, "Sat,Sun");

  bool schedule_2[7] = {true, true, true, true, true, true, true};
  char alarm_day_text_2[32] = {};
  alarm_get_string_for_custom(schedule_2, alarm_day_text_2);
  pbl_test_assert_str_eq(alarm_day_text_2, "Mon,Tue,Wed,Thu,Fri,Sat,Sun");

  bool schedule_3[7] = {false, true, false, false, false, false, false};
  char alarm_day_text_3[32] = {};
  alarm_get_string_for_custom(schedule_3, alarm_day_text_3);
  pbl_test_assert_str_eq(alarm_day_text_3, "Mondays");

  bool schedule_4[7] = {false, false, true, false, false, false, false};
  char alarm_day_text_4[32] = {};
  alarm_get_string_for_custom(schedule_4, alarm_day_text_4);
  pbl_test_assert_str_eq(alarm_day_text_4, "Tuesdays");

  bool schedule_5[7] = {false, false, false, true, false, false, false};
  char alarm_day_text_5[32] = {};
  alarm_get_string_for_custom(schedule_5, alarm_day_text_5);
  pbl_test_assert_str_eq(alarm_day_text_5, "Wednesdays");

  bool schedule_6[7] = {false, false, false, false, true, false, false};
  char alarm_day_text_6[32] = {};
  alarm_get_string_for_custom(schedule_6, alarm_day_text_6);
  pbl_test_assert_str_eq(alarm_day_text_6, "Thursdays");

  bool schedule_7[7] = {false, false, false, false, false, true, false};
  char alarm_day_text_7[32] = {};
  alarm_get_string_for_custom(schedule_7, alarm_day_text_7);
  pbl_test_assert_str_eq(alarm_day_text_7, "Fridays");

  bool schedule_8[7] = {false, false, false, false, false, false, true};
  char alarm_day_text_8[32] = {};
  alarm_get_string_for_custom(schedule_8, alarm_day_text_8);
  pbl_test_assert_str_eq(alarm_day_text_8, "Saturdays");

  bool schedule_9[7] = {true, false, false, false, false, false, false};
  char alarm_day_text_9[32] = {};
  alarm_get_string_for_custom(schedule_9, alarm_day_text_9);
  pbl_test_assert_str_eq(alarm_day_text_9, "Sundays");
}

PBL_TEST(alarm, alarm_set_get_enabled) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  pbl_test_assert_eq(s_num_timeline_adds, 3);
  pbl_test_assert_eq(s_num_timeline_removes, 0);

  alarm_set_enabled(id1, false);
  prv_assert_alarm_config(id1, 3, 14, true, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 3);
  pbl_test_assert_eq(s_num_timeline_removes, 3);

  alarm_set_enabled(id1, true);
  prv_assert_alarm_config(id1, 3, 14, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 6);
  pbl_test_assert_eq(s_num_timeline_removes, 3);

  id2 = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  pbl_test_assert_eq(s_num_timeline_adds, 9);
  pbl_test_assert_eq(s_num_timeline_removes, 3);

  alarm_set_enabled(id2, false);
  prv_assert_alarm_config(id2, 4, 14, true, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 12);
  pbl_test_assert_eq(s_num_timeline_removes, 9);

  AlarmId invalid_id = 7;
  alarm_set_enabled(invalid_id, false);
  pbl_test_assert_eq(s_num_timeline_adds, 12);
  pbl_test_assert_eq(s_num_timeline_removes, 9);
}

PBL_TEST(alarm, alarm_delete) {
  AlarmId id1, id2, id4;
  id1 = alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  id2 = alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  alarm_delete(id1);
  prv_assert_alarm_config_absent(id1);
  assert_alarm_pins_absent(id1);
  alarm_delete(id2);
  prv_assert_alarm_config_absent(id2);
  assert_alarm_pins_absent(id2);
  alarm_create(&(AlarmInfo){.hour = 13, .minute = 13, .kind = ALARM_KIND_WEEKDAYS});
  id4 = alarm_create(&(AlarmInfo){.hour = 14, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});
  alarm_create(&(AlarmInfo){.hour = 15, .minute = 15, .kind = ALARM_KIND_WEEKDAYS});
  alarm_create(&(AlarmInfo){.hour = 16, .minute = 16, .kind = ALARM_KIND_WEEKDAYS});
  alarm_delete(id4);
  prv_assert_alarm_config_absent(id4);
  assert_alarm_pins_absent(id4);
  alarm_create(&(AlarmInfo){.hour = 17, .minute = 17, .kind = ALARM_KIND_WEEKENDS});

  for (int i = 0; i < MAX_CONFIGURED_ALARMS; ++i) {
    alarm_delete(i);
    prv_assert_alarm_config_absent(i);
    assert_alarm_pins_absent(i);
  }

  alarm_delete(1);
}

PBL_TEST(alarm, snooze_delay) {
  int delay;
  delay = alarm_get_snooze_delay();
  pbl_test_assert_eq(delay, 10);
  alarm_set_snooze_delay(15);

  delay = alarm_get_snooze_delay();
  pbl_test_assert_eq(delay, 15);
}

PBL_TEST(alarm, set_snooze_alarm) {
  alarm_set_snooze_alarm();
  pbl_test_assert_eq(fake_work_timeout_ms(&s_snooze_timer),
                     alarm_get_snooze_delay() * PBL_SEC_PER_MIN * PBL_MSEC_PER_SEC);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
  fake_work_fire(&s_snooze_timer);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
}

PBL_TEST(alarm, get_string_for_kind) {
  bool all_caps = false;
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_EVERYDAY, all_caps), "Every Day");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_WEEKDAYS, all_caps), "Weekdays");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_WEEKENDS, all_caps), "Weekends");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_JUST_ONCE, all_caps), "Once");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_CUSTOM, all_caps), "Custom");

  all_caps = true;
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_EVERYDAY, all_caps), "EVERY DAY");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_WEEKDAYS, all_caps), "WEEKDAYS");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_WEEKENDS, all_caps), "WEEKENDS");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_JUST_ONCE, all_caps), "ONCE");
  pbl_test_assert_str_eq(alarm_get_string_for_kind(ALARM_KIND_CUSTOM, all_caps), "CUSTOM");
}

PBL_TEST(alarm, handle_clock_change) {
  alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_WEEKENDS});
  alarm_create(&(AlarmInfo){.hour = 13, .minute = 14, .kind = ALARM_KIND_WEEKDAYS});

  s_current_hour = 12;
  s_current_minute = 14;
  alarm_handle_clock_change();

  s_current_hour = 13;
  s_current_minute = 14;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
//! Alarm Timeline Pin Tests

PBL_TEST(alarm, pin_add) {
  const AlarmId dummy_alarm_id = 0;
  const AlarmKind alarm_kind = ALARM_KIND_WEEKENDS;
  Uuid added_pin_uuid;
  alarm_pin_add(s_monday, dummy_alarm_id, AlarmType_Basic, alarm_kind, &added_pin_uuid);
  pbl_test_assert(uuid_equal(&added_pin_uuid, &s_last_timeline_item_added->header.id));

  AttributeList *pin_attr_list = &s_last_timeline_item_added->attr_list;

  const uint32_t pin_icon_tiny = attribute_get_uint32(pin_attr_list, AttributeIdIconTiny, 0);
  pbl_test_assert_eq(pin_icon_tiny, (uint32_t)TIMELINE_RESOURCE_ALARM_CLOCK);

  const char *pin_title = attribute_get_string(pin_attr_list, AttributeIdTitle, nullptr);
  pbl_test_assert_str_eq(pin_title, "Alarm");

  const char *pin_subtitle = attribute_get_string(pin_attr_list, AttributeIdSubtitle, nullptr);
  pbl_test_assert_str_eq(pin_subtitle, alarm_get_string_for_kind(alarm_kind, false /* all_caps */));

  const AlarmKind pin_alarm_kind =
      (AlarmKind)attribute_get_uint8(pin_attr_list, AttributeIdAlarmKind, 0);
  pbl_test_assert_eq(pin_alarm_kind, alarm_kind);

  pbl_test_assert_eq(s_last_timeline_item_added->action_group.num_actions, 1);

  const TimelineItemAction *alarm_action = s_last_timeline_item_added->action_group.actions;
  pbl_test_assert_eq(alarm_action->id, dummy_alarm_id);
  pbl_test_assert_eq(alarm_action->type, TimelineItemActionTypeOpenWatchApp);

  const AttributeList *action_attr_list = &alarm_action->attr_list;

  const char *action_title = attribute_get_string(action_attr_list, AttributeIdTitle, nullptr);
  pbl_test_assert_str_eq(action_title, "Edit");
}

PBL_TEST(alarm, language_change_rebuilds_pins) {
  alarm_create(&(AlarmInfo){.hour = 3, .minute = 14, .kind = ALARM_KIND_EVERYDAY});
  alarm_create(&(AlarmInfo){.hour = 4, .minute = 14, .kind = ALARM_KIND_JUST_ONCE});
  const int num_pins = s_num_timeline_adds;
  pbl_test_assert(num_pins > 0);

  pbl_test_assert(s_language_change_event_info);
  PebbleEvent event = {.type = PEBBLE_LANGUAGE_CHANGE_EVENT};
  s_language_change_event_info->handler(&event, s_language_change_event_info->context);
  pbl_test_assert_eq(s_num_timeline_removes, num_pins);
  pbl_test_assert_eq(s_num_timeline_adds, 2 * num_pins);
}

PBL_TEST(alarm, pin_remove) {
  const AlarmId dummy_alarm_id = 0;
  Uuid pin_uuid;
  alarm_pin_add(s_monday, dummy_alarm_id, AlarmType_Basic, ALARM_KIND_WEEKENDS, &pin_uuid);
  alarm_pin_remove(&pin_uuid);
  pbl_test_assert(uuid_equal(&pin_uuid, &s_last_timeline_item_removed_uuid));
}

PBL_TEST(alarm, reload_removes_untracked_future_pins) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 7, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  AlarmStorageKey key = {.id = id, .type = ALARM_DATA_PINS};
  Uuid tracked[3];
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/alarms", 1024));
  pbl_test_assert_ok(pbl_settings_get(&file, &key, sizeof(key), tracked, sizeof(tracked)));
  pbl_settings_close(&file);

  const Uuid alarm_source = UUID_ALARMS_DATA_SOURCE;
  const Uuid other_source = UUID_REMINDERS_DATA_SOURCE;
  const Uuid orphan = {.byte0 = 1};
  const Uuid past = {.byte0 = 2};
  const Uuid unrelated = {.byte0 = 3};
  prv_fake_pin_record_add(orphan, alarm_source, pbl_realtime() + PBL_SEC_PER_HOUR, LayoutIdAlarm);
  prv_fake_pin_record_add(past, alarm_source, pbl_realtime() - PBL_SEC_PER_HOUR, LayoutIdAlarm);
  prv_fake_pin_record_add(unrelated, other_source, pbl_realtime() + PBL_SEC_PER_HOUR,
                          LayoutIdAlarm);
  prv_fake_pin_record_add(tracked[0], alarm_source, pbl_realtime() + PBL_SEC_PER_HOUR,
                          LayoutIdAlarm);

  const int removes_before = s_num_timeline_removes;
  alarm_handle_clock_change();

  pbl_test_assert(!s_fake_pin_records[0].exists);
  pbl_test_assert(s_fake_pin_records[1].exists);
  pbl_test_assert(s_fake_pin_records[2].exists);
  pbl_test_assert(!s_fake_pin_records[3].exists);
  pbl_test_assert_eq(s_num_timeline_removes - removes_before, 4);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
//! More Advanced Tests

PBL_TEST(alarm, recurring_daily_alarm_timeout_ahead) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 3);

  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, recurring_daily_alarm_timeout_behind) {
  AlarmId id;
  s_current_hour = 11;
  s_current_minute = 30;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 3);

  // Alarm set for tomorrow, so add 24 hours.
  s_current_hour = 10 + 24;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, recurring_daily_alarm) {
  time_t next_alarm_time = 0;
  alarm_get_next_enabled_alarm(&next_alarm_time);
  pbl_test_assert_eq(next_alarm_time, 0);

  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 3);

  alarm_get_next_enabled_alarm(&next_alarm_time);
  pbl_test_assert_eq(next_alarm_time, s_current_day + 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  id2 = alarm_create(&(AlarmInfo){.hour = 11, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 6);
  pbl_test_assert_eq(s_num_timeline_removes, 0);

  alarm_get_next_enabled_alarm(&next_alarm_time);
  pbl_test_assert_eq(next_alarm_time, s_current_day + 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  pbl_test_assert_eq(s_num_timeline_adds, 13);
  pbl_test_assert_eq(s_num_timeline_removes, 6);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
  pbl_test_assert_eq(s_num_timeline_adds, 20);
  pbl_test_assert_eq(s_num_timeline_removes, 12);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_friday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 3);
  pbl_test_assert_eq(s_num_alarm_events_put, 3);
  pbl_test_assert_eq(s_num_timeline_adds, 27);
  pbl_test_assert_eq(s_num_timeline_removes, 18);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 4);
  pbl_test_assert_eq(s_num_alarm_events_put, 4);
  pbl_test_assert_eq(s_num_timeline_adds, 34);
  pbl_test_assert_eq(s_num_timeline_removes, 24);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 5);
  pbl_test_assert_eq(s_num_alarm_events_put, 5);
  pbl_test_assert_eq(s_num_timeline_adds, 41);
  pbl_test_assert_eq(s_num_timeline_removes, 30);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 6);
  pbl_test_assert_eq(s_num_alarm_events_put, 6);
  pbl_test_assert_eq(s_num_timeline_adds, 48);
  pbl_test_assert_eq(s_num_timeline_removes, 36);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_sunday; // Make sure the wday can wrap properly
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 7);
  pbl_test_assert_eq(s_num_alarm_events_put, 7);
  pbl_test_assert_eq(s_num_timeline_adds, 55);
  pbl_test_assert_eq(s_num_timeline_removes, 42);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());
}

PBL_TEST(alarm, recurring_weekends_alarm_timeout_ahead) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);

  // It's currently Thursday @ 00:00. The alarm shouldn't go off for over 2 days + 10:30
  s_current_hour = 10;
  s_current_minute = 29;
  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);
  // Only 1 pin should be added (for Saturday)
  pbl_test_assert_eq(s_num_timeline_adds, 1);

  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_timeline_adds, 3);
}

PBL_TEST(alarm, recurring_weekends_alarm_timeout_behind) {
  AlarmId id;
  s_current_hour = 11;
  s_current_minute = 30;
  s_current_day = s_saturday;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  // Only 1 pin should be added (for Sunday)
  pbl_test_assert_eq(s_num_timeline_adds, 1);
}

PBL_TEST(alarm, recurring_weekends_alarm) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  // Only 1 pin should be added (for Saturday)
  pbl_test_assert_eq(s_num_timeline_adds, 1);

  id2 = alarm_create(&(AlarmInfo){.hour = 11, .minute = 30, .kind = ALARM_KIND_WEEKENDS});
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_WEEKENDS, s_weekend_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 2);

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  pbl_test_assert_eq(s_num_timeline_adds, 6);
  pbl_test_assert_eq(s_num_timeline_removes, 2);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
  pbl_test_assert_eq(s_num_timeline_adds, 9);
  pbl_test_assert_eq(s_num_timeline_removes, 5);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_sunday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 3);
  pbl_test_assert_eq(s_num_alarm_events_put, 3);
  pbl_test_assert_eq(s_num_timeline_adds, 11);
  pbl_test_assert_eq(s_num_timeline_removes, 7);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again, but not until Saturday
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 4);
  pbl_test_assert_eq(s_num_alarm_events_put, 4);
  pbl_test_assert_eq(s_num_timeline_adds, 12);
  pbl_test_assert_eq(s_num_timeline_removes, 8);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());
}

PBL_TEST(alarm, recurring_weekday_alarm_timeout_ahead) {
  AlarmId id;
  s_current_day = s_saturday;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  // Only 1 pin should be added (for Monday)
  pbl_test_assert_eq(s_num_timeline_adds, 1);
}

PBL_TEST(alarm, recurring_weekday_alarm_timeout_behind) {
  AlarmId id;
  s_current_hour = 11;
  s_current_minute = 30;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  // Only 1 pin should be added (for Friday)
  pbl_test_assert_eq(s_num_timeline_adds, 1);
}

PBL_TEST(alarm, recurring_weekday_alarm) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  // 2 pins should be added (for Thursday / Friday)
  pbl_test_assert_eq(s_num_timeline_adds, 2);

  id2 = alarm_create(&(AlarmInfo){.hour = 11, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  pbl_test_assert_eq(s_num_timeline_adds, 4);

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  pbl_test_assert_eq(s_num_timeline_adds, 8);
  pbl_test_assert_eq(s_num_timeline_removes, 4);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
  pbl_test_assert_eq(s_num_timeline_adds, 11);
  pbl_test_assert_eq(s_num_timeline_removes, 7);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_friday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 3);
  pbl_test_assert_eq(s_num_alarm_events_put, 3);
  pbl_test_assert_eq(s_num_timeline_adds, 14);
  pbl_test_assert_eq(s_num_timeline_removes, 9);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again, but not until Monday
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 4);
  pbl_test_assert_eq(s_num_alarm_events_put, 4);
  pbl_test_assert_eq(s_num_timeline_adds, 17);
  pbl_test_assert_eq(s_num_timeline_removes, 11);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());
}

PBL_TEST(alarm, just_once_alarm_timeout_ahead) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  // It's currently Thursday @ 00:00
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  // Only 1 pin should be added
  pbl_test_assert_eq(s_num_timeline_adds, 1);
}

PBL_TEST(alarm, just_once_alarm_timeout_behind) {
  AlarmId id;
  s_current_hour = 11;
  s_current_minute = 30;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  bool just_once_schedule_friday[7] = {false, false, false, false, false, true, false};
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_JUST_ONCE, just_once_schedule_friday);
  // Only 1 pin should be added
  pbl_test_assert_eq(s_num_timeline_adds, 1);
}

PBL_TEST(alarm, just_once_alarm) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  // It's currently Thursday @ 00:00
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  // Only 1 pin should be added
  pbl_test_assert_eq(s_num_timeline_adds, 1);

  id2 = alarm_create(&(AlarmInfo){.hour = 11, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  // Only 1 pin should be added
  pbl_test_assert_eq(s_num_timeline_adds, 2);

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  prv_assert_alarm_config(id1, 10, 30, true, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  pbl_test_assert_eq(s_num_timeline_adds, 4);
  pbl_test_assert_eq(s_num_timeline_removes, 2);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. No alarms should be up
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
  prv_assert_alarm_config(id2, 11, 30, true, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
  pbl_test_assert_eq(s_num_timeline_adds, 5);
  pbl_test_assert_eq(s_num_timeline_removes, 3);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());
}

PBL_TEST(alarm, custom_alarm_everyday) {
  AlarmId id1;

  bool schedule_1[7] = {true, true, true, true, true, true, true};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_CUSTOM, schedule_1);

  // It's currently Thursday @ 00:00.

  s_current_day = s_friday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);

  s_current_day = s_sunday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 3);

  s_current_day = s_monday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 4);

  s_current_day = s_tuesday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 5);

  s_current_day = s_wednesday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 6);
}

PBL_TEST(alarm, custom_alarm_weekends_and_weekday) {
  AlarmId id1;

  bool schedule_1[7] = {true, false, false, true, false, false, true};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_CUSTOM, schedule_1);

  // It's currently Thursday @ 00:00.

  s_current_day = s_friday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);

  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);

  s_current_day = s_sunday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_monday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);

  s_current_day = s_tuesday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);

  s_current_day = s_wednesday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
}

PBL_TEST(alarm, custom_alarm_partial_weekdays) {
  AlarmId id1;

  bool schedule_1[7] = {false, true, true, true, true, false, false};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_CUSTOM, schedule_1);

  // It's currently Thursday @ 00:00.

  s_current_day = s_friday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_sunday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_monday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_tuesday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);

  s_current_day = s_wednesday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 3);
}

PBL_TEST(alarm, custom_alarm_weekends) {
  AlarmId id1, id2;

  bool schedule_1[7] = {true, false, false, false, false, false, true};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_CUSTOM, schedule_1);

  // Only 1 pin should be added (for Saturday)
  pbl_test_assert_eq(s_num_timeline_adds, 1);

  id2 = alarm_create(&(AlarmInfo){
    .hour = 11,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_CUSTOM, schedule_1);
  pbl_test_assert_eq(s_num_timeline_adds, 2);

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_saturday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  pbl_test_assert_eq(s_num_timeline_adds, 6);
  pbl_test_assert_eq(s_num_timeline_removes, 2);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
  pbl_test_assert_eq(s_num_timeline_adds, 9);
  pbl_test_assert_eq(s_num_timeline_removes, 5);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // First alarm goes off. Second one should be up
  s_current_hour = 10;
  s_current_minute = 30;
  s_current_day = s_sunday;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 3);
  pbl_test_assert_eq(s_num_alarm_events_put, 3);
  pbl_test_assert_eq(s_num_timeline_adds, 11);
  pbl_test_assert_eq(s_num_timeline_removes, 7);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());

  // Second alarm goes off. First one should be up again, but not until Saturday
  s_current_hour = 11;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 4);
  pbl_test_assert_eq(s_num_alarm_events_put, 4);
  pbl_test_assert_eq(s_num_timeline_adds, 12);
  pbl_test_assert_eq(s_num_timeline_removes, 8);
  pbl_test_assert_eq(s_last_timeline_item_added->header.timestamp, pbl_realtime());
}

PBL_TEST(alarm, custom_alarm_no_alarm) {
  AlarmId id1;

  bool schedule_1[7] = {false, false, false, false, false, false, false};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_CUSTOM, schedule_1);

  pbl_test_assert_eq(s_alarm_timer_timeout_ms, 0);
}

PBL_TEST(alarm, custom_alarm_multiple) {
  AlarmId id1, id2;

  // Alarm set for Tuesday and Saturday
  bool schedule_1[7] = {false, false, true, false, false, false, true};
  id1 = alarm_create(&(AlarmInfo){
    .hour = 1,
    .minute = 30,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_1
  });
  prv_assert_alarm_config(id1, 1, 30, false, ALARM_KIND_CUSTOM, schedule_1);
  // It's currently Thursday @ 00:00, 2 days + 1:30 till next alarm
  /* pbl_test_assert_eq(s_alarm_timer_timeout_ms, */
  /*                   (SECONDS_PER_DAY * 2 + prv_hours_and_minutes_to_seconds(1, 30)) * 1000); */

  s_current_day = s_sunday;
  s_current_hour = 12;
  s_current_minute = 15;
  pbl_cron_wakeup();
  bool schedule_2[7] = {false, true, false, false, false, false, false};
  id2 = alarm_create(&(AlarmInfo){
    .hour = 13,
    .minute = 15,
    .kind = ALARM_KIND_CUSTOM,
    .scheduled_days = &schedule_2
  });
  prv_assert_alarm_config(id2, 13, 15, false, ALARM_KIND_CUSTOM, schedule_2);
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_day = s_tuesday;
  s_current_hour = 1;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
}

PBL_TEST(alarm, disable_upcoming_alarm) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  id2 = alarm_create(&(AlarmInfo){.hour = 11, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  // Disable the 10:30 alarm
  alarm_set_enabled(id1, false);

  // The 10:30 alarm should not have gone off
  s_current_hour = 11;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);

  // Disable the 11:30 alarm
  alarm_set_enabled(id2, false);

  // The 11:30 alarm should not go off either
  s_current_hour = 12;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);

  // Enable the 11:30 alarm - now it should go off
  s_current_hour = 11;
  alarm_set_enabled(id2, true);
  s_current_hour = 12;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, delete_upcoming_alarm) {
  AlarmId id1, id2;
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id1, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  id2 = alarm_create(&(AlarmInfo){.hour = 11, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  prv_assert_alarm_config(id2, 11, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);

  // Delete the 10:30 alarm
  alarm_delete(id1);

  // The 10:30 alarm should not go off
  s_current_hour = 11;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);

  // Delete the 11:30 alarm
  alarm_delete(id2);

  // The 11:30 alarm should not go off either
  s_current_hour = 12;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);
}

PBL_TEST(alarm, alarm_type_change_updates_timeout) {
  AlarmId id;
  id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_WEEKDAYS, s_weekday_schedule);
  // 2 pins should be added (for Thursday / Friday)
  pbl_test_assert_eq(s_num_timeline_adds, 2);

  alarm_set_kind(id, ALARM_KIND_WEEKENDS);

  // Alarm should not go off on Thursday anymore
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 0);

  // Alarm should go off on the weekend
  s_current_day = s_saturday;
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, alarm_get_next_enabled_alarm) {
  // Declarations
  time_t next_alarm = 0;
  time_t time_until_alarm = 0;
  bool at_least_one_alarm_enabled = false;
  bool alarm_is_scheduled = false;
  AlarmId id1, id2;

  // No alarms scheduled
  at_least_one_alarm_enabled = alarm_get_next_enabled_alarm(&next_alarm);
  pbl_test_assert(!at_least_one_alarm_enabled);
  pbl_test_assert_eq(next_alarm, 0);

  // Schedule an alarm, it becomes the next alarm
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  at_least_one_alarm_enabled = alarm_get_next_enabled_alarm(&next_alarm);
  pbl_test_assert(at_least_one_alarm_enabled);
  alarm_is_scheduled = alarm_get_time_until(id1, &time_until_alarm);
  pbl_test_assert(alarm_is_scheduled);
  pbl_test_assert_eq(next_alarm, pbl_realtime() + time_until_alarm);

  // Schedule another alarm before the previous alarm, it becomes the next alarm
  id2 = alarm_create(&(AlarmInfo){.hour = 9, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  at_least_one_alarm_enabled = alarm_get_next_enabled_alarm(&next_alarm);
  pbl_test_assert(at_least_one_alarm_enabled);
  alarm_is_scheduled = alarm_get_time_until(id2, &time_until_alarm);
  pbl_test_assert(alarm_is_scheduled);
  pbl_test_assert_eq(next_alarm, pbl_realtime() + time_until_alarm);

  // Disable both alarms, now there is no next alarm
  alarm_set_enabled(id1, false);
  alarm_set_enabled(id2, false);
  at_least_one_alarm_enabled = alarm_get_next_enabled_alarm(&next_alarm);
  pbl_test_assert(!at_least_one_alarm_enabled);
}

PBL_TEST(alarm, alarm_is_next_enabled_alarm_smart) {
  // Declarations
  AlarmId id1;
  AlarmId id2;
  AlarmId id3;

  // No alarms scheduled, our function should return false
  pbl_test_assert(!alarm_is_next_enabled_alarm_smart());

  // Schedule a basic (non-smart) alarm, our function should return false
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  pbl_test_assert(!alarm_is_next_enabled_alarm_smart());

  // Schedule a smart alarm before the basic alarm, our function should return true
  id2 = alarm_create(&(AlarmInfo){.hour = 9, .minute = 30, .is_smart = true});
  pbl_test_assert(alarm_is_next_enabled_alarm_smart());

  // Schedule another basic alarm before the smart alarm, our function should return false again
  id3 = alarm_create(&(AlarmInfo){.hour = 8, .minute = 30, .kind = ALARM_KIND_WEEKDAYS});
  pbl_test_assert(!alarm_is_next_enabled_alarm_smart());

  // Disable all three alarms, now there is no next alarm and so our function should return false
  alarm_set_enabled(id1, false);
  alarm_set_enabled(id2, false);
  alarm_set_enabled(id3, false);
  pbl_test_assert(!alarm_is_next_enabled_alarm_smart());
}

PBL_TEST(alarm, skip_two_alarms) {
  AlarmId id1, id2;
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  id1 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 10, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id1, 10, 10, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);

  id2 = alarm_create(&(AlarmInfo){.hour = 10, .minute = 20, .kind = ALARM_KIND_JUST_ONCE});
  prv_assert_alarm_config(id2, 10, 20, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);

  // Skip ahead of both alarms
  // One of the alarms should go off
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // The other alarm should not go off
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, just_once_delete_alarm_dismiss) {
  AlarmId id;
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_JUST_ONCE,
    .delete_on_dismiss = true
  });
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  pbl_test_assert_eq(s_num_timeline_adds, 1);

  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  // After firing, the alarm is disabled but still present.
  prv_assert_alarm_config(id, 10, 30, true, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);

  // Dismissing the alarm should delete it.
  pbl_test_assert(alarm_dismiss_and_delete());
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
  prv_assert_alarm_config_absent(id);
  assert_alarm_pins_absent(id);
  pbl_test_assert_eq(alarm_get_most_recent_id(), ALARM_INVALID_ID);
  pbl_test_assert(!alarm_dismiss_and_delete());
  pbl_test_assert_eq(s_num_alarm_events_put, 2);
}

PBL_TEST(alarm, just_once_delete_alarm_snooze_then_dismiss) {
  AlarmId id;
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_JUST_ONCE,
    .delete_on_dismiss = true
  });
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);
  pbl_test_assert_eq(s_num_timeline_adds, 1);

  // Fire the alarm.
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  prv_assert_alarm_config(id, 10, 30, true, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);

  // Snoozing should keep the alarm around.
  alarm_set_snooze_alarm();
  pbl_test_assert_eq(fake_work_timeout_ms(&s_snooze_timer), 10 * 60 * 1000);
  prv_assert_alarm_config(id, 10, 30, true, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);

  // Dismissing the alarm after snoozing should still delete it.
  pbl_test_assert(alarm_dismiss_and_delete());
  pbl_test_assert(!fake_work_is_scheduled(&s_snooze_timer));
  prv_assert_alarm_config_absent(id);
  assert_alarm_pins_absent(id);
}

PBL_TEST(alarm, just_once_delete_alarm_timeout_keeps_alarm) {
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_JUST_ONCE,
    .delete_on_dismiss = true
  });
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // Dismissing without user interaction must not delete the alarm.
  alarm_dismiss_alarm();
  bool thursday[7] = {false, false, false, false, true, false, false};
  prv_assert_alarm_config(id, 10, 30, true, ALARM_KIND_JUST_ONCE, thursday);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
}

PBL_TEST(alarm, just_once_alarm_dismiss_keeps_alarm) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  pbl_test_assert(!alarm_dismiss_and_delete());
  bool thursday[7] = {false, false, false, false, true, false, false};
  prv_assert_alarm_config(id, 10, 30, true, ALARM_KIND_JUST_ONCE, thursday);
}

PBL_TEST(alarm, just_once_delete_alarm_survives_kind_change) {
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_JUST_ONCE,
    .delete_on_dismiss = true
  });
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  alarm_set_kind(id, ALARM_KIND_EVERYDAY);
  pbl_test_assert(!alarm_dismiss_and_delete());
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
}

PBL_TEST(alarm, just_once_delete_alarm_reenabled_while_ringing) {
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_JUST_ONCE,
    .delete_on_dismiss = true
  });
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  alarm_set_enabled(id, true);
  pbl_test_assert(!alarm_dismiss_and_delete());
  pbl_test_assert(alarm_get_enabled(id));
}

PBL_TEST(alarm, delete_on_dismiss_set_after_creation) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  AlarmInfo info;
  pbl_test_assert(alarm_get_info(id, &info));
  pbl_test_assert(!info.delete_on_dismiss);

  alarm_set_delete_on_dismiss(id, true);
  pbl_test_assert(alarm_get_info(id, &info));
  pbl_test_assert(info.delete_on_dismiss);

  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert(alarm_dismiss_and_delete());
  prv_assert_alarm_config_absent(id);
}

PBL_TEST(alarm, delete_on_dismiss_ignored_for_repeating_alarm) {
  AlarmId id = alarm_create(&(
      AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY, .delete_on_dismiss = true});
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  pbl_test_assert(!alarm_dismiss_and_delete());
  prv_assert_alarm_config(id, 10, 30, false, ALARM_KIND_EVERYDAY, s_every_day_schedule);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Alarms missed while the watch was down

//! Restarts the alarm service the way a reboot would, leaving the settings file intact.
static void prv_simulate_reboot(void) {
  pbl_cron_deinit();
  pbl_cron_init();
  alarm_init();
  alarm_service_enable_alarms(true);
}

PBL_TEST(alarm, missed_alarm_fires_after_reboot) {
  // It's currently Thursday @ 00:00, so the alarm is armed for Thursday @ 06:00
  alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  // The watch was down over 06:00 and comes back up shortly after
  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot();

  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
}

PBL_TEST(alarm, missed_alarm_not_fired_when_too_late) {
  alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 6;
  s_current_minute = 10;
  prv_simulate_reboot();

  pbl_test_assert_eq(s_num_alarms_fired, 0);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
}

PBL_TEST(alarm, alarm_not_fired_when_reboot_precedes_it) {
  alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 5;
  s_current_minute = 59;
  prv_simulate_reboot();

  pbl_test_assert_eq(s_num_alarms_fired, 0);

  // The alarm is still armed and goes off at its own time
  s_current_hour = 6;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, missed_disabled_alarm_not_fired_after_reboot) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  alarm_set_enabled(id, false);

  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot();

  pbl_test_assert_eq(s_num_alarms_fired, 0);
}

PBL_TEST(alarm, missed_alarm_not_fired_twice_after_second_reboot) {
  alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // The alarm is now armed for tomorrow, so booting again must not fire it
  s_current_minute = 4;
  prv_simulate_reboot();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, missed_just_once_alarm_rearmed_for_next_day) {
  // It's currently Thursday @ 00:00
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_JUST_ONCE});
  bool just_once_schedule_thursday[7] = {false, false, false, false, true, false, false};
  prv_assert_alarm_config(id, 6, 0, false, ALARM_KIND_JUST_ONCE, just_once_schedule_thursday);

  // The watch was down over 06:00 and comes back up too late to catch the alarm up. The alarm
  // must not stay armed for Thursday next week.
  s_current_hour = 8;
  prv_simulate_reboot();

  pbl_test_assert_eq(s_num_alarms_fired, 0);
  bool just_once_schedule_friday[7] = {false, false, false, false, false, true, false};
  prv_assert_alarm_config(id, 6, 0, false, ALARM_KIND_JUST_ONCE, just_once_schedule_friday);

  s_current_day = s_friday;
  s_current_hour = 6;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, missed_just_once_alarm_fires_and_is_disabled) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_JUST_ONCE});

  s_current_hour = 6;
  s_current_minute = 3;
  prv_simulate_reboot();

  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert(!alarm_get_enabled(id));
}

PBL_TEST(alarm, smart_alarm_created_without_tracking) {
  s_activity_tracking_on = false;

  AlarmId id = alarm_create(
      &(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY, .is_smart = true});
  pbl_test_assert(id != ALARM_INVALID_ID);

  // Without tracking, the smart alarm fires at its configured time.
  time_t time_until;
  pbl_test_assert(alarm_get_time_until(id, &time_until));
  pbl_test_assert_eq(time_until, 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  // Starting tracking adds the early window.
  s_activity_tracking_on = true;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);
  pbl_test_assert(alarm_get_time_until(id, &time_until));
  pbl_test_assert_eq(time_until, 10 * PBL_SEC_PER_HOUR);

  // Losing tracking after creation removes the early window when alarms are reloaded.
  s_activity_tracking_on = false;
  alarm_handle_clock_change();

  pbl_test_assert(alarm_get_time_until(id, &time_until));
  pbl_test_assert_eq(time_until, 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);
}

PBL_TEST(alarm, smart_alarm_fires_at_time_without_tracking) {
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  s_activity_tracking_on = false;
  alarm_handle_clock_change();
  s_sleep_state = ActivitySleepStateLightSleep;

  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert(!fake_work_is_scheduled(&s_snooze_timer));
}

PBL_TEST(alarm, update_tone_after_smart_fire_does_not_refire) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  s_sleep_state = ActivitySleepStateUnknown;

  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 0,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // The smart alarm fires at 06:30 for the 07:00 occurrence.
  s_current_hour = 6;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // A tone-only update must not disarm the fired-occurrence guard.
  s_current_minute = 35;
  alarm_set_tone(id, AlarmTone_Bell);

  s_current_hour = 7;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, update_tone_keeps_snooze) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  alarm_set_snooze_alarm();
  pbl_test_assert(fake_work_is_scheduled(&s_snooze_timer));

  alarm_set_tone(id, AlarmTone_Bell);
  pbl_test_assert(fake_work_is_scheduled(&s_snooze_timer));
}

PBL_TEST(alarm, update_schedule_change_cancels_snooze) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 10, .minute = 30, .kind = ALARM_KIND_EVERYDAY});
  s_current_hour = 10;
  s_current_minute = 30;
  pbl_cron_wakeup();
  alarm_set_snooze_alarm();
  pbl_test_assert(fake_work_is_scheduled(&s_snooze_timer));

  alarm_set_time(id, 11, 0);
  pbl_test_assert(!fake_work_is_scheduled(&s_snooze_timer));
}

//! Restarts the alarm service but leaves alarms disabled so a pending catch-up can be inspected.
static void prv_simulate_reboot_without_enabling(void) {
  pbl_cron_deinit();
  pbl_cron_init();
  alarm_init();
}

PBL_TEST(alarm, missed_alarm_cleared_when_slot_deleted) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot_without_enabling();

  alarm_delete(id);
  alarm_service_enable_alarms(true);
  pbl_test_assert_eq(s_num_alarms_fired, 0);
}

PBL_TEST(alarm, missed_alarm_cleared_when_updated) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot_without_enabling();

  alarm_set_time(id, 7, 0);

  alarm_service_enable_alarms(true);
  pbl_test_assert_eq(s_num_alarms_fired, 0);
}

PBL_TEST(alarm, missed_alarm_cleared_when_slot_reused) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/alarms", 1024));
  const AlarmArmedRecord armed = {
    .time = s_current_day + 6 * PBL_SEC_PER_HOUR,
    .id = 0,
  };
  pbl_test_assert_ok(
      pbl_settings_set(&file, "ArmedAlarm", strlen("ArmedAlarm"), &armed, sizeof(armed)));
  pbl_settings_close(&file);

  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot_without_enabling();

  AlarmId id = alarm_create(&(AlarmInfo){.hour = 7, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  pbl_test_assert_eq(id, 0);

  alarm_service_enable_alarms(true);
  pbl_test_assert_eq(s_num_alarms_fired, 0);
}

//! Queue a missed-alarm catch-up and leave its work callback pending.
static void prv_queue_missed_alarm_catchup(void) {
  s_current_hour = 6;
  s_current_minute = 2;
  prv_simulate_reboot_without_enabling();

  s_defer_sys_work_callbacks = true;
  alarm_service_enable_alarms(true);
  s_defer_sys_work_callbacks = false;
  pbl_test_assert(s_pending_sys_work_callback);
}

PBL_TEST(alarm, queued_missed_alarm_rejected_after_update) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  prv_queue_missed_alarm_catchup();

  alarm_set_time(id, 7, 0);

  s_pending_sys_work_callback(s_pending_sys_work_data);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
  pbl_test_assert_eq(alarm_get_most_recent_id(), ALARM_INVALID_ID);
}

PBL_TEST(alarm, queued_missed_alarm_rejected_after_delete_and_recreate) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  prv_queue_missed_alarm_catchup();

  alarm_delete(id);
  AlarmId new_id = alarm_create(&(AlarmInfo){.hour = 7, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  pbl_test_assert_eq(new_id, id);

  s_pending_sys_work_callback(s_pending_sys_work_data);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
}

PBL_TEST(alarm, queued_missed_alarm_rejected_after_disable) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  prv_queue_missed_alarm_catchup();

  alarm_set_enabled(id, false);

  s_pending_sys_work_callback(s_pending_sys_work_data);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
}

PBL_TEST(alarm, queued_missed_alarm_survives_tone_update) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  prv_queue_missed_alarm_catchup();

  alarm_set_tone(id, AlarmTone_Bell);

  s_pending_sys_work_callback(s_pending_sys_work_data);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
  pbl_test_assert_eq(alarm_get_most_recent_id(), id);
}

PBL_TEST(alarm, queued_timer_callback_rejected_after_delete) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 6;
  s_current_minute = 0;
  s_defer_sys_work_callbacks = true;
  pbl_cron_wakeup();
  s_defer_sys_work_callbacks = false;
  pbl_test_assert(s_pending_sys_work_callback);

  alarm_delete(id);

  s_pending_sys_work_callback(s_pending_sys_work_data);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
}

PBL_TEST(alarm, smart_alarm_tracking_across_boot) {
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 10,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // At boot, activity has not started yet, so the alarm is scheduled for 10:30
  // without the early window.
  s_activity_tracking_on = false;
  prv_simulate_reboot();
  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm - pbl_realtime(), 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  // Tracking starting must reconcile the schedule to the 10:00 early window.
  pbl_test_assert(s_activity_event_info);
  s_activity_tracking_on = true;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm - pbl_realtime(), 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  // Tracking stopping must remove the early window again.
  s_activity_tracking_on = false;
  PebbleEvent stopped = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStopped},
  };
  s_activity_event_info->handler(&stopped, s_activity_event_info->context);
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm - pbl_realtime(), 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);
}

PBL_TEST(alarm, tracking_start_inside_smart_window_keeps_alarm) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // Boot at 07:10 with tracking off: the alarm is pending for 07:30.
  s_current_hour = 7;
  s_current_minute = 10;
  s_activity_tracking_on = false;
  prv_simulate_reboot();

  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm - pbl_realtime(), 20 * PBL_SEC_PER_MIN);

  // Tracking starts inside the window. The 07:00 early time is already past, so
  // keep the pending 07:30 occurrence instead of advancing to tomorrow.
  s_activity_tracking_on = true;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);

  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm - pbl_realtime(), 20 * PBL_SEC_PER_MIN);
  pbl_test_assert(!alarm_is_next_enabled_alarm_smart());

  time_t time_until = 0;
  pbl_test_assert(alarm_get_time_until(id, &time_until));
  pbl_test_assert_eq(time_until, 20 * PBL_SEC_PER_MIN);

  // A retained sleep reading must not start a smart snooze after the fallback.
  s_sleep_state = ActivitySleepStateLightSleep;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert(!fake_work_is_scheduled(&s_snooze_timer));
}

PBL_TEST(alarm, tracking_start_at_smart_window_start_keeps_alarm) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // Boot just before the window opens, with tracking off.
  s_current_hour = 6;
  s_current_minute = 59;
  s_activity_tracking_on = false;
  prv_simulate_reboot();

  s_current_hour = 7;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);

  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm - pbl_realtime(), 30 * PBL_SEC_PER_MIN);

  time_t time_until = 0;
  pbl_test_assert(alarm_get_time_until(id, &time_until));
  pbl_test_assert_eq(time_until, 30 * PBL_SEC_PER_MIN);
  pbl_test_assert(!alarm_is_next_enabled_alarm_smart());
}

PBL_TEST(alarm, tracking_start_at_alarm_time_fires_once) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // Boot exactly at the configured time, before the due cron callback runs.
  s_current_hour = 7;
  s_current_minute = 30;
  s_activity_tracking_on = false;
  prv_simulate_reboot();

  s_activity_tracking_on = true;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);

  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm, pbl_realtime());

  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // A second tracking event after the callback must not schedule or fire it again.
  s_activity_event_info->handler(&started, s_activity_event_info->context);
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert(next_alarm > pbl_realtime());
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, early_smart_alarm_does_not_fire_again_at_time) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  s_current_hour = 7;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
}

PBL_TEST(alarm, early_smart_alarm_tracking_off_reload_does_not_refire) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // Tracking turns off before the early callback runs. The reload must not
  // schedule the already-fired 07:30 occurrence with an offset-0 cron.
  s_current_hour = 7;
  s_current_minute = 0;
  s_activity_tracking_on = false;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);

  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert(next_alarm > pbl_realtime());

  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
}

PBL_TEST(alarm, next_days_occurrence_can_fire_at_exact_time) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  s_current_hour = 7;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // The same alarm ID is still most recent from Thursday. Friday's occurrence
  // must not be mistaken for Thursday's already-fired one.
  s_current_day = s_friday;
  s_current_hour = 7;
  s_current_minute = 30;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);

  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm, pbl_realtime());

  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
}

PBL_TEST(alarm, reused_just_once_occurrence_can_fire_at_exact_time) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 7, .minute = 30, .kind = ALARM_KIND_JUST_ONCE});
  pbl_test_assert(id != ALARM_INVALID_ID);

  s_current_hour = 7;
  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  // Re-enable the same just-once ID for the next day.
  alarm_set_enabled(id, true);
  s_current_day = s_friday;
  s_current_hour = 7;
  s_current_minute = 30;
  PebbleEvent started = {
    .type = PEBBLE_ACTIVITY_EVENT,
    .activity_event = {.type = PebbleActivityEvent_TrackingStarted},
  };
  s_activity_event_info->handler(&started, s_activity_event_info->context);

  time_t next_alarm = 0;
  pbl_test_assert(alarm_get_next_enabled_alarm(&next_alarm));
  pbl_test_assert_eq(next_alarm, pbl_realtime());

  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
}

PBL_TEST(alarm, missed_smart_alarm_does_not_fire_again_at_time) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  // The watch was down when the 07:00 early window fired and boots at 07:02.
  // The catch-up fires once; the configured 07:30 occurrence must not fire again.
  s_current_hour = 7;
  s_current_minute = 2;
  prv_simulate_reboot();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);

  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
}

PBL_TEST(alarm, smart_alarm_does_not_refire_after_another_alarm) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId smart = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  AlarmId basic = alarm_create(&(AlarmInfo){.hour = 7, .minute = 10, .kind = ALARM_KIND_EVERYDAY});
  pbl_test_assert(smart != ALARM_INVALID_ID && basic != ALARM_INVALID_ID);

  s_current_hour = 7;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);

  s_current_minute = 10;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);

  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 2);
}

PBL_TEST(alarm, reenable_after_smart_fire_does_not_refire) {
  s_current_hour = 6;
  s_current_minute = 0;
  s_activity_tracking_on = true;
  AlarmId id = alarm_create(&(AlarmInfo){
    .hour = 7,
    .minute = 30,
    .kind = ALARM_KIND_EVERYDAY,
    .is_smart = true,
  });
  pbl_test_assert(id != ALARM_INVALID_ID);

  s_current_hour = 7;
  s_current_minute = 0;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);

  // Toggling the alarm off and on must not re-arm the occurrence that already fired.
  s_current_minute = 5;
  alarm_set_enabled(id, false);
  s_current_minute = 6;
  alarm_set_enabled(id, true);

  s_current_minute = 30;
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_num_alarms_fired, 1);
  pbl_test_assert_eq(s_num_alarm_events_put, 1);
}

PBL_TEST(alarm, queued_timer_callback_rejected_after_delete_and_recreate) {
  AlarmId id = alarm_create(&(AlarmInfo){.hour = 6, .minute = 0, .kind = ALARM_KIND_EVERYDAY});

  s_current_hour = 6;
  s_current_minute = 0;
  s_defer_sys_work_callbacks = true;
  pbl_cron_wakeup();
  s_defer_sys_work_callbacks = false;
  pbl_test_assert(s_pending_sys_work_callback);

  alarm_delete(id);
  AlarmId new_id = alarm_create(&(AlarmInfo){.hour = 21, .minute = 0, .kind = ALARM_KIND_EVERYDAY});
  pbl_test_assert_eq(new_id, id);

  s_pending_sys_work_callback(s_pending_sys_work_data);
  pbl_test_assert_eq(s_num_alarm_events_put, 0);
}

// TODO:
// - Test disable while snoozing
// - Test delete while snoozing
