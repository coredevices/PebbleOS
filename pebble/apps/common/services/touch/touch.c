/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/input/touch.h>
#include <pbl/input/input.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/platform.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/graphics/ui/touch_event.h>
#include <pebble/services/touch/touch.h>
#include <pebble/services/touch/touch_session.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DEFINE(service_touch, CONFIG_SERVICE_TOUCH_LOG_LEVEL);

static_assert((PBL_DISPLAY_WIDTH <= TOUCH_PACKED_COORD_MAX) &&
                  (PBL_DISPLAY_HEIGHT <= TOUCH_PACKED_COORD_MAX),
              "Touch coordinates must fit in the packed subscriber data");

static void prv_touch_subscribers_changed(const struct pbl_wire_domain *domain, bool subscribed);

PBL_WIRE_CHANNEL_DEFINE(touch_raw_chan);
PBL_WIRE_USER_CHANNEL_DEFINE_TRACKED(touch_chan, prv_touch_subscribers_changed, &main_workq);
PBL_WIRE_CHANNEL_DEFINE(touch_gesture_chan);

static TouchState s_touch_state = TouchState_FingerUp;
static int16_t s_last_x;
static int16_t s_last_y;

static PBL_MUTEX_DEFINE(s_touch_mutex);

//! Bitmask by PebbleTask of tasks subscribed to touch_chan.
static uint8_t s_subscriber_tasks = 0;
//! Bitmask by PebbleTask of tasks with a live raw-slot subscription
//! (touch_service_subscribe). Tracked apart from s_subscriber_tasks because the nav twins'
//! system-slot handlers share the same per-task subscription.
static uint8_t s_raw_subscriber_tasks = 0;
static bool s_backlight_subscribed = false;
static bool s_system_hold_subscribed = false;
static bool s_nav_enabled = false;
static bool s_app_nav_active = false;
static bool s_globally_enabled = true;
static bool s_locked = false;
static bool s_sensor_enabled = false;
static bool s_rotated = false;
//! Set while an injected gesture owns the sensor, between its touchdown and liftoff. Physical
//! samples are ignored for its duration so the synthetic path cannot be corrupted mid-swipe.
static bool s_injecting = false;

static void prv_apply_rotation(int16_t *x, int16_t *y) {
  if (s_rotated) {
    *x = (PBL_DISPLAY_WIDTH - 1) - *x;
    *y = (PBL_DISPLAY_HEIGHT - 1) - *y;
  }
}

//! Touch is globally enabled and not locked. Caller must hold s_touch_mutex.
static bool prv_is_on(void) {
  return s_globally_enabled && !s_locked;
}

//! Powers the sensor while touch is on and has subscribers. Caller must hold s_touch_mutex.
static void prv_update_sensor(void) {
  const bool enable = prv_is_on() && ((s_subscriber_tasks != 0) || s_backlight_subscribed ||
                                      s_system_hold_subscribed);
  int ret;

  if (enable == s_sensor_enabled) {
    return;
  }

  if (enable) {
    ret = pbl_touch_enable(TOUCH);
    if (ret != 0) {
      PBL_LOG_WRN("Touch: could not enable the touchscreen (%d)", ret);
      return;
    }
  } else {
    (void)pbl_touch_disable(TOUCH);
  }

  s_sensor_enabled = enable;
}

static void prv_touch_subscribers_changed(const struct pbl_wire_domain *domain, bool subscribed) {
  const PebbleTask task = pebble_task_for_wire_domain(domain);
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  if (subscribed) {
    s_subscriber_tasks |= (uint8_t)(1u << task);
  } else {
    s_subscriber_tasks &= (uint8_t)~(1u << task);
    // An app whose touch subscription disappears (task exit, or both slots emptied) cannot have
    // a live raw handler or nav dispatcher anymore; drop its raw-slot mark and the app-nav-active
    // flag so a crashed app cannot leak backlight-follow behavior.
    if (task == PebbleTask_App) {
      s_raw_subscriber_tasks &= (uint8_t)~(1u << task);
      s_app_nav_active = false;
    }
  }
  prv_update_sensor();
  PBL_LOG_DBG("Touch: subscribers=0x%" PRIx8, s_subscriber_tasks);
  pbl_mutex_unlock(&s_touch_mutex);
}

void touch_process_cleanup(PebbleTask task) {
  // The next process may subscribe before prv_touch_subscribers_changed() reports this one gone
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_raw_subscriber_tasks &= (uint8_t)~(1u << task);
  if (task == PebbleTask_App) {
    s_app_nav_active = false;
  }
  pbl_mutex_unlock(&s_touch_mutex);
}

bool touch_nav_enabled(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  const bool enabled = s_nav_enabled;
  pbl_mutex_unlock(&s_touch_mutex);
  return enabled;
}

void touch_set_nav_enabled(bool enabled) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_nav_enabled = enabled;
  pbl_mutex_unlock(&s_touch_mutex);
}

bool touch_app_nav_active(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  const bool active = s_app_nav_active;
  pbl_mutex_unlock(&s_touch_mutex);
  return active;
}

void touch_set_app_nav_active(bool active) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_app_nav_active = active;
  pbl_mutex_unlock(&s_touch_mutex);
}

bool touch_has_app_subscribers(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  // Only explicit raw-slot subscriptions (touch_service_subscribe) count as
  // app subscribers. s_subscriber_tasks cannot be used: the nav twins'
  // system-slot handlers share the same per-task subscription and would read
  // as apps here, re-enabling wake-on-every-touch with menu gestures off.
  const bool has_apps = (s_raw_subscriber_tasks != 0);
  pbl_mutex_unlock(&s_touch_mutex);
  return has_apps;
}

//! Sets the global enable or the lock, and drops the touch in progress when touch goes off
static void prv_set_switch(bool *flag, bool value) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  if (*flag == value) {
    pbl_mutex_unlock(&s_touch_mutex);
    return;
  }
  const bool was_on = prv_is_on();
  *flag = value;
  const bool is_on = prv_is_on();
  prv_update_sensor();
  pbl_mutex_unlock(&s_touch_mutex);

  if (was_on && !is_on) {
    // A finger down when touch is torn down never gets a Liftoff otherwise, so
    // the backlight hold counter stays pinned. Synthesize one before the reset
    // zeroes the last coordinates.
    touch_release_active();
    // Avoid delivering stale position on re-enable.
    touch_reset();
  }
}

void touch_service_set_globally_enabled(bool enabled) {
  prv_set_switch(&s_globally_enabled, enabled);
}

void touch_service_set_locked(bool locked) {
  prv_set_switch(&s_locked, locked);
}

bool touch_service_is_globally_enabled(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  const bool enabled = prv_is_on();
  pbl_mutex_unlock(&s_touch_mutex);
  return enabled;
}

PBL_SYSCALL(bool, sys_touch_service_is_enabled) {
  return touch_service_is_globally_enabled();
}

PBL_SYSCALL(bool, sys_touch_nav_enabled) {
  return touch_nav_enabled();
}

PBL_SYSCALL(bool, sys_touch_app_nav_active) {
  return touch_app_nav_active();
}

PBL_SYSCALL(void, sys_touch_set_app_nav_active, (VAL, bool, active)) {
  if (pebble_task_get_current() != PebbleTask_App) {
    return;
  }
  touch_set_app_nav_active(active);
}

void touch_set_raw_subscribed(PebbleTask task, bool subscribed) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  if (subscribed) {
    s_raw_subscriber_tasks |= (uint8_t)(1u << task);
  } else {
    s_raw_subscriber_tasks &= (uint8_t)~(1u << task);
  }
  pbl_mutex_unlock(&s_touch_mutex);
}

PBL_SYSCALL(void, sys_touch_set_raw_subscribed, (VAL, bool, subscribed)) {
  touch_set_raw_subscribed(pebble_task_get_current(), subscribed);
}

PBL_SYSCALL(void, sys_touch_reset) {
  touch_reset();
}

void touch_set_backlight_enabled(bool enabled) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_backlight_subscribed = enabled;
  prv_update_sensor();
  pbl_mutex_unlock(&s_touch_mutex);
}

void touch_set_system_hold(bool held) {
  // Permanent sensor hold for the nav feature, taken when the master nav pref turns on and
  // released when it turns off.
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_system_hold_subscribed = held;
  prv_update_sensor();
  pbl_mutex_unlock(&s_touch_mutex);
}

static void prv_put_touch_event(TouchEventType type, int16_t x, int16_t y) {
  const TouchEvent event = {
    .type = type,
    .x = x,
    .y = y,
  };
  pbl_wire_publish(&touch_raw_chan, touch_event_pack(&event));
}

static void prv_put_gesture_event(GestureEventType gesture, int16_t x, int16_t y) {
  const GestureEvent event = {
    .type = gesture,
    .x = x,
    .y = y,
  };
  pbl_wire_publish(&touch_gesture_chan, gesture_event_pack(&event));
}

void touch_deliver(const TouchEvent *event, bool app_masked) {
  const struct pbl_wire_domain *except =
      app_masked ? pebble_task_wire_domain(PebbleTask_App) : nullptr;
  pbl_wire_publish_except(&touch_chan, except, touch_event_pack(event));
}

static void prv_arm_session_cb(void *unused) {
  // touch_session is Main-only, and injection runs off a timer callback.
  touch_session_arm(TouchSessionArmSource_Injected);
}

//! Applies one sample's state transition and queues the matching events.
//! Caller must hold s_touch_mutex. The events are queued with the lock held so a concurrent
//! sample cannot interleave between a transition and the event it produced.
static void prv_apply_update(TouchState touch_state, int16_t x, int16_t y, bool injected) {
  if (s_touch_state != touch_state) {
    s_touch_state = touch_state;
    s_last_x = x;
    s_last_y = y;

    if (touch_state == TouchState_FingerDown) {
      if (!injected) {
        // Synthetic contact must not read as user engagement.
        PBL_ANALYTICS_ADD(touch_event_count, 1);
      }
      PBL_LOG_DBG("Touch: Touchdown @ (%" PRId16 ", %" PRId16 ")", x, y);
      prv_put_touch_event(TouchEvent_Touchdown, x, y);
    } else {
      PBL_LOG_DBG("Touch: Liftoff");
      prv_put_touch_event(TouchEvent_Liftoff, x, y);
    }
    return;
  }

  if (touch_state == TouchState_FingerDown && (x != s_last_x || y != s_last_y)) {
    s_last_x = x;
    s_last_y = y;
    PBL_LOG_DBG("Touch: Position Update @ (%" PRId16 ", %" PRId16 ")", x, y);
    prv_put_touch_event(TouchEvent_PositionUpdate, x, y);
  }
}

void touch_handle_update(TouchState touch_state, int16_t x, int16_t y) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  if (!prv_is_on() || s_injecting) {
    pbl_mutex_unlock(&s_touch_mutex);
    return;
  }
  prv_apply_rotation(&x, &y);
  prv_apply_update(touch_state, x, y, false /* injected */);
  pbl_mutex_unlock(&s_touch_mutex);
}

bool touch_handle_injected_update(TouchInjectPhase phase, int16_t x, int16_t y) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  if (!prv_is_on()) {
    pbl_mutex_unlock(&s_touch_mutex);
    return false;
  }
  if (phase == TouchInjectPhase_Begin) {
    // Whoever puts a finger down first owns the sensor until the gesture ends.
    if (s_injecting || (s_touch_state == TouchState_FingerDown)) {
      pbl_mutex_unlock(&s_touch_mutex);
      return false;
    }
    s_injecting = true;
    // Arm before the touchdown is queued: both land on Main in order, so the gate sees an
    // armed session rather than dropping the gesture as unarmed idle-watchface contact.
    main_work_call(prv_arm_session_cb, nullptr);
  } else if (!s_injecting) {
    // The gesture lost the sensor (reset, or touch switched off and back on). Refusing here is
    // what lets the caller abort, rather than having this sample taken as a new touchdown from
    // the middle of its path.
    pbl_mutex_unlock(&s_touch_mutex);
    return false;
  } else if (phase == TouchInjectPhase_End) {
    s_injecting = false;
  }

  // Injected coordinates are already the ones the UI observes, so no rotation is applied. The
  // sample is applied under the same lock hold as the arbitration above: dropping the lock in
  // between would let a physical sample or a reset interleave and garble the event stream.
  const TouchState touch_state =
      (phase == TouchInjectPhase_End) ? TouchState_FingerUp : TouchState_FingerDown;
  prv_apply_update(touch_state, x, y, true /* injected */);
  pbl_mutex_unlock(&s_touch_mutex);
  return true;
}

bool touch_injection_is_available(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  const bool available = prv_is_on() && (s_injecting || (s_touch_state != TouchState_FingerDown));
  pbl_mutex_unlock(&s_touch_mutex);
  return available;
}

void touch_handle_gesture(TouchGesture gesture, int16_t x, int16_t y) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);

  if (!prv_is_on()) {
    pbl_mutex_unlock(&s_touch_mutex);
    return;
  }

  // Drivers report gestures alongside the raw samples they are derived from, so a real finger
  // landing mid-injection would otherwise reach subscribers even though its samples do not.
  if (s_injecting) {
    pbl_mutex_unlock(&s_touch_mutex);
    return;
  }

  prv_apply_rotation(&x, &y);

  PBL_LOG_DBG("Gesture: %d @ (%" PRId16 ", %" PRId16 ")", gesture, x, y);

  switch (gesture) {
    case TouchGesture_Tap:
      PBL_ANALYTICS_ADD(gesture_tap_count, 1);
      prv_put_gesture_event(GestureEvent_Tap, x, y);
      break;
    case TouchGesture_DoubleTap:
      PBL_ANALYTICS_ADD(gesture_double_tap_count, 1);
      prv_put_gesture_event(GestureEvent_DoubleTap, x, y);
      break;
    case TouchGesture_Palm:
      prv_put_gesture_event(GestureEvent_Palm, x, y);
      break;
    default:
      break;
  }

  pbl_mutex_unlock(&s_touch_mutex);
}

// Reported X and Y ranges, after the touchscreen's axis swap.
static uint16_t prv_range_x(void) {
  const struct pbl_touch_props *props = pbl_touch_get_props(TOUCH);

  return props->swapped_x_y ? props->size_y : props->size_x;
}

static uint16_t prv_range_y(void) {
  const struct pbl_touch_props *props = pbl_touch_get_props(TOUCH);

  return props->swapped_x_y ? props->size_x : props->size_y;
}

// Maps a coordinate from the touchscreen's range to the framebuffer's.
static int16_t prv_scale(int32_t value, uint16_t range, int16_t fb_range) {
  return (int16_t)(value * fb_range / range);
}

// Input reports are built by a single driver context, so the pending report needs no lock.
static struct {
  bool has_sample;
  bool has_gesture;
  bool down;
  TouchGesture gesture;
  int16_t x;
  int16_t y;
} s_report;

static void prv_input_cb(const struct pbl_input_event *evt, void *user_data) {
  switch (evt->type) {
    case PBL_INPUT_EV_KEY:
      if (evt->code != PBL_INPUT_BTN_TOUCH) {
        return;
      }
      s_report.has_sample = true;
      s_report.down = evt->value != 0;
      break;
    case PBL_INPUT_EV_ABS:
      if (evt->code == PBL_INPUT_ABS_X) {
        s_report.x = prv_scale(evt->value, prv_range_x(), PBL_DISPLAY_WIDTH);
      } else if (evt->code == PBL_INPUT_ABS_Y) {
        s_report.y = prv_scale(evt->value, prv_range_y(), PBL_DISPLAY_HEIGHT);
      } else {
        return;
      }
      break;
    case PBL_INPUT_EV_GES:
      switch (evt->code) {
        case PBL_INPUT_GES_TAP:
          s_report.gesture = TouchGesture_Tap;
          break;
        case PBL_INPUT_GES_DOUBLE_TAP:
          s_report.gesture = TouchGesture_DoubleTap;
          break;
        case PBL_INPUT_GES_PALM:
          s_report.gesture = TouchGesture_Palm;
          break;
        default:
          return;
      }
      s_report.has_gesture = true;
      break;
    default:
      return;
  }

  if (!evt->sync) {
    return;
  }

  if (s_report.has_gesture) {
    touch_handle_gesture(s_report.gesture, s_report.x, s_report.y);
  }
  if (s_report.has_sample) {
    touch_handle_update(s_report.down ? TouchState_FingerDown : TouchState_FingerUp, s_report.x,
                        s_report.y);
  }
  s_report.has_sample = false;
  s_report.has_gesture = false;
}

PBL_INPUT_CALLBACK_DEFINE(prv_input_cb, nullptr);

void touch_reset(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_touch_state = TouchState_FingerUp;
  s_last_x = 0;
  s_last_y = 0;
  // Ownership ends with the finger it belonged to; leaving it set would block physical touch for
  // good, since the injected liftoff that would clear it can no longer arrive.
  s_injecting = false;
  pbl_mutex_unlock(&s_touch_mutex);
}

void touch_release_active(void) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  const bool was_down = (s_touch_state == TouchState_FingerDown);
  const int16_t x = s_last_x;
  const int16_t y = s_last_y;
  s_touch_state = TouchState_FingerUp;
  // The gesture is over however it was owned; see touch_reset().
  s_injecting = false;
  pbl_mutex_unlock(&s_touch_mutex);

  if (was_down) {
    PBL_LOG_DBG("Touch: synthetic Liftoff @ (%" PRId16 ", %" PRId16 ")", x, y);
    prv_put_touch_event(TouchEvent_Liftoff, x, y);
  }
}

static bool s_wake_gate_latch;

void touch_wake_gate_stamp(TouchEvent *event, TouchWakeGateResult gate) {
  if (event->type == TouchEvent_Touchdown) {
    s_wake_gate_latch = gate.latch;
  }
  event->non_navigational = s_wake_gate_latch;
}

void touch_set_rotated(bool rotated) {
  pbl_mutex_lock(&s_touch_mutex, PBL_FOREVER);
  s_rotated = rotated;
  pbl_mutex_unlock(&s_touch_mutex);
}
