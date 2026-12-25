/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/services/phone_call_util.h>

/**
 * @defgroup services_phone_call Phone calls
 * @ingroup services
 * @brief Incoming call handling.
 *
 * Calls are reported over ANCS on iOS and over the Pebble Protocol phone endpoint otherwise
 * (see @ref services_phone_pp). With hands-free calls (@ref services_bluetooth_handsfree), a
 * phone whose hands-free service is connected reports them there instead, and the other sources
 * only add who calls. The sources put what they are told with phone_call_service_put_event(), and
 * the service drives the phone call UI and routes answer and decline actions to the right
 * transport.
 * @{
 */

/** @brief What a source tells of a call. */
typedef enum PhoneEventType {
  PhoneEventType_Invalid = 0,
  PhoneEventType_Incoming,
  PhoneEventType_Outgoing,
  PhoneEventType_Missed,
  PhoneEventType_Ring,
  PhoneEventType_Start,
  PhoneEventType_End,
  PhoneEventType_CallerID,
  PhoneEventType_Disconnect,
  PhoneEventType_Hide,
  PhoneEventType_HeadsetAvailable,
} PhoneEventType;

/** @brief Where a call is told from. */
typedef enum PhoneCallSource {
  PhoneCallSource_PP,
  PhoneCallSource_ANCS_Legacy,
  PhoneCallSource_ANCS,
  PhoneCallSource_Handsfree,
} PhoneCallSource;

/** @brief Something a source tells of a call. */
typedef struct PebblePhoneEvent {
  /** What happened. */
  PhoneEventType type;
  /** Source. */
  PhoneCallSource source;
  /** Cookie with the Pebble Protocol, notification UID with ANCS, or headset query token. */
  uint32_t call_identifier;
  /** Who calls, or NULL; the service takes it and destroys it. */
  PebblePhoneCaller *caller;
} PebblePhoneEvent;

/**
 * @brief Tell the service something of a call, from any task.
 *
 * The service handles it on Main, in order with the others.
 *
 * @param event Event, copied; its caller is the service's from now on.
 */
void phone_call_service_put_event(const PebblePhoneEvent *event);

/** @brief Initialize the service and subscribe to the events it handles. */
void phone_call_service_init(void);

/**
 * @brief Answer the current incoming call.
 *
 * On iOS the call is considered over for the watch once answered, as no ongoing call UI is
 * shown. Hands-free answers use watch audio unless the app reports another headset.
 * @return Whether the UI should stay open for the ongoing call.
 */
bool phone_call_answer(void);

/** Whether HFP owns the active call and can transfer its audio. */
bool phone_call_has_audio_control(void);

/** @brief Decline or hang up the current call. */
void phone_call_decline(void);

/** Start or cancel the Call app's bounded connection preview. */
void phone_call_prepare_dial(bool prepare);

/** Whether the confirmation window still owns the connection preview. */
bool phone_call_is_preparing_dial(void);

/** Whether the user can confirm the number now. */
bool phone_call_dial_ready(void);

/** Dial once if the preview is still ready. Takes ownership of caller. */
void phone_call_dial(PebblePhoneCaller *caller);

/** @} */
