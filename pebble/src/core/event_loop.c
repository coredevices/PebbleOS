/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/console/console.h>
#include <pbl/cron/cron.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/task_wdt/task_wdt.h>

#include <pebble/applib/app_launch_reason.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/boot/bootbit.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/core/input_buttons.h>
#include <pebble/core/low_power.h>
#include <pebble/core/main_queue.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/debug/qemu/serial.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/app_run_state.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/battery/battery_monitor.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/clock.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/debounced_connection_service.h>
#include <pebble/services/ecompass.h>
#include <pebble/services/event_service.h>
#include <pebble/services/firmware_update.h>
#include <pebble/services/language_pack.h>
#include <pebble/services/light.h>
#include <pebble/services/music_internal.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/system/factory_reset.h>
#include <pebble/system/panic.h>
#include <pebble/ui/modals/modal_manager.h>
#include <pebble/ui/ui.h>
#ifdef CONFIG_SERVICE_MIC_STREAM
#include <pebble/services/mic_stream.h>
#endif
#ifdef CONFIG_TOUCH
#include <pebble/services/touch/touch.h>
#include <pebble/services/touch/touch_session.h>
#endif
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/struct.h>

#include <pebble/services/alarms/alarm.h>
#include <pebble/services/app_fetch_endpoint.h>
#include <pebble/services/notifications/alerts_preferences.h>
#include <pebble/services/notifications/do_not_disturb.h>
#include <pebble/services/runlevel.h>
#include <pebble/services/stationary.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/services/wakeup.h>
#include <pebble/shell/normal/app_idle_timeout.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/shell_event_loop.h>
#include <pebble/system/die.h>

static const uint32_t FORCE_QUIT_HOLD_MS = 1500;
static void back_button_force_quit_handler(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_back_hold_timer, back_button_force_quit_handler);

#ifndef CONFIG_SHELL_SDK
static const uint32_t BACK_QUICKPRESS_INTERVAL_TICKS = 300;
static const int BACK_QUICKPRESS_COREDUMP_PRESSES = 10;
static uint64_t s_back_quickpress_last = 0;
static int s_back_quickpress_count = 0;
#endif

PBL_WORKQ_DEFINE(main_workq);

void main_work_call(pbl_work_call_fn_t callback, void *data) {
  PebbleEvent event = {
    .type = PEBBLE_CALLBACK_EVENT,
    .callback = {
      .callback = callback,
      .data = data,
    },
  };
  if (pbl_in_isr()) {
    event_put_isr(&event);
  } else {
    event_put(&event);
  }
}

struct prv_copy_call {
  pbl_work_call_fn_t fn;
  uint8_t data[];
};

static void prv_copy_call_run(void *data) {
  struct prv_copy_call *call = data;
  call->fn(call->data);
  pbl_free(call);
}

void main_work_call_copy(pbl_work_call_fn_t fn, const void *data, size_t size) {
  struct prv_copy_call *call = pbl_malloc_check(sizeof(*call) + size);
  call->fn = fn;
  memcpy(call->data, data, size);
  main_work_call(prv_copy_call_run, call);
}

bool launcher_task_is_current_task(void) {
  return (pebble_task_get_current() == PebbleTask_Main);
}

//! Return true if event could cause pop-up
//! Used in getting started and during firmware update
static bool launcher_is_popup_event(PebbleEvent *e) {
  switch (e->type) {
    case PEBBLE_SYS_NOTIFICATION_EVENT:
    case PEBBLE_ALARM_CLOCK_EVENT:
    case PEBBLE_BATTERY_CONNECTION_EVENT:
    case PEBBLE_BATTERY_STATE_CHANGE_EVENT:
      return true;
    default:
      return false;
  }
}

static int s_block_popup_count = 0;

void launcher_block_popups(bool block) {
  if (block) {
    s_block_popup_count++;
  } else {
    PBL_ASSERTN(s_block_popup_count > 0);
    s_block_popup_count--;
  }
}

bool launcher_popups_are_blocked(void) {
  return s_block_popup_count > 0;
}

// FIRM-425: sometimes, if the system goes out to lunch for a long time when
// loading a watchface as a result of pressing 'back', the
// FORCE_QUIT_HOLD_MS timer will trigger.  Check once we wake up and process
// the launcher_force_quit_app event to see if the back button release event
// got processed between the timer firing and Main waking up to do the kill.
static bool s_force_quit_was_cancelled = false;

#ifdef CONFIG_TOUCH
//! Whether the current contact moved or formed a gesture.
static bool s_touch_contact_engaged;

static void prv_map_touch_to_app_framebuffer(TouchEvent *touch) {
  GSize app_size;
  app_manager_get_framebuffer_size(&app_size);
  if (app_size.w <= 0 || app_size.h <= 0 ||
      (app_size.w == PBL_DISPLAY_WIDTH && app_size.h == PBL_DISPLAY_HEIGHT)) {
    return;
  }

  GRect dst = GRect((PBL_DISPLAY_WIDTH - app_size.w) / 2, (PBL_DISPLAY_HEIGHT - app_size.h) / 2,
                    app_size.w, app_size.h);
#if PBL_COLOR && defined(CONFIG_APP_SCALING) && defined(CONFIG_SHELL_PREFS)
  if (shell_prefs_get_legacy_app_render_mode() >= LegacyAppRenderMode_ScalingNearest) {
    dst = compositor_get_scaled_app_frame(app_size);
  }
#endif
  if (dst.size.w <= 0 || dst.size.h <= 0) {
    return;
  }

  const int32_t x = ((int32_t)(touch->x - dst.origin.x) * app_size.w) / dst.size.w;
  const int32_t y = ((int32_t)(touch->y - dst.origin.y) * app_size.h) / dst.size.h;
  touch->x = (int16_t)PBL_CLAMP(x, 0, app_size.w - 1);
  touch->y = (int16_t)PBL_CLAMP(y, 0, app_size.h - 1);
}
#endif

void launcher_cancel_force_quit(void) {
  s_force_quit_was_cancelled = true;
  pbl_delayed_work_cancel(&s_back_hold_timer);
}

static void launcher_force_quit_app(void *data) {
  if (s_force_quit_was_cancelled) {
    // If you see this in logs after FIRM-556 (general system sluggishness)
    // is fixed, please file a bug!
    PBL_LOG_ERR(
        "Timer fired for force quit, but the back button was released before we went to deal with it!  Wow, we must have been really slow!  Please file a bug!");
    return;
  }

  if (low_power_is_active() || factory_reset_ongoing()) {
    PBL_LOG_DBG("Forcekill disabled due to low-power or factory-reset");
    return;
  }

  PBL_LOG_DBG("Force killing app.");
  app_manager_force_quit_to_launcher();
}

static void back_button_force_quit_handler(struct pbl_work *work) {
  // Happens on the work queue thread -- the launcher task may still be "behind"
  // on servicing events, so do check again later once *this* event gets
  // serviced to see if this is still relevant!
  main_work_call(launcher_force_quit_app, nullptr);
}

static void launcher_handle_button_event(PebbleEvent *e) {
  ButtonId button_id = e->button.button_id;
  const bool watchface_running = app_manager_is_watchface_running();

  // trigger the backlight on any button down event
  if (e->type == PEBBLE_BUTTON_DOWN_EVENT) {
    PBL_ANALYTICS_ADD(button_pressed_count, 1);

    if (button_id == BUTTON_ID_BACK && !watchface_running &&
        process_metadata_get_run_level(app_manager_get_current_app_md()) ==
            ProcessAppRunLevelNormal) {
      // Start timer for force-quitting app
      s_force_quit_was_cancelled = false;
      pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_back_hold_timer,
                                  PBL_MSEC(FORCE_QUIT_HOLD_MS));
    }

#ifndef CONFIG_SHELL_SDK
    // 10 quick-presses of the back button triggers a manual coredump, if
    // that feature is enabled in system settings.
    if (button_id == BUTTON_ID_BACK) {
      uint64_t now = pbl_uptime_ticks();
      if ((now - s_back_quickpress_last) > BACK_QUICKPRESS_INTERVAL_TICKS) {
        s_back_quickpress_count = 0;
      }
      s_back_quickpress_last = now;
      s_back_quickpress_count++;
      if (s_back_quickpress_count >= BACK_QUICKPRESS_COREDUMP_PRESSES &&
          shell_prefs_can_coredump_on_request()) {
        reset_with_core_dump(true /* is_forced */);
      }
    }
#endif // !defined(CONFIG_SHELL_SDK)

#ifdef CONFIG_TOUCH
    // Deliberate interaction: open the touch session so touch may navigate.
    touch_session_arm(TouchSessionArmSource_Button);
#endif
    light_button_pressed();
  } else if (e->type == PEBBLE_BUTTON_UP_EVENT) {
    if (button_id == BUTTON_ID_BACK) {
      launcher_cancel_force_quit();
    }
    light_button_released();
  }

  app_idle_timeout_refresh();

  if (compositor_is_animating()) {
    // mask the app task if we're already animating
    e->task_mask |= 1 << PebbleTask_App;
    return;
  }

  const bool is_modal_focused =
      (modal_manager_get_enabled() && !(modal_manager_get_properties() & ModalProperty_Unfocused));
  if (is_modal_focused) {
    // mask the app task if a modal is on top
    e->task_mask |= 1 << PebbleTask_App;
    modal_manager_handle_button_event(e);
    return;
  }

  if (watchface_running) {
    watchface_handle_button_event(e);
    // suppress the button event from the app task
    e->task_mask |= 1 << PebbleTask_App;
  }
}

// This function should handle very basic events (Button clicks, app launching, battery events,
// crashes, etc.
static PBL_NOINLINE void prv_minimal_event_handler(PebbleEvent *e) {
  switch (e->type) {
    case PEBBLE_BUTTON_DOWN_EVENT:
    case PEBBLE_BUTTON_UP_EVENT:
      launcher_handle_button_event(e);
      return;

    case PEBBLE_BATTERY_CONNECTION_EVENT: {
      const bool is_connected = e->battery_connection.is_connected;
      battery_state_handle_connection_event(is_connected);
      if (is_connected) {
        light_enable_interaction();
      } else {
      }
#ifdef CONFIG_SERVICE_STATIONARY_MODE
      stationary_handle_battery_connection_change_event();
#endif
      return;
    }

    case PEBBLE_BATTERY_STATE_CHANGE_EVENT:
      battery_monitor_handle_state_change_event(e->battery_state.new_state);
#ifdef CONFIG_SENSOR_MAG
      ecompass_handle_battery_state_change_event(e->battery_state.new_state);
#endif
      return;

    case PEBBLE_RENDER_READY_EVENT:
      compositor_app_render_ready();
      return;

#ifdef CONFIG_SERVICE_MUSIC
    case PEBBLE_MEDIA_EVENT:
      music_handle_media_event(&e->media);
      return;
#endif

    case PEBBLE_ACCEL_SHAKE_EVENT:
      if (backlight_is_motion_enabled()) {
#ifdef CONFIG_SERVICE_NOTIFICATIONS
        const bool dnd_suppresses_backlight =
            do_not_disturb_is_active() && !alerts_preferences_dnd_get_motion_backlight();
        if (!dnd_suppresses_backlight)
#endif
        {
          light_enable_interaction();
        }
      }
      return;

#ifdef CONFIG_TOUCH
    case PEBBLE_TOUCH_EVENT: {
      // Raw touches only navigate (and hold the backlight) while the
      // interaction session is active; unarmed contact on the idle watchface
      // stays fully inert. Release on liftoff ungated so the refcount can't
      // leak if the session expired or touch was disabled mid-touch.
      TouchWakeGateResult gate = {};
      const bool is_modal_focused = (modal_manager_get_enabled() &&
                                     !(modal_manager_get_properties() & ModalProperty_Unfocused));
      if (e->touch.event.type == TouchEvent_Touchdown) {
        const bool armed = touch_session_is_active();
        // Light follows touch only where something consumes the touch: the
        // modal twin, a live app nav twin (system app under the nav pref, or
        // an explicit opt-in), a raw-subscribed app, or the armed watchface
        // (so touch keeps the woken screen lit). A third-party app that never
        // subscribed to touch gets no touchdown light.
        const bool backlight_driven =
            (touch_nav_enabled() && (is_modal_focused || app_manager_is_watchface_running())) ||
            touch_app_nav_active() || touch_has_app_subscribers();
        bool dnd_suppresses_backlight = false;
#ifdef CONFIG_SERVICE_NOTIFICATIONS
        dnd_suppresses_backlight =
            do_not_disturb_is_active() && !alerts_preferences_dnd_get_touch_backlight();
#endif
        // Also gate on the global touch switch: a Touchdown that raced past a
        // global-off toggle (different queues, no global FIFO) must not grab an
        // unreleasable backlight hold once touch is disabled. Both the toggle
        // and this handler run on Main, so the switch is already settled.
        // DnD only suppresses the light; an armed touch still navigates.
        if (armed && backlight_driven && !dnd_suppresses_backlight &&
            touch_service_is_globally_enabled()) {
          light_touch_down();
        }
        gate = (TouchWakeGateResult){.latch = !armed};
        if (!armed) {
          PBL_ANALYTICS_ADD(touch_gated_touchdown_count, 1);
        }
        s_touch_contact_engaged = false;
        // A finger on the screen is ongoing interaction: halt the app idle timeout until liftoff.
        // A motionless hold emits no further touch events, so a timer refresh alone can't cover it.
        app_idle_timeout_touch_down();
      } else if (e->touch.event.type == TouchEvent_PositionUpdate) {
        s_touch_contact_engaged = true;
        touch_session_extend();
        light_touch_moved();
      } else if (e->touch.event.type == TouchEvent_Liftoff) {
        light_touch_up();
        // A contact that neither moved nor formed a gesture is indistinguishable from a false
        // trigger; letting it extend the session would let a stream of them sustain itself.
        if (s_touch_contact_engaged) {
          touch_session_extend();
        }
        app_idle_timeout_touch_up();
      }
      if (compositor_is_animating() || is_modal_focused) {
        // Mask the app task while the compositor animates or a modal is focused. Otherwise a
        // gesture over a focused modal reaches both the kernel (modal) twin and the app twin
        // underneath, firing two actions for one gesture; masking the app leaves the modal twin
        // as the sole handler (mirrors the button path above). Stamp WITHOUT returning so the
        // wake-gate latch below still runs.
        e->task_mask |= 1 << PebbleTask_App;
      }
      // Stamp on every event so the whole gesture carries the Touchdown latch.
      TouchEvent touch = e->touch.event;
      touch_wake_gate_stamp(&touch, gate);
      if (!is_modal_focused && !app_manager_is_watchface_running()) {
        prv_map_touch_to_app_framebuffer(&touch);
      }
      e->touch.event = touch;
      return;
    }
#endif

    case PEBBLE_GESTURE_EVENT: {
#ifdef CONFIG_TOUCH
      if (e->gesture.event.type == GestureEvent_Palm) {
        // palm gesture turns off the backlight
        light_touch_up();
        light_enable(false);
        touch_session_reset();
        return;
      }
      s_touch_contact_engaged = true;
#endif
      bool wake_on_gesture = false;
      switch (backlight_get_touch_wake()) {
        case BacklightTouchWake_Tap:
          wake_on_gesture = (e->gesture.event.type == GestureEvent_Tap ||
                             e->gesture.event.type == GestureEvent_DoubleTap);
          break;
        case BacklightTouchWake_DoubleTap:
          wake_on_gesture = (e->gesture.event.type == GestureEvent_DoubleTap);
          break;
        case BacklightTouchWake_Off:
        default:
          break;
      }
      if (wake_on_gesture) {
#ifdef CONFIG_TOUCH
        // The wake gesture is the deliberate act that opens the touch session;
        // arm even when DnD keeps the light off, so touch still works.
        touch_session_arm(TouchSessionArmSource_WakeGesture);
#endif
#ifdef CONFIG_SERVICE_NOTIFICATIONS
        const bool dnd_suppresses_backlight =
            do_not_disturb_is_active() && !alerts_preferences_dnd_get_touch_backlight();
        if (!dnd_suppresses_backlight)
#endif
        {
          light_enable_interaction();
        }
      }
      return;
    }

    case PEBBLE_APP_LAUNCH_EVENT:
      if (!app_install_is_app_running(e->launch_app.id)) {
        const LaunchConfigCommon common =
            PBL_NULL_SAFE_FIELD_ACCESS(e->launch_app.data, common, (LaunchConfigCommon){});
        process_manager_launch_process(&(ProcessLaunchConfig){
          .id = e->launch_app.id,
          .common = common,
#ifdef CONFIG_SHELL_SDK
          // Dev iteration: when the phone sends AppRunStateStart (typically
          // `pebble install` over pypkjs), force-kill the current app instead
          // of waiting up to 3s for graceful deinit.  Misbehaving third-party
          // watchfaces that don't promptly dequeue DEINIT (e.g. blocked inside
          // a PEBBLE_SET_TIME_EVENT handler triggered by pypkjs's SetUTC right
          // before install) otherwise stall the install until the dev manually
          // toggles to the launcher.  Real-user normal shell keeps graceful.
          // Flagged as requested so the app manager doesn't treat the kill as a crash.
          .forcefully = (common.reason == APP_LAUNCH_PHONE),
          .kill_requested = (common.reason == APP_LAUNCH_PHONE),
#endif
        });
      }
      return;

    case PEBBLE_WORKER_LAUNCH_EVENT:
      if (!app_install_is_worker_running(e->launch_app.id)) {
        process_manager_launch_process(&(ProcessLaunchConfig){
          .id = e->launch_app.id,
          .common = PBL_NULL_SAFE_FIELD_ACCESS(e->launch_app.data, common, (LaunchConfigCommon){}),
          .worker = true,
        });
      }
      return;

    case PEBBLE_CALLBACK_EVENT:
      e->callback.callback(e->callback.data);
      return;

    case PEBBLE_PROCESS_KILL_EVENT:
      process_manager_handle_kill_event(&e->kill);
      return;

    case PEBBLE_SUBSCRIPTION_EVENT:
      // App button events depend on this, so this needs to be in the minimal event handler.
      event_service_handle_subscription(&e->subscription);
      return;

    default:
      PBL_LOG_VERBOSE("Received an unhandled event (%u)", e->type);
      return;
  }
}

static PBL_NOINLINE void prv_handle_app_fetch_request_event(PebbleEvent *e) {
  AppInstallEntry entry;
  if (!app_install_get_entry_for_install_id(e->app_fetch_request.id, &entry)) {
    PBL_LOG_WRN("App %" PRId32 " to fetch is no longer installed", e->app_fetch_request.id);
    return;
  }
  bool has_worker = app_install_entry_has_worker(&entry);
  app_fetch_binaries(&entry.uuid, e->app_fetch_request.id, has_worker);
}

static PBL_NOINLINE void prv_extended_event_handler(PebbleEvent *e) {
  switch (e->type) {
    case PEBBLE_APP_OUTBOX_MSG_EVENT:
      e->app_outbox_msg.callback(e->app_outbox_msg.data);
      return;

    case PEBBLE_APP_FETCH_REQUEST_EVENT:
      prv_handle_app_fetch_request_event(e);
      return;

    case PEBBLE_ECOMPASS_SERVICE_EVENT:
#ifdef CONFIG_SENSOR_MAG
      ecompass_service_handle();
#endif
      return;

    case PEBBLE_SET_TIME_EVENT: {
#ifdef CONFIG_SERVICE_SERVICES_NORMAL
      PebbleSetTimeEvent *set_time_info = &e->set_time_info;

      // The phone and watch time may be out of sync by a second or two (since
      // we don't account for the time it takes for the request to change the
      // time to propagate to the watch). Thus only update our alarm time if
      // the timezone has changed or a 'substantial' time has passed, or DST
      // state has changed.
      if (set_time_info->gmt_offset_delta != 0 || set_time_info->dst_changed ||
          PBL_ABS(set_time_info->utc_time_delta) > 15) {
        alarm_handle_clock_change();
        wakeup_handle_significant_clock_change();
        pbl_cron_handle_clock_change(set_time_info->utc_time_delta, set_time_info->gmt_offset_delta,
                                     set_time_info->dst_changed);
      } else {
        pbl_cron_handle_clock_correction();
      }

      // Always reschedule wakeup timers on any time change to prevent timers from
      // firing early/late. Wakeup timers use tick-based relative scheduling, so even
      // small time changes (or time resets from crashes) can cause significant skew.
      // This is critical for app wakeup events that must fire at precise times.
      wakeup_handle_clock_change();

      // TODO: evaluate if these need to change on every time update
      do_not_disturb_handle_clock_change();
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
      light_handle_clock_change();
#endif
#endif
      return;
    }
    case PEBBLE_COMM_SESSION_EVENT: {
      PebbleCommSessionEvent *comm_session_event = &e->bluetooth.comm_session_event;
      debounced_connection_service_handle_event(comm_session_event);
      put_bytes_handle_comm_session_event(comm_session_event);
#ifdef CONFIG_SERVICE_MIC_STREAM
      mic_stream_service_handle_comm_session_event(comm_session_event);
#endif
#ifdef CONFIG_SERVICE_APP_MESSAGE
      if (comm_session_event->is_system) {
        // tell the phone which app is running
        const Uuid *running_uuid = &app_manager_get_current_app_md()->uuid;
        if (running_uuid != nullptr) {
          app_run_state_send_update(running_uuid, RUNNING);
        }
      }
#endif
      return;
    }

    default:
      return;
  }
}

//! Tasks that have to be done in between each event.
static void event_loop_upkeep(void) {
  modal_manager_event_loop_upkeep();
}

// NOTE: Marking this as PBL_NOINLINE saves us 150+ bytes on the Main stack
static void PBL_NOINLINE prv_handle_event(PebbleEvent *e) {
  prv_minimal_event_handler(e);

  // FIXME: This logic is pretty wacky, but I'm going to leave it as is to refactor later out of
  // fear of breaking something. This should mimic the exact same behaviour as before but
  // flattened.
  if (s_block_popup_count > 0) {
    // A service has requested that the launcher block any events that may cause
    // pop-ups
    if (launcher_is_popup_event(e)) {
      return;
    }
  }

  if (!launcher_panic_get_current_error()) {
    prv_extended_event_handler(e);
  }

  shell_event_loop_handle_event(e);
}

static PBL_NOINLINE void prv_launcher_main_loop_init(void) {
  process_manager_init();
  app_manager_init();
  worker_manager_init();
  vibes_init();
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  // The chime path uses alerts prefs and the vibe pattern service, so only
  // arm it once vibes_init() has run; it must never fire before this point.
  clock_hourly_chime_arm();
#endif
  battery_charger_init();
  battery_monitor_init();
#ifdef CONFIG_SENSOR_MAG
  ecompass_service_init();
#endif
  tick_timer_service_init();
  debounced_connection_service_init();
  event_service_system_init();
  modal_manager_init();

  shell_event_loop_init();

#ifdef CONFIG_SERVICE_STATIONARY_MODE
  stationary_init();
#endif

  pbl_task_wdt_feed_self();

  // if we are in launcher panic, don't turn on any extra services.
  const RunLevel run_level =
      launcher_panic_get_current_error() ? RunLevel_BareMinimum : RunLevel_Normal;
  services_set_runlevel(run_level);

  // emulate a button press-and-release to turn on/off the backlight
  light_button_pressed();
  light_button_released();

#ifdef CONFIG_SERVICE_LANGUAGE_PACK
  language_pack_set_resource(shell_prefs_get_language_resource_id());
#endif
  app_manager_start_first_app();

#ifdef CONFIG_APP_INSTALL
  // Launch the default worker. If any of the buttons are down, or we hit 2 strikes already,
  // skip this. This insures that we don't enter PRF for a bad worker.
  if (launcher_panic_get_current_error()) {
    PBL_LOG_WRN("Not launching worker because launcher panic");
  } else if (input_buttons_get_state() != 0) {
    PBL_LOG_WRN("Not launching worker because button held");
  } else if (bootbit_fw_fail_count_get() >= 2U) {
    PBL_LOG_WRN("Not launching worker because of 2 strikes");
  } else {
    process_manager_launch_process(&(ProcessLaunchConfig){
      .id = worker_manager_get_default_install_id(),
      .worker = true,
    });
  }
#endif

#ifdef CONFIG_QEMU_SERIAL
  qemu_serial_notify_ready();
#endif
#ifdef CONFIG_CONSOLE_INPUT
  pbl_console_enable_prompt();
#endif
}

static void prv_event_work(struct pbl_work *work) {
  // Static to save stack space
  static PebbleEvent e;

  if (event_take(&e)) {
    const PebbleTaskBitset main_task_bit = (1 << PebbleTask_Main);
    const bool is_not_masked_out_from_main = !(e.task_mask & main_task_bit);
    if (is_not_masked_out_from_main) {
      prv_handle_event(&e);
    }

    event_service_handle_event(&e);

    event_cleanup(&e);
  }

  // One event per run, so other work on the queue runs in between
  if (main_queue_pending()) {
    pbl_work_submit(&main_workq, work);
  }
}

static PBL_WORK_DEFINE(s_event_work, prv_event_work);

static void prv_main_workq_wait(struct pbl_workq *q, bool waiting) {
  pbl_task_wdt_set_waiting(waiting);
}

static void prv_main_workq_done(struct pbl_workq *q) {
  pbl_task_wdt_feed_self();
  event_loop_upkeep();
}

static const struct pbl_workq_ops s_main_workq_ops = {
  .wait = prv_main_workq_wait,
  .done = prv_main_workq_done,
};

void launcher_main_loop(void) {
  PBL_LOG_INFO("Starting Launcher");

  prv_launcher_main_loop_init();

  pbl_workq_set_ops(&main_workq, &s_main_workq_ops);
  main_queue_set_work(&main_workq, &s_event_work);
  pbl_workq_thread(&main_workq);

  unreachable();
}
