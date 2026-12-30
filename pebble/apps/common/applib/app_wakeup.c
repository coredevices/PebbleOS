/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "app_time32.h"

#include <errno.h>

#include <pebble/applib/app_wakeup.h>
#include <pebble/applib/status.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/wakeup.h>
#include <pebble/syscalls.h>

static void do_handle(void *data, void *context) {
  WakeupHandler wakeup_handler = app_state_get_wakeup_handler();
  if (wakeup_handler != nullptr) {
    WakeupInfo info;
    sys_wakeup_get_fired(&info);
    wakeup_handler(info.wakeup_id, info.wakeup_reason);
  }
}

void app_wakeup_service_subscribe(WakeupHandler handler) {
  if (handler) {
    app_state_set_wakeup_handler(handler);
    // Fields are assigned one by one: the app may subscribe twice, and the subscriber's link to the
    // next one must survive.
    struct pbl_wire_subscriber *wakeup_subscriber = app_state_get_wakeup_subscriber();
    wakeup_subscriber->chan = &wakeup_chan;
    wakeup_subscriber->fn = do_handle;
    pbl_wire_subscribe(wakeup_subscriber);
  }
}

static status_t prv_status_from_errno(int err) {
  return (err == -EDQUOT) ? E_OUT_OF_RESOURCES : status_from_errno(err);
}

WakeupId app_wakeup_schedule(time_t timestamp, int32_t cookie, bool notify_if_missed) {
  WakeupId id = sys_wakeup_schedule(timestamp, cookie, notify_if_missed);
  return (id < 0) ? prv_status_from_errno(id) : id;
}

void app_wakeup_cancel(WakeupId wakeup_id) {
  sys_wakeup_delete(wakeup_id);
}

void app_wakeup_cancel_all(void) {
  sys_wakeup_cancel_all_for_app();
}

bool app_wakeup_get_launch_event(WakeupId *wakeup_id, int32_t *cookie) {
  WakeupInfo wakeup_info;
  sys_process_get_wakeup_info(&wakeup_info);
  // If the id is invalid, return false
  if (wakeup_info.wakeup_id <= 0) {
    return false;
  }

  *wakeup_id = wakeup_info.wakeup_id;
  *cookie = wakeup_info.wakeup_reason;
  return true;
}

bool app_wakeup_query(WakeupId wakeup_id, time_t *timestamp) {
  time_t scheduled_time = sys_wakeup_query(wakeup_id);
  if (scheduled_time < 0) {
    scheduled_time = prv_status_from_errno(scheduled_time);
  }
  if (timestamp != nullptr) {
    *timestamp = scheduled_time;
  }

  return (scheduled_time >= 0) ? true : false;
}

WakeupId app_wakeup_schedule_time32(pbl_time32_t timestamp, int32_t cookie, bool notify_if_missed) {
  return app_wakeup_schedule(app_time_from_time32(timestamp), cookie, notify_if_missed);
}

bool app_wakeup_query_time32(WakeupId wakeup_id, pbl_time32_t *timestamp) {
  time_t scheduled_time;
  const bool scheduled = app_wakeup_query(wakeup_id, &scheduled_time);
  if (timestamp != nullptr) {
    *timestamp = pbl_time_to_time32(scheduled_time);
  }
  return scheduled;
}
