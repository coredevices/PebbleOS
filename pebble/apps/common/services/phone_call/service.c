/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/ancs.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/session.h>
#include <pbl/util/testing.h>
#include <pbl/wire/wire.h>

#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>
#include <pebble/popups/phone_ui.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/notifications/ancs/ancs.h>
#include <pebble/services/notifications/ancs/ancs_phone_call.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_pp.h>

PBL_LOG_MODULE_DEFINE(service_phone_call, CONFIG_SERVICE_PHONE_CALL_LOG_LEVEL);

//! This service is a little confusing, but generally here is how the phone calls work:
//! On Android:
//! - The watch gets PP messages (parsed in phone_pp.c), which come in as events happen.
//! - The watch can decline / hangup the call by sending PP messages to the phone.
//! On iOS:
//! - The watch gets incoming calls from ANCS (parsed in ancs_notifications.c).
//! - After that the watch must poll the phone for its status if not iOS 9+ (using PP messages).
//! - On iOS 9, ANCS tells us when the phone stops ringing
//! - The watch can pickup / decline a call using ANCS actions
//! - We don't show the ongoing call UI because we must continue to poll so that we know when the
//!   call ends, which consumes a lot of battery especially for longer calls. On iOS 9, we only
//!   know when the phone stops ringing, we don't know what happens after the user accepts/rejects
//! With hands-free (Bluetooth Classic) connected, on either:
//! - The phone tells its calls there, and the watch answers, declines and hangs up there too.
//! - What the other sources tell of the same call only gives who calls. A call they are the only
//!   ones to tell, as some apps make, is shown from them once hands-free had its time to tell it.

static bool s_call_in_progress = false;
static PhoneCallSource s_call_source;

// When using Android this is the cookie, when using ANCS this is the NotificationUUID
static uint32_t s_call_identifier;

// If the mobile app is closed we won't receive PP messages and thus might miss a call end event
// which puts us in a bad state until BT disconnects
static bool s_mobile_app_is_connected;

// We can't expect iOS to reliably send us phone call events, so we must poll for the current
// status of the phone call
static void prv_timer_callback(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_call_watchdog, prv_timer_callback);
//! Cleared before canceling, so a running callback does not re-arm
static bool s_call_watchdog_active;
static pbl_tick_t s_call_watchdog_period;

static void prv_handle_call_end(bool disconnected);
static void prv_cancel_call_watchdog(void);

static bool prv_call_is_ancs(void) {
  return (s_call_source == PhoneCallSource_ANCS_Legacy) || (s_call_source == PhoneCallSource_ANCS);
}

static bool prv_call_is_handsfree(void) {
  return s_call_source == PhoneCallSource_Handsfree;
}

// These sources rely on the mobile app to tell when the phone has stopped ringing
static bool prv_source_needs_mobile_app(PhoneCallSource source) {
  return (source == PhoneCallSource_PP) || (source == PhoneCallSource_ANCS_Legacy);
}

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
// How long hands-free has to tell a call another source told first
#define HANDSFREE_WAIT_MS         1500
#define HANDSFREE_RING_TIMEOUT_MS 60000

// The incoming call of another source that waits for hands-free to tell it too
static PebblePhoneEvent s_held_event;
static EventedTimerID s_held_timer = EVENTED_TIMER_INVALID_ID;
// Another source gave who calls, which hands-free only replaces with a name
static bool s_caller_from_other_source;
// The hands-free call was answered, on the watch or on the phone
static bool s_handsfree_call_started;

// HFP does not report other headsets. Keep the phone action even after HFP takes over.
static uint32_t s_ring_token;
static bool s_headset_available;
static PhoneCallSource s_answer_source;
static uint32_t s_answer_id;

static bool s_outgoing;
// Main owns both timers. The app only reads whether confirmation is still possible.
static atomic_bool s_preparing;
static EventedTimerID s_preview_timer = EVENTED_TIMER_INVALID_ID;

static void prv_stop_preview(bool release) {
  if (atomic_exchange(&s_preparing, false)) {
    evented_timer_cancel(s_preview_timer);
    s_preview_timer = EVENTED_TIMER_INVALID_ID;
    if (release) {
      bt_handsfree_call_request(HandsfreeRequest_Release);
    }
  }
}

static void prv_preview_timeout(void *data) {
  s_preview_timer = EVENTED_TIMER_INVALID_ID;
  prv_stop_preview(true);
}

static void prv_prepare_dial(void *data) {
  if (!*(bool *)data) {
    prv_stop_preview(true);
  } else if (!s_call_in_progress && !atomic_load(&s_preparing) &&
             (!bt_handsfree_is_on_demand() ||
              bt_handsfree_call_request(HandsfreeRequest_Incoming))) {
    s_preview_timer = evented_timer_register(20000, false, prv_preview_timeout, nullptr);
    if (s_preview_timer == EVENTED_TIMER_INVALID_ID) {
      bt_handsfree_call_request(HandsfreeRequest_Release);
    } else {
      atomic_store(&s_preparing, true);
    }
  }
}

void phone_call_prepare_dial(bool prepare) {
  main_work_call_copy(prv_prepare_dial, &prepare, sizeof(prepare));
}

bool phone_call_is_preparing_dial(void) {
  return atomic_load(&s_preparing);
}

bool phone_call_dial_ready(void) {
  return phone_call_is_preparing_dial() && bt_handsfree_can_dial();
}

static EventedTimerID s_ring_timer = EVENTED_TIMER_INVALID_ID;

static void prv_cancel_ring_timer(void) {
  if (s_ring_timer != EVENTED_TIMER_INVALID_ID) {
    evented_timer_cancel(s_ring_timer);
    s_ring_timer = EVENTED_TIMER_INVALID_ID;
  }
}

static void prv_ring_timeout(void *data) {
  s_ring_timer = EVENTED_TIMER_INVALID_ID;
  PBL_ANALYTICS_ADD(bt_hfp_ring_timeout_count, 1);
  PBL_LOG_DBG("Classic ring deadline reached");
  prv_handle_call_end(true);
}

static bool prv_wake_for_ring(HandsfreeRequest request) {
  prv_stop_preview(false);
  if (bt_handsfree_call_request(request)) {
    s_ring_timer =
        evented_timer_register(HANDSFREE_RING_TIMEOUT_MS, false, prv_ring_timeout, nullptr);
    if (s_ring_timer == EVENTED_TIMER_INVALID_ID) {
      PBL_LOG_ERR("Cannot schedule Classic ring timeout");
      bt_handsfree_call_request(HandsfreeRequest_Release);
    }
  }
  return s_ring_timer != EVENTED_TIMER_INVALID_ID;
}

static void prv_handle_incoming_call(const PebblePhoneEvent *event);

static bool prv_is_holding(void) {
  return s_held_timer != EVENTED_TIMER_INVALID_ID;
}

static void prv_drop_held(void) {
  if (!prv_is_holding()) {
    return;
  }

  evented_timer_cancel(s_held_timer);
  s_held_timer = EVENTED_TIMER_INVALID_ID;
  phone_call_util_destroy_caller(s_held_event.caller);
  s_held_event.caller = nullptr;
}

// Hands-free did not tell the call: it is the one of its source alone
static void prv_held_timeout(void *data) {
  s_held_timer = EVENTED_TIMER_INVALID_ID;
  prv_handle_incoming_call(&s_held_event);
  phone_call_util_destroy_caller(s_held_event.caller);
  s_held_event.caller = nullptr;
}

static void prv_hold(const PebblePhoneEvent *event) {
  prv_drop_held();
  s_held_event = *event;
  s_held_timer =
      evented_timer_register(HANDSFREE_WAIT_MS, false /* repeating */, prv_held_timeout, nullptr);
}

static void prv_remember_answer(const PebblePhoneEvent *event) {
  // HFP may ring before CoreApp knows about the call. Query once a phone action exists.
  if (s_answer_source != event->source || s_answer_id != event->call_identifier) {
    s_answer_source = event->source;
    s_answer_id = event->call_identifier;
    s_headset_available = false;
    ++s_ring_token;
    if (bt_handsfree_is_enabled()) {
      pp_check_headset(s_ring_token);
    }
  }
}

static void prv_reset_answer(void) {
  s_answer_source = PhoneCallSource_Handsfree;
  s_headset_available = false;
}

static void prv_show_caller_from_other_source(PebblePhoneCaller *caller) {
  if (caller) {
    s_caller_from_other_source = true;
    phone_ui_handle_caller_id(caller);
  }
}

//! Sorts out what the other sources tell while hands-free is connected.
//! @return true if the event is dealt with, and its caller with it
static bool prv_handle_event_beside_handsfree(const PebblePhoneEvent *event) {
  if (event->source == PhoneCallSource_Handsfree) {
    if (s_outgoing && event->type == PhoneEventType_Incoming && !s_handsfree_call_started) {
      // A real incoming call won the race with Call Back. Keep the same Classic link.
      s_outgoing = false;
      s_caller_from_other_source = false;
      prv_reset_answer();
      phone_ui_handle_incoming_call(event->caller, true, event->source);
      PBL_ANALYTICS_ADD(phone_call_incoming_count, 1);
      phone_call_util_destroy_caller(event->caller);
      return true;
    }
    if (atomic_load(&s_preparing) && event->type == PhoneEventType_Incoming) {
      // Classic was already up for review. A real call takes priority.
      prv_stop_preview(false);
      prv_handle_incoming_call(event);
      if (bt_handsfree_is_on_demand()) {
        prv_wake_for_ring(HandsfreeRequest_Incoming);
      }
      phone_call_util_destroy_caller(event->caller);
      return true;
    }
    // Ignore late events after a cancelled page. Only a phone call can wake Classic.
    if (!s_call_in_progress && bt_handsfree_is_on_demand()) {
      phone_call_util_destroy_caller(event->caller);
      return true;
    }
    if (s_call_in_progress && s_ring_timer != EVENTED_TIMER_INVALID_ID &&
        !prv_call_is_handsfree() &&
        (event->type == PhoneEventType_Incoming || event->type == PhoneEventType_Start)) {
      // Adopt the call without ringing twice or replacing the caller with a number.
      if (s_call_watchdog_active) {
        prv_cancel_call_watchdog();
      }
      s_call_source = PhoneCallSource_Handsfree;
      s_caller_from_other_source = true;
      return false;
    }
    // The call in progress stays with the source that told it first
    if (s_call_in_progress && !prv_call_is_handsfree()) {
      phone_call_util_destroy_caller(event->caller);
      return true;
    }
    return false;
  }

  if (s_call_in_progress && prv_call_is_handsfree()) {
    // Once the call is in course, another one told is a call that waits
    if (event->type == PhoneEventType_Incoming && !s_handsfree_call_started && !s_outgoing) {
      prv_remember_answer(event);
      prv_show_caller_from_other_source(event->caller);
    } else if (event->source == s_answer_source &&
               (event->type == PhoneEventType_Disconnect ||
                ((event->type == PhoneEventType_Hide || event->type == PhoneEventType_End) &&
                 event->call_identifier == s_answer_id))) {
      prv_reset_answer();
    }
    phone_call_util_destroy_caller(event->caller);
    return true;
  }

  if (s_ring_timer != EVENTED_TIMER_INVALID_ID &&
      (event->source != s_call_source ||
       (event->type != PhoneEventType_Disconnect && event->type != PhoneEventType_Incoming &&
        event->call_identifier != s_call_identifier))) {
    phone_call_util_destroy_caller(event->caller);
    return true;
  }

  if (prv_is_holding()) {
    const bool same_call = (event->source == s_held_event.source) &&
                           ((event->type != PhoneEventType_Hide) ||
                            (event->call_identifier == s_held_event.call_identifier));
    if (same_call &&
        ((event->type == PhoneEventType_Hide) || (event->type == PhoneEventType_End) ||
         (event->type == PhoneEventType_Missed) || (event->type == PhoneEventType_Disconnect))) {
      prv_drop_held();
    }
  }

  if ((event->type == PhoneEventType_Incoming) && !s_call_in_progress &&
      bt_handsfree_is_connected() && !bt_handsfree_is_on_demand()) {
    prv_hold(event);
    return true;
  }

  return false;
}
#endif

static void prv_poll_phone_for_status(void *context) {
  pp_get_phone_state();
}

static void prv_timer_callback(struct pbl_work *work) {
  // Make sure we aren't overflowing / backing up the queue too much
  if (pbl_sys_work_num_free() > 10) {
    pbl_sys_work_call(prv_poll_phone_for_status, nullptr);
  }

  if (s_call_watchdog_active) {
    pbl_delayed_work_schedule_next(&s_call_watchdog, s_call_watchdog_period);
  }
}

static void prv_schedule_call_watchdog(int poll_interval_ms) {
  // The Android app currently crashes if it receives the get_state event. It currently doesn't
  // respond either so don't bother sending messages we don't need to. We also don't need to poll
  // iOS 9 since we can rely on ANCS to tell us when the phone stops ringing
  if (s_call_source == PhoneCallSource_ANCS_Legacy) {
    // Schedule/reschedule the watchdog
    s_call_watchdog_period = pbl_ms_to_ticks(poll_interval_ms);
    s_call_watchdog_active = true;
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_call_watchdog,
                                PBL_TICKS(s_call_watchdog_period));
    PBL_LOG_DBG("Phone call watchdog timer started");
    pp_get_phone_state_set_enabled(true);
  } else {
    PBL_LOG_DBG("Not starting phone call watchdog, this isn't iOS 8: %d", s_call_source);
  }
}

static void prv_cancel_call_watchdog(void) {
  s_call_watchdog_active = false;
  pbl_delayed_work_cancel(&s_call_watchdog);
  pp_get_phone_state_set_enabled(false);
}

static bool prv_should_show_ongoing_call_ui(void) {
  // We only want to show the ongoing call UI on Android, or with the call on hands-free
  return (s_call_source == PhoneCallSource_PP) || prv_call_is_handsfree();
}

// hangup != decline. Decline == reject incoming call, Hangup == stop in progress call
static bool prv_can_hangup(void) {
  // We can't hangup with iOS
  return !prv_call_is_ancs();
}

// Handles the common things when we hide an incoming call
static void prv_call_end_common(void) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  s_outgoing = false;
  prv_cancel_ring_timer();
  bt_handsfree_call_request(HandsfreeRequest_Release);
#endif
  s_call_in_progress = false;
  prv_cancel_call_watchdog();
  PBL_ANALYTICS_TIMER_STOP(phone_call_time_ms);
}

static void prv_handle_incoming_call(const PebblePhoneEvent *event) {
  // Only 1 call at a time is supported
  if (s_call_in_progress) {
    // An ANCS re-subscription mid-call makes iOS re-deliver the ongoing call under a new UID.
    // Track the new identifier, otherwise the eventual hide event is rejected as a mismatch
    // and the watch keeps ringing after the call was handled on the phone.
    if (prv_call_is_ancs() && (event->source == PhoneCallSource_ANCS)) {
      s_call_identifier = event->call_identifier;
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
      prv_remember_answer(event);
#endif
    }
    PBL_LOG_DBG("Ignoring incoming call. A call is already in progress");
    return;
  }

  // If we're not on iOS9+, we need to be connected to the mobile app since it tells us when
  // the phone has stopped ringing
  if (prv_source_needs_mobile_app(event->source) && !s_mobile_app_is_connected) {
    PBL_LOG_DBG("Ignoring incoming call. Mobile app is not connected. Call source: %d ",
                event->source);
    return;
  }

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  prv_stop_preview(false);
#endif
  s_call_in_progress = true;
  s_call_source = event->source;
  s_call_identifier = event->call_identifier;

  prv_schedule_call_watchdog(600);

  phone_ui_handle_incoming_call(event->caller, prv_should_show_ongoing_call_ui(), s_call_source);
  PBL_ANALYTICS_ADD(phone_call_incoming_count, 1);
  PBL_ANALYTICS_TIMER_START(phone_call_time_ms);

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  s_caller_from_other_source = false;
  s_handsfree_call_started = false;
  prv_reset_answer();
  if (!prv_call_is_handsfree()) {
    prv_remember_answer(event);
    prv_wake_for_ring(HandsfreeRequest_Incoming);
  } else if (prv_is_holding()) {
    // Another source told this call first, with who calls
    prv_remember_answer(&s_held_event);
    prv_show_caller_from_other_source(s_held_event.caller);
    prv_drop_held();
  }
#endif
}

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
static void prv_track_outgoing(PebblePhoneCaller *caller) {
  s_outgoing = true;
  s_call_in_progress = true;
  s_call_source = PhoneCallSource_Handsfree;
  s_caller_from_other_source = true;
  s_handsfree_call_started = false;
  PBL_ANALYTICS_TIMER_START(phone_call_time_ms);
  phone_ui_handle_outgoing_call(caller, true);
}

static void prv_dial(void *data) {
  PebblePhoneCaller *caller = data;
  if (s_call_in_progress || !atomic_load(&s_preparing)) {
    phone_call_util_destroy_caller(caller);
    return;
  }

  // Reserve the deadline before sending ATD. A busy peer may already have queued an
  // incoming event, so keep the original preview and its deadline until the dial succeeds.
  s_ring_timer =
      evented_timer_register(HANDSFREE_RING_TIMEOUT_MS, false, prv_ring_timeout, nullptr);
  const int ret = s_ring_timer != EVENTED_TIMER_INVALID_ID && caller && caller->number
                      ? bt_handsfree_dial(caller->number)
                      : -EINVAL;
  if (ret == -EBUSY) {
    prv_cancel_ring_timer();
  } else {
    prv_stop_preview(false);
    prv_track_outgoing(caller);
    if (ret != 0) {
      prv_handle_call_end(true);
    }
  }
  phone_call_util_destroy_caller(caller);
}

void phone_call_dial(PebblePhoneCaller *caller) {
  main_work_call(prv_dial, caller);
}
#endif

static void prv_handle_outgoing_call(PebblePhoneEvent *event) {
  if (s_call_in_progress) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
    if (s_outgoing && event->source == PhoneCallSource_Handsfree && !s_handsfree_call_started) {
      phone_ui_handle_dialing();
    }
#endif
    return;
  }

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  if (event->source == PhoneCallSource_ANCS && prv_wake_for_ring(HandsfreeRequest_Callback)) {
    // The missed notification can disappear immediately. Only HFP reports the new call.
    prv_track_outgoing(event->caller);
    return;
  }
#endif
  if (s_mobile_app_is_connected) {
    phone_ui_handle_outgoing_call(event->caller, false);
  }
}

static void prv_handle_missed_call(PebblePhoneEvent *event) {
  if (s_call_in_progress) {
    prv_call_end_common();
    phone_ui_handle_missed_call();
    PBL_ANALYTICS_ADD(phone_call_incoming_count, 1);
  } else {
    // PBL_LOG_DBG("Ignoring missed call. A call is not in progress");
  }
}

static void prv_handle_call_start(void) {
  if (s_call_in_progress) {
    if (prv_call_is_ancs()) {
      // We don't show an ongoing call UI on iOS, so from this service's point of view the call is
      // now complete.
      prv_call_end_common();
      phone_ui_handle_call_end(true /*call accepted*/, false /*disconnected*/);
    } else {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
      if (s_ring_timer != EVENTED_TIMER_INVALID_ID) {
        prv_cancel_ring_timer();
        if (!prv_call_is_handsfree()) {
          bt_handsfree_call_request(HandsfreeRequest_Release);
        }
      }
      s_handsfree_call_started = prv_call_is_handsfree();
#endif
      phone_ui_handle_call_start(prv_can_hangup());
    }
  } else {
    PBL_LOG_DBG("Ignoring start call. A call is not in progress");
  }
}

static void prv_handle_call_hide(PebblePhoneEvent *event) {
  if (!s_call_in_progress) {
    return;
  }

  // Make sure this wasn't caused due to an unrelated ANCS removal
  if (prv_call_is_ancs() && (s_call_identifier != event->call_identifier)) {
    PBL_LOG_DBG("Ignoring hide call. Call identifier %" PRIu32 " doesn't match %" PRIu32,
                s_call_identifier, event->call_identifier);
    return;
  }

  prv_call_end_common();
  phone_ui_handle_call_hide();
}

static void prv_handle_call_end(bool disconnected) {
  if (s_call_in_progress) {
    bool call_accepted = false;
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
    // A hands-free call that was in course ended, it was not declined
    call_accepted = prv_call_is_handsfree() && s_handsfree_call_started && !disconnected;
#endif
    prv_call_end_common();
    phone_ui_handle_call_end(call_accepted, disconnected);
  } else if (!disconnected) {
    PBL_LOG_DBG("Ignoring end call. A call is not in progress");
  }
}

static void prv_handle_caller_id(PebblePhoneEvent *event) {
  if (s_call_in_progress) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
    // A number does not replace what another source gave, which may be a name
    if (s_caller_from_other_source && (!event->caller || !event->caller->name)) {
      return;
    }
#endif
    phone_ui_handle_caller_id(event->caller);
  } else {
    PBL_LOG_DBG("Ignoring caller id. A call is not in progress");
  }
}

PBL_T_STATIC void prv_handle_phone_event(void *data) {
  PebblePhoneEvent event = *(const PebblePhoneEvent *)data;

  if (event.type == PhoneEventType_HeadsetAvailable) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
    if (s_call_in_progress && s_answer_source != PhoneCallSource_Handsfree &&
        event.call_identifier == s_ring_token && !s_handsfree_call_started && !s_outgoing) {
      s_headset_available = true;
    }
#endif
    return;
  }

  bool notify = alerts_should_notify_for_type(AlertPhoneCall);
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  // Quiet Time suppresses alerts, but the user still controls a call they placed.
  notify |= s_outgoing &&
            (event.source != PhoneCallSource_Handsfree || event.type != PhoneEventType_Incoming);
#endif
  if (!notify) {
    prv_handle_call_end(true /* disconnected */);
    phone_call_util_destroy_caller(event.caller);
    return;
  }

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  if (prv_handle_event_beside_handsfree(&event)) {
    return;
  }
#endif

  if (!(event.type == PhoneEventType_Incoming && s_call_watchdog_active)) {
    // Be careful not to spam the logs with the new iOS polling implementation
    PBL_LOG_DBG("PebblePhoneEvent: %d, Call in progress: %s, Connected: %s", event.type,
                s_call_in_progress ? "T" : "F", s_mobile_app_is_connected ? "T" : "F");
  }

  switch (event.type) {
    case PhoneEventType_Incoming:
      prv_handle_incoming_call(&event);
      break;
    case PhoneEventType_Outgoing:
      prv_handle_outgoing_call(&event);
      break;
    case PhoneEventType_Missed:
      prv_handle_missed_call(&event);
      break;
    case PhoneEventType_Ring:
      // Just ignore these. We can ring on our own.
      break;
    case PhoneEventType_Start:
      prv_handle_call_start();
      break;
    case PhoneEventType_End:
      prv_handle_call_end(false /* disconnected */);
      break;
    case PhoneEventType_CallerID:
      prv_handle_caller_id(&event);
      break;
    case PhoneEventType_Disconnect:
      prv_handle_call_end(true /* disconnected */);
      break;
    case PhoneEventType_Hide:
      prv_handle_call_hide(&event);
      break;
    case PhoneEventType_HeadsetAvailable:
    case PhoneEventType_Invalid:
      break;
  }

  phone_call_util_destroy_caller(event.caller);
}

PBL_T_STATIC void prv_handle_mobile_app_event(void *data, void *context) {
  const PebbleCommSessionEvent event = comm_session_event_unpack(data);
  if (!event.is_system) {
    return;
  }

  s_mobile_app_is_connected = event.is_open;
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  if (!event.is_open && s_answer_source == PhoneCallSource_PP) {
    prv_reset_answer();
  }
#endif
  if (!s_mobile_app_is_connected && prv_source_needs_mobile_app(s_call_source)) {
    prv_handle_call_end(true /* disconnected */);
  }
}

PBL_T_STATIC void prv_handle_ancs_disconnected_event(void *data, void *context) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  if (s_answer_source == PhoneCallSource_ANCS) {
    prv_reset_answer();
  }
#endif
  if (s_call_source == PhoneCallSource_ANCS) {
    prv_handle_call_end(true /* disconnected */);
  }
}

//!
//! Phone Call API
//!
void phone_call_service_put_event(const PebblePhoneEvent *event) {
  main_work_call_copy(prv_handle_phone_event, event, sizeof(*event));
}

void phone_call_service_init() {
  static struct pbl_wire_subscriber mobile_app_subscriber = {
    .chan = &comm_session_chan,
    .fn = prv_handle_mobile_app_event,
  };
  pbl_wire_subscribe(&mobile_app_subscriber);

  static struct pbl_wire_subscriber ancs_disconnected_subscriber = {
    .chan = &ancs_disconnected_chan,
    .fn = prv_handle_ancs_disconnected_event,
  };
  pbl_wire_subscribe(&ancs_disconnected_subscriber);

  s_mobile_app_is_connected = (pbl_pp_session_get_system() != nullptr);
}

bool phone_call_has_audio_control(void) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  return s_call_in_progress && prv_call_is_handsfree() && s_handsfree_call_started;
#else
  return false;
#endif
}

bool phone_call_answer(void) {
  PBL_LOG_DBG("Call accepted");

  if (prv_call_is_ancs()) {
    ancs_perform_action(s_call_identifier, PBL_BT_ANCS_ACTION_POSITIVE);

    // We don't show an ongoing call UI on iOS, so from this service's point of view the call is
    // now complete.
    prv_call_end_common();
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  } else if (prv_call_is_handsfree()) {
    // Answering over HFP explicitly requests watch audio, including a delayed retry.
    if (s_headset_available && s_answer_source == PhoneCallSource_ANCS) {
      ancs_perform_action(s_answer_id, PBL_BT_ANCS_ACTION_POSITIVE);
    } else if (s_headset_available && s_answer_source == PhoneCallSource_PP &&
               s_mobile_app_is_connected) {
      pp_answer_call(s_answer_id);
    } else {
      (void)bt_handsfree_answer();
    }
#endif
  } else {
    pp_answer_call(s_call_identifier);
  }
  return prv_should_show_ongoing_call_ui();
}

void phone_call_decline(void) {
  PBL_LOG_DBG("Call declined");

  if (prv_call_is_ancs()) {
    ancs_perform_action(s_call_identifier, PBL_BT_ANCS_ACTION_NEGATIVE);
    ancs_phone_call_temporarily_block_missed_calls();
    prv_cancel_call_watchdog();
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  } else if (prv_call_is_handsfree()) {
    (void)bt_handsfree_hangup();
    // iOS notifies a call declined here as a missed one
    ancs_phone_call_temporarily_block_missed_calls();
#endif
  } else {
    pp_decline_call(s_call_identifier);
  }

  if (s_call_in_progress) {
    prv_call_end_common();
  }
}
