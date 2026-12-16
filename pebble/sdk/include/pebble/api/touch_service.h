/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup EventService
//! @{

//! @addtogroup TouchService
//! @{

/** @brief Touch event type */
typedef enum TouchEventType {
  /** A finger touched the screen. */
  TouchEvent_Touchdown,
  /** The finger left the screen. */
  TouchEvent_Liftoff,
  /** The finger moved while touching the screen. */
  TouchEvent_PositionUpdate,
} TouchEventType;

/** @brief Touch event data. */
typedef struct TouchEvent {
  /** Event type. */
  TouchEventType type : 8;
  /**
   * true when the touch must not drive navigation: the interaction session
   * was inactive at Touchdown (unarmed contact on the idle watchface).
   * Latched on Touchdown and carried across the whole gesture.
   */
  bool non_navigational;
  /** Horizontal position, in screen pixels. */
  int16_t x;
  /** Vertical position, in screen pixels. */
  int16_t y;
} TouchEvent;

//! Callback for touch events.
//! @param event The touch event data
//! @param context User-provided context
typedef void (*TouchServiceHandler)(const TouchEvent *event, void *context);

//! Subscribe to touch events. The touch sensor is enabled while subscribed.
//! @param handler Callback invoked for each touch event
//! @param context User context passed to the callback
void touch_service_subscribe(TouchServiceHandler handler, void *context);

//! Unsubscribe from touch events. The touch sensor is disabled if no other subscribers remain.
void touch_service_unsubscribe(void);

//! @return true if touch input is currently being delivered to the calling app.
//! Returns false on platforms without a touchscreen, when touch has been
//! disabled system-wide, and in watchfaces and background workers, which never
//! receive touch. Apps can poll this (for example on window appear) to avoid
//! looking broken when touch is unavailable.
bool touch_service_is_enabled(void);

//! Opt this app into (or out of) touch navigation: the system gesture bridge that maps
//! swipes/taps on a MenuLayer/ScrollLayer to button presses. Third-party apps are opt-out by
//! default and receive no touch navigation even when the user has enabled it system-wide; call
//! this with \a enable true to participate. Takes effect immediately when touch navigation is
//! enabled system-wide, otherwise once the user enables it.
//! @param enable true to participate in touch navigation, false to stop participating.
void app_touch_navigation_enable(bool enable);

//! @} // group TouchService

//! @} // group EventService

//! @} // group Foundation
