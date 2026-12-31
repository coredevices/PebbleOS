/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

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
//! - The phone tells the call before who calls, so it is only shown once the name is known, or
//!   with the number, if any, after a while.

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
#define HANDSFREE_WAIT_MS 1500
// How long the name of who calls over hands-free has to be told
#define NAME_WAIT_MS 2000

// The incoming call not shown yet: one of another source that waits for hands-free to tell it too,
// or one of hands-free that waits for the name of who calls
static PebblePhoneEvent s_held_event;
static EventedTimerID s_held_timer = EVENTED_TIMER_INVALID_ID;
// Another source gave who calls, which hands-free only replaces with a name
static bool s_caller_from_other_source;
// The hands-free call was answered, on the watch or on the phone
static bool s_handsfree_call_started;

static void prv_handle_incoming_call(const PebblePhoneEvent *event);

static bool prv_is_holding(void) {
  return s_held_timer != EVENTED_TIMER_INVALID_ID;
}

static bool prv_is_holding_handsfree(void) {
  return prv_is_holding() && (s_held_event.source == PhoneCallSource_Handsfree);
}

static bool prv_caller_is_known(const PebblePhoneCaller *caller) {
  return caller && !caller->unknown;
}

static bool prv_caller_has_name(const PebblePhoneCaller *caller) {
  return prv_caller_is_known(caller) && caller->name;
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

static void prv_show_held(void) {
  evented_timer_cancel(s_held_timer);
  s_held_timer = EVENTED_TIMER_INVALID_ID;
  prv_handle_incoming_call(&s_held_event);
  phone_call_util_destroy_caller(s_held_event.caller);
  s_held_event.caller = nullptr;
}

// Hands-free did not tell the call, which is the one of its source alone, or nobody told the name
static void prv_held_timeout(void *data) {
  s_held_timer = EVENTED_TIMER_INVALID_ID;
  prv_show_held();
}

static void prv_hold(const PebblePhoneEvent *event, uint32_t wait_ms) {
  prv_drop_held();
  s_held_event = *event;
  s_held_timer = evented_timer_register(wait_ms, false /* repeating */, prv_held_timeout, nullptr);
}

static void prv_set_held_caller(PebblePhoneCaller *caller) {
  phone_call_util_destroy_caller(s_held_event.caller);
  s_held_event.caller = caller;
}

//! Shows the held hands-free call, with who calls as another source told.
static void prv_show_held_from_other_source(PebblePhoneCaller *caller) {
  prv_set_held_caller(caller);
  prv_show_held();
  s_caller_from_other_source = true;
}

static void prv_handle_handsfree_incoming(const PebblePhoneEvent *event) {
  // Another source may have told this call first, with who calls
  PebblePhoneCaller *other = nullptr;

  if (prv_is_holding() && prv_caller_is_known(s_held_event.caller)) {
    other = s_held_event.caller;
    s_held_event.caller = nullptr;
  }

  prv_hold(event, NAME_WAIT_MS);
  if (other) {
    prv_show_held_from_other_source(other);
  } else if (prv_caller_has_name(event->caller)) {
    prv_show_held();
  }
}

//! Sorts out what comes while a hands-free call waits for the name of who calls.
//! @return true if the event is dealt with, and its caller with it
static bool prv_handle_event_while_waiting_for_name(const PebblePhoneEvent *event) {
  if (event->source != PhoneCallSource_Handsfree) {
    // These tell the name, or the number if there is none
    if ((event->type == PhoneEventType_Incoming) && prv_caller_is_known(event->caller)) {
      prv_show_held_from_other_source(event->caller);
    } else {
      phone_call_util_destroy_caller(event->caller);
    }
    return true;
  }

  switch (event->type) {
    case PhoneEventType_CallerID:
      if (!prv_caller_is_known(event->caller)) {
        phone_call_util_destroy_caller(event->caller);
        return true;
      }
      prv_set_held_caller(event->caller);
      if (prv_caller_has_name(event->caller)) {
        prv_show_held();
      }
      return true;
    case PhoneEventType_Start:
      // Answered on the phone
      prv_show_held();
      return false;
    case PhoneEventType_End:
    case PhoneEventType_Disconnect:
    case PhoneEventType_Hide:
      prv_drop_held();
      return true;
    default:
      return false;
  }
}

//! Sorts out what the other sources tell while hands-free is connected.
//! @return true if the event is dealt with, and its caller with it
static bool prv_handle_event_beside_handsfree(const PebblePhoneEvent *event) {
  if (prv_is_holding_handsfree()) {
    return prv_handle_event_while_waiting_for_name(event);
  }

  if (event->source == PhoneCallSource_Handsfree) {
    // The call in progress stays with the source that told it first
    if (s_call_in_progress && !prv_call_is_handsfree()) {
      phone_call_util_destroy_caller(event->caller);
      return true;
    }
    if ((event->type == PhoneEventType_Incoming) && !s_call_in_progress) {
      prv_handle_handsfree_incoming(event);
      return true;
    }
    return false;
  }

  if (s_call_in_progress && prv_call_is_handsfree()) {
    // Once the call is in course, another one told is a call that waits
    if (event->type == PhoneEventType_Incoming && !s_handsfree_call_started &&
        prv_caller_is_known(event->caller)) {
      s_caller_from_other_source = true;
      phone_ui_handle_caller_id(event->caller);
    }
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
      bt_handsfree_is_connected()) {
    prv_hold(event, HANDSFREE_WAIT_MS);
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
#endif
}

static void prv_handle_outgoing_call(PebblePhoneEvent *event) {
  // Only 1 call at a time is supported
  if (!s_call_in_progress && s_mobile_app_is_connected) {
    phone_ui_handle_outgoing_call(event->caller);
  } else {
    // PBL_LOG_DBG("Ignoring outgoing call. A call is already in progress: %d, "
    //     "the mobile app is connected: %d", s_call_in_progress, s_mobile_app_is_connected);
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
    if (!prv_caller_is_known(event->caller) ||
        (s_caller_from_other_source && !event->caller->name)) {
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

  if (!alerts_should_notify_for_type(AlertPhoneCall)) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
    prv_drop_held();
#endif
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
  if (!s_mobile_app_is_connected && prv_source_needs_mobile_app(s_call_source)) {
    prv_handle_call_end(true /* disconnected */);
  }
}

PBL_T_STATIC void prv_handle_ancs_disconnected_event(void *data, void *context) {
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

void phone_call_answer(void) {
  PBL_LOG_DBG("Call accepted");

  if (prv_call_is_ancs()) {
    ancs_perform_action(s_call_identifier, PBL_BT_ANCS_ACTION_POSITIVE);

    // We don't show an ongoing call UI on iOS, so from this service's point of view the call is
    // now complete.
    prv_call_end_common();
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  } else if (prv_call_is_handsfree()) {
    (void)bt_handsfree_answer();
#endif
  } else {
    pp_answer_call(s_call_identifier);
  }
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
    s_call_in_progress = false;
    PBL_ANALYTICS_TIMER_STOP(phone_call_time_ms);
  }
}
