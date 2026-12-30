/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * @defgroup services_bluetooth_handsfree Hands-free calls
 * @ingroup services_bluetooth
 * @brief The calls of the phone over Bluetooth Classic, with their audio on the device.
 *
 * The phone gets its Classic link key from the pairing over Low Energy, and connects its
 * hands-free service by itself. Its calls are then told to the phone call service
 * (@ref services_phone_call) from the @c PhoneCallSource_Handsfree source, which it prefers to
 * the other sources.
 *
 * The audio of a call is only taken for calls answered or returned here: the audio of any other
 * call is given back to the phone.
 *
 * The phone can only connect while the calls are turned on, which they are not by default: the
 * device does not listen over Classic otherwise.
 * @{
 */

/** @brief Initialize the service, once the Bluetooth stack is initialized and before it starts. */
void bt_handsfree_init(void);

/** @brief Whether Classic waits for a call notification before connecting. */
bool bt_handsfree_is_on_demand(void);

typedef enum {
  HandsfreeRequest_Release,
  HandsfreeRequest_Incoming,
  HandsfreeRequest_Callback,
} HandsfreeRequest;

/**
 * @brief Request or release the on-demand Classic link.
 * @return Whether the request is outstanding, independent of link readiness.
 */
bool bt_handsfree_call_request(HandsfreeRequest request);

/**
 * @brief Apply the configured Classic connection policy. Call it each time the
 *        Bluetooth stack has started.
 */
void bt_handsfree_handle_start(void);

/** @brief End the connections over Classic. Call it before the Bluetooth stack stops. */
void bt_handsfree_handle_stop(void);

/**
 * @brief Remove what is kept of a phone whose bond was deleted, and disconnect from it.
 *
 * @param addr Identity address of the phone, 6 bytes, the least significant first.
 */
void bt_handsfree_handle_bond_deleted(const uint8_t *addr);

/**
 * @brief Tell whether the calls are turned on.
 *
 * @return True if the phone can connect over Classic while the Bluetooth stack runs.
 */
bool bt_handsfree_is_enabled(void);

/**
 * @brief Turn the calls on or off, which is kept across resets.
 *
 * Turned off, the phone is disconnected over Classic, and cannot connect.
 *
 * @param enabled Whether the phone can connect over Classic.
 */
void bt_handsfree_set_enabled(bool enabled);

/**
 * @brief Tell whether the hands-free service of the phone is connected.
 *
 * @return True if the calls of the phone are told by this service.
 */
bool bt_handsfree_is_connected(void);

/**
 * @brief Answer the incoming call, and take its audio.
 *
 * @return 0 if the phone was told, or a negative errno.
 */
int bt_handsfree_answer(void);

/** Whether the watch is carrying call audio. */
bool bt_handsfree_has_audio(void);

/** Transfer audio of the active call to or from the watch. */
int bt_handsfree_set_audio(bool watch);

/**
 * @brief Reject the incoming call, or end the one in course.
 *
 * @return 0 if the phone was told, or a negative errno.
 */
int bt_handsfree_hangup(void);

/** Whether the active phone can accept a dial command now. */
bool bt_handsfree_can_dial(void);

/** Place a call on an idle hands-free phone and request its audio. */
int bt_handsfree_dial(const char *number);

/** @} */
