/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/logging/logging.h>

#include <pbl_test.h>
#include <pebble/core/events.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/timeline/calendar.h>
#include <pebble/services/timeline/event.h>
#include <pebble/services/timeline/timeline.h>

// Stubs
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_events.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_rtc.h>
#include <fake_settings.h>
#include <fake_spi_flash.h>
#include <fake_work.h>

bool calendar_layout_verify(bool existing_attributes[]) {
  return true;
}

bool weather_layout_verify(bool existing_attributes[]) {
  return true;
}

// timeline_remove() deletes through BlobDB, which this test leaves out.
int blob_db_delete(BlobDBId db_id, const uint8_t *key, int key_len) {
  pbl_test_assert_eq(db_id, BlobDBIdPins);
  return pin_db_delete(key, key_len);
}

const TimelineEventImpl *timeline_peek_get_event_service(void) {
  return nullptr;
}

// Helpers
////////////////////////////////////////////////////////////////
static bool s_in_calendar_event = false;
static int s_calendar_notify_count;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &calendar_chan) {
    s_calendar_notify_count++;
    s_in_calendar_event = calendar_event_is_ongoing();
  }
}

static bool prv_get_calendar_ongoing(void) {
  return s_in_calendar_event;
}

// Fake pins
////////////////////////////////////////////////////////////////

static Attribute title_attr = {
  .id = AttributeIdTitle,
  .cstring = "title",
};

static TimelineItem item1 = {
  .header =
      {
        .id =
            {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00},
        .timestamp = 10 * 60,
        .duration = 10,
        .type = TimelineItemTypePin,
        .all_day = false,
        .layout = LayoutIdCalendar,
      },
  .attr_list = {
    .num_attributes = 1,
    .attributes = &title_attr,
  },
};

static TimelineItem item2 = {
  .header =
      {
        .id =
            {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00},
        .timestamp = 15 * 60,
        .duration = 20,
        .type = TimelineItemTypePin,
        .all_day = false,
        .layout = LayoutIdCalendar,
      },
  .attr_list = {
    .num_attributes = 1,
    .attributes = &title_attr,
  },
};

static TimelineItem item3 = {
  .header =
      {
        .id =
            {0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00},
        .timestamp = 25 * 60,
        .duration = 5,
        .type = TimelineItemTypePin,
        .all_day = false,
        .layout = LayoutIdCalendar,
      },
  .attr_list = {
    .num_attributes = 1,
    .attributes = &title_attr,
  },
};

static TimelineItem item4 = {
  .header =
      {
        .id =
            {0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00},
        .timestamp = 100 * 60,
        .duration = 10,
        .type = TimelineItemTypePin,
        .all_day = false,
        .layout = LayoutIdCalendar,
      },
  .attr_list = {
    .num_attributes = 1,
    .attributes = &title_attr,
  },
};

// NOT A CALENDAR PIN
static TimelineItem item5 = {
  .header =
      {
        .id =
            {0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00},
        .timestamp = 10 * 60,
        .duration = 10,
        .type = TimelineItemTypePin,
        .all_day = false,
        .layout = LayoutIdWeather,
      },
  .attr_list = {
    .num_attributes = 1,
    .attributes = &title_attr,
  },
};

// ALL DAY PIN
static TimelineItem item6 = {
  .header =
      {
        .id =
            {0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00},
        .timestamp = 100 * 60,
        .duration = 10,
        .type = TimelineItemTypePin,
        .all_day = true,
        .layout = LayoutIdCalendar,
      },
  .attr_list = {
    .num_attributes = 1,
    .attributes = &title_attr,
  },
};

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(calendar) {
  s_in_calendar_event = false;
  s_calendar_notify_count = 0;
  pbl_realtime_set(0);
  fake_event_init();
  pin_db_init();
}

PBL_TEST_TEARDOWN(calendar) {
  timeline_event_deinit();
  fake_work_cleanup();
  fake_settings_reset();
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(calendar, no_events) {
  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, init_with_future_event) {
  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);

  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 2);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(10 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);
}

PBL_TEST(calendar, handle_future_event_added_and_removed) {
  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 2);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(10 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_test_assert(timeline_remove(&item1.header.id));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 3);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, init_with_ongoing_event) {
  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_realtime_set(15 * 60);

  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(5 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);
}

PBL_TEST(calendar, handle_ongoing_event_added_and_removed) {
  pbl_realtime_set(15 * 60);
  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 2);
  pbl_test_assert(prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(5 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_test_assert(timeline_remove(&item1.header.id));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 3);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, init_with_past_event) {
  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_realtime_set(30 * 60);

  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, handle_past_event_added_and_removed) {
  pbl_realtime_set(30 * 60);
  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 2);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  pbl_test_assert(timeline_remove(&item1.header.id));
  timeline_event_handle_blobdb_event();
  pbl_test_assert_eq(s_calendar_notify_count, 3);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, timer_test) {
  pbl_test_assert(timeline_add(&item1));
  timeline_event_handle_blobdb_event();
  pbl_test_assert(timeline_add(&item2));
  timeline_event_handle_blobdb_event();
  pbl_test_assert(timeline_add(&item3));
  timeline_event_handle_blobdb_event();
  pbl_test_assert(timeline_add(&item4));
  timeline_event_handle_blobdb_event();

  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(10 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_realtime_set(10 * 60);
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_calendar_notify_count, 2);
  pbl_test_assert(prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(10 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_realtime_set(20 * 60);
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_calendar_notify_count, 3);
  pbl_test_assert(prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(15 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_realtime_set(35 * 60);
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_calendar_notify_count, 4);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(65 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_realtime_set(100 * 60);
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_calendar_notify_count, 5);
  pbl_test_assert(prv_get_calendar_ongoing());
  pbl_test_assert(fake_work_get_next() != nullptr);
  pbl_test_assert_eq(10 * 60, fake_work_timeout_ms(fake_work_get_next()) / 1000);

  pbl_realtime_set(110 * 60);
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_calendar_notify_count, 6);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, handle_non_calendar_pins) {
  // Insert a random pin (non calendar event)
  pbl_test_assert(timeline_add(&item5));
  timeline_event_handle_blobdb_event();

  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(calendar, handle_all_day_pins) {
  // Insert an all day pin
  pbl_test_assert(timeline_add(&item6));
  timeline_event_handle_blobdb_event();

  timeline_event_init();
  pbl_test_assert_eq(s_calendar_notify_count, 1);
  pbl_test_assert(!prv_get_calendar_ongoing());
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}
