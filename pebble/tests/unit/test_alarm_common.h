/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/cron/cron.h>
#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/settings/settings.h>
#include <pbl/util/size.h>
#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/alarms/alarm_pin.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/language_pack.h>
#include <pebble/services/timeline/item.h>
#include <pebble/services/timeline/timeline.h>
#include <resource/timeline_resource_ids.auto.h>

extern struct pbl_delayed_work s_snooze_timer;

// Stubs

// Fakes
#include <pbl/util/units.h>

#include <fake_spi_flash.h>

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Stubs

int reminder_db_delete_with_parent(const TimelineItemId *id) {
  return 0;
}

const PebbleProcessMd *alarms_app_get_info() {
  static const PebbleProcessMdSystem s_alarms_app_info = {
    .common = {
      .uuid = {
        0x67, 0xa3, 0x2d, 0x95, 0xef, 0x69, 0x46, 0xd4, 0xa0, 0xb9, 0x85, 0x4c, 0xc6, 0x2f, 0x97,
        0xf9
      },
    },
  };
  return (const PebbleProcessMd *)&s_alarms_app_info;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Structs from alarm.c (used to assert correctness)

#define MAX_CONFIGURED_ALARMS (4)

typedef enum AlarmDataType {
  ALARM_DATA_CONFIG = 0,
  ALARM_DATA_PINS = 1,
} AlarmDataType;

typedef struct PBL_PACKED AlarmStorageKey {
  AlarmId id;
  AlarmDataType type : 8;
} AlarmStorageKey;

typedef struct PBL_PACKED AlarmArmedRecord {
  int32_t time;
  AlarmId id;
} AlarmArmedRecord;

typedef struct PBL_PACKED {
  AlarmKind kind : 8;
  bool is_disabled;
  uint8_t hour;
  uint8_t minute;
  // 1 entry per week day. True if the alarm should go off on that week day. Sunday = 0.
  bool scheduled_days[7];
} AlarmConfig;

///////////////////////////////////////////////////////////////////////////////////////////////////
//! State variables
static const bool s_every_day_schedule[7] = {true, true, true, true, true, true, true};
static const bool s_weekend_schedule[7] = {true, false, false, false, false, false, true};
static const bool s_weekday_schedule[7] = {false, true, true, true, true, true, false};
static int s_current_hour = 0;
static int s_current_minute = 0;
static int s_current_day = 0;

// Thursday, March 12, 2015, 00:00 UTC
static const int s_thursday = 1426118400;
// Friday March 13, 2015, 00:00 UTC
static const int s_friday = 1426204800;
// Saturday March 14, 2015, 00:00 UTC
static const int s_saturday = 1426291200;
// Sunday March 15, 2015, 00:00 UTC
static const int s_sunday = 1426377600;
// Monday March 16, 2015, 00:00 UTC
static const int s_monday = 1426464000;
// Tuesday, March 17, 2015, 00:00 UTC
static const int s_tuesday = 1426550400;
// Wednesday, March 18, 2015, 00:00 UTC
static const int s_wednesday = 1426636800;

static TimelineItem *s_last_timeline_item_added = nullptr;
static Uuid s_last_timeline_item_removed_uuid = {};

typedef struct {
  Uuid id;
  SerializedTimelineItemHeader header;
  bool exists;
} FakePinRecord;

static FakePinRecord s_fake_pin_records[4];

static inline void prv_fake_pin_record_add(Uuid id, Uuid parent, time_t timestamp,
                                           LayoutId layout) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_fake_pin_records); ++i) {
    if (!s_fake_pin_records[i].exists) {
      s_fake_pin_records[i] = (FakePinRecord){
        .id = id,
        .header.common =
            {
              .parent_id = parent,
              .timestamp = timestamp,
              .type = TimelineItemTypePin,
              .layout = layout,
            },
        .exists = true,
      };
      return;
    }
  }
  pbl_test_assert(false);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Counter variables
static int s_num_timeline_adds = 0;
static int s_num_timeline_removes = 0;
static int s_num_alarm_events_put = 0;
static int s_num_alarms_fired = 0;

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Fakes

#include <pbl/logging/logging.h>

void prv_timer_kernel_bg_callback(void *data);
void prv_missed_alarm_catchup_callback(void *data);

static bool s_defer_sys_work_callbacks;
static pbl_work_call_fn_t s_pending_sys_work_callback;
static void *s_pending_sys_work_data;

bool pbl_sys_work_call(pbl_work_call_fn_t cb, void *data) {
  if (s_defer_sys_work_callbacks) {
    s_pending_sys_work_callback = cb;
    s_pending_sys_work_data = data;
    return true;
  }
  cb(data);
  if (cb == prv_timer_kernel_bg_callback || cb == prv_missed_alarm_catchup_callback) {
    s_num_alarms_fired++;
  }
  return true;
}

int prv_hours_and_minutes_to_seconds(int hour, int minute) {
  return (hour * PBL_SEC_PER_HOUR) + (minute * PBL_SEC_PER_MIN);
}

const char *timeline_get_private_data_source(Uuid *parent_id) {
  return nullptr;
}

int pin_db_insert_item_without_event(TimelineItem *item) {
  s_num_timeline_adds++;
  timeline_item_destroy(s_last_timeline_item_added);
  s_last_timeline_item_added = timeline_item_copy(item);
  return 0;
}

int pin_db_delete(const uint8_t *key, int key_len) {
  s_num_timeline_removes++;
  s_last_timeline_item_removed_uuid = *(Uuid *)key;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_fake_pin_records); ++i) {
    if (s_fake_pin_records[i].exists && uuid_equal(&s_fake_pin_records[i].id, (Uuid *)key)) {
      s_fake_pin_records[i].exists = false;
    }
  }
  return 0;
}

int pin_db_each(TimelineItemStorageEachCallback each, void *data) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/fakepins", 4096));
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_fake_pin_records); ++i) {
    if (s_fake_pin_records[i].exists) {
      pbl_test_assert_ok(pbl_settings_set(&file, &s_fake_pin_records[i].id, UUID_SIZE,
                                          &s_fake_pin_records[i].header,
                                          sizeof(SerializedTimelineItemHeader)));
    }
  }
  pbl_settings_each(&file, each, data);
  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_fs_unlink("/fakepins"));
  return 0;
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_wire__static_subscriber, wire_subs);

//! Counts the alarm notifications and runs build-time subscribers at once.
void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  if ((chan == &alarm_chan) || (chan == &alarm_updated_chan)) {
    s_num_alarm_events_put++;
  }
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__static_subscriber, wire_subs, l) {
    if (l->chan == chan) {
      l->fn(data, l->context);
    }
  }
}

PBL_WIRE_CHANNEL_DEFINE(language_pack_chan);

static struct pbl_work *s_last_submitted_work;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  s_last_submitted_work = work;
  return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Helper Functions

void prv_assert_settings_key_absent(const void *key, size_t key_len) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/alarms", 1024));
  pbl_test_assert(pbl_settings_get_len(&file, key, key_len) == 0);
  pbl_settings_close(&file);
}

void prv_assert_settings_value(const void *key, size_t key_len, const void *expected_value,
                               size_t value_len) {
  struct pbl_settings_file file;
  char buffer[value_len];
  pbl_test_assert_ok(pbl_settings_open(&file, "/alarms", 1024));
  pbl_test_assert_ok(pbl_settings_get(&file, key, key_len, buffer, value_len));
  pbl_settings_close(&file);
  pbl_test_assert_mem_eq(expected_value, buffer, value_len);
}

void prv_assert_alarm_config(AlarmId id, uint8_t hour, uint8_t minute, bool disabled,
                             AlarmKind kind, const bool scheduled_days[7]) {
  AlarmStorageKey key = {.id = id, .type = ALARM_DATA_CONFIG};
  AlarmConfig config = {
    .kind = kind,
    .is_disabled = disabled,
    .hour = hour,
    .minute = minute,
  };
  memcpy(&config.scheduled_days, scheduled_days, 7);
  prv_assert_settings_value(&key, sizeof(key), &config, sizeof(config));

  // Test the getters
  AlarmKind stored_kind;
  alarm_get_kind(id, &stored_kind);
  pbl_test_assert_eq(kind, stored_kind);

  int stored_hours, stored_minutes;
  alarm_get_hours_minutes(id, &stored_hours, &stored_minutes);
  pbl_test_assert_eq(hour, stored_hours);
  pbl_test_assert_eq(minute, stored_minutes);

  pbl_test_assert_eq(alarm_get_enabled(id), !disabled);
}

void prv_assert_alarm_config_absent(AlarmId id) {
  AlarmStorageKey key = {.id = id, .type = ALARM_DATA_CONFIG};
  prv_assert_settings_key_absent(&key, sizeof(key));
}

void assert_alarm_pins_absent(AlarmId id) {
  AlarmStorageKey key = {.id = id, .type = ALARM_DATA_PINS};
  prv_assert_settings_key_absent(&key, sizeof(key));
}
