/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/time.h>

#include <pbl_test.h>
#include <pebble/core/events.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/timeline/reminders.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////

#include <fake_cron.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <pebble/services/time.h>
static time_t now = 0;
static int num_events_put = 0;

time_t pbl_realtime(void) {
  return now;
}

uint64_t pbl_uptime_ticks(void) {
  return 0;
}

typedef void (*CallbackEventCallback)(void *data);

void main_work_call(CallbackEventCallback callback, void *data) {
  callback(data);
}

void main_work_call_copy(CallbackEventCallback fn, const void *data, size_t size) {
  num_events_put++;
}

// Stubs
////////////////////////////////////////////////////////////////

extern bool get_reminder_armed(void);
extern time_t get_reminder_timestamp(void);
extern ReminderId *get_reminder_id(void);

// Runs the reminder job if it is due at the given time.
// pbl_sys_work_call is faked to enqueue, so we then drain the queue.
static void prv_advance_to_and_fire(time_t target) {
  now = target;
  fake_cron_job_fire_if_due(now);
  fake_sys_work_callbacks_invoke(1);
}

static TimelineItem item1 = {
  .header = {
    .id =
        {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
         0xb4},
    .timestamp = 0,
    .duration = 0,
    .type = TimelineItemTypeReminder,
  } // don't care about the rest
};

static TimelineItem item2 = {
  .header = {
    .id =
        {0x55, 0xcb, 0x7c, 0x75, 0x8a, 0x35, 0x44, 0x87, 0x90, 0xa4, 0x91, 0x3f, 0x1f, 0xa6, 0x76,
         0x01},
    .timestamp = 100,
    .duration = 0,
    .type = TimelineItemTypeReminder,
  }
};

static TimelineItem item3 = {
  .header = {
    .id =
        {0x7c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d, 0xe2,
         0x05},
    .timestamp = 300,
    .duration = 0,
    .type = TimelineItemTypeReminder,
  }
};

static TimelineItem item4 = {
  .header = {
    .id =
        {0x8c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d, 0xe2,
         0x05},
    .timestamp = 1337,
    .duration = 0,
    .type = TimelineItemTypeReminder,
  }
};

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(reminders) {
  now = 0;
  num_events_put = 0;

  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  reminder_db_init();

  pbl_test_assert_eq(reminders_init(), 0);

  // add all four explicitly out of order
  pbl_test_assert(0 == reminders_insert(&item4));

  pbl_test_assert(0 == reminders_insert(&item2));

  pbl_test_assert(0 == reminders_insert(&item1));

  pbl_test_assert(0 == reminders_insert(&item3));
}

PBL_TEST_TEARDOWN(reminders) {
  // nada
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(reminders, timer_test) {
  // item1 (timestamp 0) is next; we're at now=0 so it should fire immediately.
  pbl_test_assert(get_reminder_armed());
  pbl_test_assert_eq(get_reminder_timestamp(), 0);
  pbl_test_assert_mem_eq(&item1.header.id, get_reminder_id(), sizeof(TimelineItemId));
  prv_advance_to_and_fire(0);
  pbl_test_assert_eq(num_events_put, 1);

  // item2 (timestamp 100) is now next.
  pbl_test_assert(get_reminder_armed());
  pbl_test_assert_mem_eq(&item2.header.id, get_reminder_id(), sizeof(TimelineItemId));
  pbl_test_assert_eq(get_reminder_timestamp(), 100);

  // ...until we insert item 1 back; it has timestamp 0 (in the past).
  pbl_test_assert(0 == reminders_insert(&item1));
  pbl_test_assert(get_reminder_armed());
  pbl_test_assert_mem_eq(&item1.header.id, get_reminder_id(), sizeof(TimelineItemId));
  pbl_test_assert_eq(get_reminder_timestamp(), 0);
  prv_advance_to_and_fire(0);
  pbl_test_assert_eq(num_events_put, 2);

  pbl_test_assert_mem_eq(&item2.header.id, get_reminder_id(), sizeof(TimelineItemId));
  pbl_test_assert_eq(get_reminder_timestamp(), 100);
  prv_advance_to_and_fire(100);
  pbl_test_assert_eq(num_events_put, 3);

  pbl_test_assert_mem_eq(&item3.header.id, get_reminder_id(), sizeof(TimelineItemId));
  pbl_test_assert_eq(get_reminder_timestamp(), 300);
  prv_advance_to_and_fire(300);
  pbl_test_assert_eq(num_events_put, 4);

  pbl_test_assert_mem_eq(&item4.header.id, get_reminder_id(), sizeof(TimelineItemId));
  pbl_test_assert_eq(get_reminder_timestamp(), 1337);
  prv_advance_to_and_fire(1337);
  pbl_test_assert_eq(num_events_put, 5);

  // No more reminders pending.
  pbl_test_assert(!get_reminder_armed());
}

PBL_TEST(reminders, first_init_test) {
  pbl_test_assert_eq(reminders_init(), 0);
  test_reminders__timer_test();
}

// Verifies the early-fire case: callback runs when RTC has not yet reached the
// reminder timestamp -> nothing should be enqueued.
PBL_TEST(reminders, not_ready_yet) {
  pbl_test_assert_eq(reminders_init(), 0);
  // item1 (ts=0) fires immediately. Drain it.
  prv_advance_to_and_fire(0);
  pbl_test_assert_eq(num_events_put, 1);

  // item2 has ts=100; before that, tick should do nothing.
  now = 50;
  fake_cron_job_fire_if_due(now);
  fake_sys_work_callbacks_invoke(1);
  pbl_test_assert_eq(num_events_put, 1);
  pbl_test_assert(get_reminder_armed());
  pbl_test_assert_eq(get_reminder_timestamp(), 100);

  prv_advance_to_and_fire(100);
  pbl_test_assert_eq(num_events_put, 2);
}

static TimelineItem s_stale_reminder = {
  .header = {
    .id =
        {0x3C, 0xAF, 0x17, 0xD5, 0xBE, 0x15, 0x4B, 0xFD, 0xAE, 0x2A, 0xAE, 0x44, 0xC0, 0x96, 0xCB,
         0x7D},
    .timestamp = 60 * 60,
    .duration = 0,
    .type = TimelineItemTypeReminder,
  }
};

PBL_TEST(reminders, stale_item_insert) {
  now = 3 * 60 * 60; // 3 hours after stale_reminder
  pbl_test_assert_eq(reminders_insert(&s_stale_reminder), -ESTALE);
}

PBL_TEST(reminders, stale_item_init) {
  pbl_test_assert_eq(reminders_insert(&s_stale_reminder), 0);

  now = 1 * 60 * 60;
  reminders_init();
  pbl_test_assert(get_reminder_armed());

  now = 3 * 60 * 60;
  reminders_init();
  pbl_test_assert(!get_reminder_armed());
}

static TimezoneInfo s_tz = {
  .tm_gmtoff = -8 * 60 * 60, // PST
};

static TimelineItem s_all_day_reminder = {
  .header = {
    .id =
        {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x67,
         0xb4},
    .timestamp = 1425511800, // 23:30 UTC March 4
    .duration = 0,
    .type = TimelineItemTypeReminder,
    .all_day = true,
  } // don't care about the rest
};

// should show up before s_all_day_reminder even though its timestamp is after due to tz adjustment
static TimelineItem s_reminder_before_all_day_reminder = {
  .header = {
    .id =
        {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8d, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x67,
         0xb4},
    .timestamp = 1425531600, // 21:00 PST March 4
    .duration = 0,
    .type = TimelineItemTypeReminder,
    .all_day = false,
  }
};

PBL_TEST(reminders, all_day) {
  time_util_update_timezone(&s_tz, 0, 0);
  pbl_test_assert_eq(reminders_insert(&s_all_day_reminder), 0);
  pbl_test_assert_eq(reminders_insert(&s_reminder_before_all_day_reminder), 0);

  // set time to 16:00 PST March 4
  now = 1425513600;
  reminders_init();
  pbl_test_assert(get_reminder_armed());
  pbl_test_assert_eq(get_reminder_timestamp(), 1425531600);
  pbl_test_assert(
      uuid_equal(&s_reminder_before_all_day_reminder.header.id, (Uuid *)get_reminder_id()));
  // set time to 21:00 PST March 4
  prv_advance_to_and_fire(1425531600);

  // s_all_day_reminder is next.
  pbl_test_assert(get_reminder_armed());
  pbl_test_assert(uuid_equal(&s_all_day_reminder.header.id, (Uuid *)get_reminder_id()));
}

PBL_TEST(reminders, stale_all_day) {
  time_util_update_timezone(&s_tz, 0, 0);
  // set time to 21:00 PST March 5, when s_all_day_reminder should be rejected for being stale
  now = 1425618000;
  pbl_test_assert_eq(reminders_insert(&s_all_day_reminder), -ESTALE);

  // set time to 21:00 PST March 4
  now = 1425531600;
  // if the timestamp of s_all_day_reminder isn't adjusted, it would be rejected for being stale
  // since it "seems" to be timestamped at 15:30 PST, but it should be accepted
  pbl_test_assert_eq(reminders_insert(&s_all_day_reminder), 0);
}

PBL_TEST(reminders, scheduled_at_the_reminder_time) {
  pbl_test_assert_eq(reminders_init(), 0);
  prv_advance_to_and_fire(0);
  pbl_test_assert_eq(num_events_put, 1);

  // item2 is next, at 100: scheduled for exactly that time.
  pbl_test_assert(s_job != nullptr);
  pbl_test_assert_eq(s_job_time, 100);
  pbl_test_assert(!fake_cron_job_fire_if_due(99));
  pbl_test_assert_eq(num_events_put, 1);
}
