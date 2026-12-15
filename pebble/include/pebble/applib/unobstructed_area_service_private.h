/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/applib/unobstructed_area_service.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/animation/animation.h>

//! @internal
typedef enum UnobstructedAreaEventType {
  UnobstructedAreaEventType_WillChange,
  UnobstructedAreaEventType_Change,
  UnobstructedAreaEventType_DidChange,
} UnobstructedAreaEventType;

//! @internal
typedef struct UnobstructedAreaEvent {
  int16_t current_y;
  int16_t final_y;
  AnimationProgress progress;
  UnobstructedAreaEventType type;
} UnobstructedAreaEvent;

//! @internal
//! Notified on each unobstructed area event, with its sequence number as the datum. Subscribers
//! read the event with sys_unobstructed_area_get_event().
PBL_WIRE_CHANNEL_DECLARE(unobstructed_area_chan);

//! @internal
//! Reads a recent unobstructed area event.
//! @param seq Sequence number of the event, from the notification
//! @param event Where to write the event
//! @return false if the event is too old to be kept
bool sys_unobstructed_area_get_event(uint32_t seq, UnobstructedAreaEvent *event);

//! @internal
//! Reads a recent unobstructed area event.
//! @param seq Sequence number of the event, from the notification
//! @param event Where to write the event
//! @return false if the event is too old to be kept
bool unobstructed_area_service_get_event(uint32_t seq, UnobstructedAreaEvent *event);

//! @internal
typedef struct UnobstructedAreaState {
  struct pbl_wire_subscriber subscriber;
  UnobstructedAreaHandlers handlers;
  GRect area;
  void *context;
  bool is_subscribed;
  bool has_requested_area;
  bool is_changing;
} UnobstructedAreaState;

//! @internal
//! Initializes the unobstructed area state
//! @param state Unobstructed area state belonging to the consuming task
//! @param current_y The current obstruction y to initialize the unobstructed area with
void unobstructed_area_service_init(UnobstructedAreaState *state, int16_t current_y);

//! @internal
//! Deinitializes the unobstructed area state
//! @param state Unobstructed area state belonging to the consuming task
void unobstructed_area_service_deinit(UnobstructedAreaState *state);

//! @internal
//! Returns the last unobstructed area
//! @param state Unobstructed area state belonging to the consuming task
//! @param area The GRect to write the unobstructed area to
void unobstructed_area_service_get_area(UnobstructedAreaState *state, GRect *area);

//! @internal
//! Returns whether the app subscribed to unobstructed area changes.
//! @param state Unobstructed area state belonging to the consuming task
bool unobstructed_area_service_is_subscribed(UnobstructedAreaState *state);

//! @internal
//! Returns whether the app has queried the unobstructed area.
//! @param state Unobstructed area state belonging to the consuming task
bool unobstructed_area_service_has_requested_area(UnobstructedAreaState *state);

//! @internal
//! Subscribe to be notified when the app's unobstructed area changes.
//! @param state Unobstructed area state belonging to the consuming task
//! @param handlers The handlers that should be called when the unobstructed area changes.
//! @param context A user-provided context that will be passed to the callback handlers.
void unobstructed_area_service_subscribe(UnobstructedAreaState *state,
                                         const UnobstructedAreaHandlers *handlers, void *context);

//! @internal
//! @param state Unobstructed area state belonging to the consuming task
//! Unsubscribe from notifications about changes to the app's unobstructed area.
void unobstructed_area_service_unsubscribe(UnobstructedAreaState *state);
