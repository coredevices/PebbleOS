/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <time.h>

#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>

#include <pebble/core/events.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/calendar.h>

static bool s_event_ongoing = false;

static void prv_put_calendar_event(void) {
  PebbleEvent event = {
    .type = PEBBLE_CALENDAR_EVENT,
    .calendar = {
      .is_event_ongoing = s_event_ongoing,
    },
  };
  event_put(&event);
}

static bool prv_calendar_filter(SerializedTimelineItemHeader *header, void **context) {
  const time_t now = pbl_realtime();
  return ((header->common.layout == LayoutIdCalendar) &&
          !timeline_event_is_all_day(&header->common) &&
          (timeline_event_is_ongoing(now, header->common.timestamp, header->common.duration) ||
           timeline_event_starts_within(&header->common, now, 0, TIMELINE_EVENT_DELTA_INFINITE)));
}

static uint32_t prv_calendar_update(TimelineItem *item, void **context) {
  s_event_ongoing = item ? timeline_event_is_ongoing(pbl_realtime(), item->header.timestamp,
                                                     item->header.duration)
                         : false;
  prv_put_calendar_event();
  return 0;
}

const TimelineEventImpl *calendar_get_event_service(void) {
  static const TimelineEventImpl s_event_impl = {
    .filter = prv_calendar_filter,
    .update = prv_calendar_update,
  };
  return &s_event_impl;
}

bool calendar_event_is_ongoing(void) {
  return s_event_ongoing;
}
