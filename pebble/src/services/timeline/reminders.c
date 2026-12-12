/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/cron/cron.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/testing.h>
#include <pbl/util/units.h>

#include <pebble/core/event_loop.h>
#include <pebble/popups/notifications/notification_window.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/item.h>
#include <pebble/services/timeline/reminders.h>

PBL_LOG_MODULE_DECLARE(service_timeline, CONFIG_SERVICE_TIMELINE_LOG_LEVEL);

#define INVALID_SNOOZE_DELAY     0
#define HALF_SNOOZE_END_MARK     30                                        // Seconds
#define CONSTANT_SNOOZE_DELAY    (10 * PBL_SEC_PER_MIN)                    // Seconds
#define CONSTANT_SNOOZE_END_MARK (48 * PBL_MIN_PER_HOUR * PBL_SEC_PER_MIN) // Seconds

static void prv_job_callback(struct pbl_cron_job *job, void *data);

static struct pbl_cron_job s_reminder_job = {.cb = prv_job_callback};
static bool s_reminder_armed;
static time_t s_next_reminder_timestamp;
static ReminderId s_next_reminder_id;

bool reminders_mark_has_reminded(ReminderId *reminder_id);

struct prv_reminder_event {
  ReminderEventType type;
  ReminderId id;
};

static void prv_handle_reminder_event(void *data) {
  struct prv_reminder_event *event = data;
  notification_window_handle_reminder(event->type, &event->id);
}

static void prv_put_reminder_event(ReminderId *reminder_id, ReminderEventType type) {
  const struct prv_reminder_event event = {
    .type = type,
    .id = *reminder_id,
  };
  main_work_call_copy(prv_handle_reminder_event, &event, sizeof(event));
}

void reminders_handle_reminder_updated(const Uuid *reminder_id) {
  prv_put_reminder_event((ReminderId *)reminder_id, ReminderUpdated);
}

void reminders_handle_reminder_removed(const Uuid *reminder_id) {
  prv_put_reminder_event((ReminderId *)reminder_id, ReminderRemoved);
}

static void prv_trigger_reminder_sys_work_callback(void *data) {
  ReminderId *item_id = (ReminderId *)data;

  // Mark that we are about to display the reminder
  if (!reminders_mark_has_reminded(item_id)) {
    return;
  }

  prv_put_reminder_event(item_id, ReminderTriggered);
  reminders_update_timer();
}

static void prv_job_callback(struct pbl_cron_job *job, void *data) {
  if (!s_reminder_armed) {
    return;
  }
  if (pbl_sys_work_call(prv_trigger_reminder_sys_work_callback, &s_next_reminder_id)) {
    s_reminder_armed = false;
  } else {
    pbl_cron_job_schedule_at(job, pbl_realtime() + 1);
  }
}

static int prv_set_timer(Reminder *item) {
  s_next_reminder_id = item->header.id;
  s_next_reminder_timestamp = item->header.timestamp;
  s_reminder_armed = true;
  pbl_cron_job_schedule_at(&s_reminder_job, s_next_reminder_timestamp);
  PBL_LOG_DBG("Set reminder for %ld", (long)s_next_reminder_timestamp);
  return 0;
}

int reminders_update_timer(void) {
  PBL_LOG_DBG("Attempting to update timer.");
  s_reminder_armed = false;
  pbl_cron_job_unschedule(&s_reminder_job);

  TimelineItem item = {};
  int rv = reminder_db_next_item_header(&item);
  if (rv == -ENOENT) {
    PBL_LOG_DBG("No more reminders to add to queue.");
    return 0;
  } else if (rv) {
    return rv;
  }

  return prv_set_timer(&item);
}

int reminders_insert(Reminder *reminder) {
  int rv = reminder_db_insert_item(reminder);
  return rv;
}

int reminders_init(void) {
  return reminders_update_timer();
}

int reminders_delete(ReminderId *reminder_id) {
  return reminder_db_delete_item(reminder_id, true /* send_event */);
}

PBL_T_STATIC uint32_t prv_calculate_snooze_delay(TimelineItem *item) {
  time_t current_time_utc = pbl_realtime();
  time_t reminder_time_utc = item->header.timestamp;
  if (current_time_utc <= reminder_time_utc) {
    return INVALID_SNOOZE_DELAY;
  }

  uint32_t snooze_delay;

  // Get parent pin
  const TimelineItemId *parent_id = &item->header.parent_id;
  TimelineItem parent_item;
  int status = pin_db_get(parent_id, &parent_item);
  if (status != 0) {
    return INVALID_SNOOZE_DELAY;
  }

  // Snooze logic:
  // If current_time is more than HALF_SNOOZE_END_MARK before event_time, snooze for half the
  //   remaining time until the event.
  // If current_time is less than HALF_SNOOZE_END_MARK before event_time, and not more than
  //   CONSTANT_SNOOZE_END_MARK after event_time, snooze for CONSTANT_SNOOZE_DELAY.
  // If current_time is more than CONSTANT_SNOOZE_END_MARK after event_time, don't snooze.
  time_t event_time_utc = parent_item.header.timestamp;
  if (event_time_utc > current_time_utc &&
      event_time_utc - current_time_utc > HALF_SNOOZE_END_MARK) {
    // Half-time snooze
    snooze_delay = (event_time_utc - reminder_time_utc) / 2;
  } else if (current_time_utc > event_time_utc &&
             current_time_utc - event_time_utc > CONSTANT_SNOOZE_END_MARK) {
    // Stop snoozing
    snooze_delay = INVALID_SNOOZE_DELAY;
  } else {
    // Constant-time snooze
    snooze_delay = CONSTANT_SNOOZE_DELAY;
  }

  timeline_item_free_allocated_buffer(&parent_item);
  return snooze_delay;
}

bool reminders_can_snooze(Reminder *reminder) {
  return (prv_calculate_snooze_delay((TimelineItem *)reminder) > 0);
}

int reminders_snooze(Reminder *reminder) {
  uint32_t snooze_delay = prv_calculate_snooze_delay((TimelineItem *)reminder);
  if (snooze_delay == 0) {
    return -ENOTSUP;
  }

  // Modify reminder timestamp
  TimelineItem *item = (TimelineItem *)reminder;
  item->header.timestamp = pbl_realtime() + (time_t)snooze_delay;

  // Unset the reminded status
  item->header.reminded = false;

  // Reinsert the reminder
  return reminders_insert(reminder);
}

// only used for tests
struct pbl_cron_job *get_reminder_job(void) {
  return &s_reminder_job;
}

bool get_reminder_armed(void) {
  return s_reminder_armed;
}

time_t get_reminder_timestamp(void) {
  return s_next_reminder_timestamp;
}

ReminderId *get_reminder_id(void) {
  return &s_next_reminder_id;
}

bool reminders_mark_has_reminded(ReminderId *reminder_id) {
  int rv = reminder_db_set_status_bits(reminder_id, TimelineItemStatusReminded);
  return (rv == 0);
}
