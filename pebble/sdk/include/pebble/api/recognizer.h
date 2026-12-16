/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pebble/api/graphics_types.h>

//! @addtogroup UI
//! @{

//! @addtogroup Recognizer Gesture Recognizers
//! \brief Low-level touch-gesture recognizers for building fully custom touch
//! interactions on touch-capable hardware.
//!
//! A recognizer watches the raw touch stream for one gesture — a tap, a pan
//! (single-axis drag) or a swipe — and calls a \ref RecognizerEventCb as the
//! gesture progresses. Create one with a per-gesture constructor
//! (\ref tap_recognizer_create, \ref pan_recognizer_create,
//! \ref swipe_recognizer_create), attach it to a \ref Window, and read the
//! current gesture data from the event callback. Recognizers are the building
//! block for a custom scroll or drag.
//!
//! For an ordinary scrollable list you do not need recognizers at all: on touch
//! hardware \ref MenuLayer already scrolls by touch. Reach for recognizers to
//! build an interaction the built-in list does not give you — a custom menu, a
//! drag, or acting on a raw tap or swipe. Note that a bare \ref ScrollLayer does
//! not scroll by touch on its own; you drive it with a pan recognizer, as below.
//!
//! <h3>Usage example: scrolling a custom menu</h3>
//! A \ref ScrollLayer holds your own content but does not scroll by touch by
//! itself. Attach a vertical pan recognizer to the window and feed its delta into
//! \ref scroll_layer_set_content_offset() to scroll the content by finger:
//! \code{.c}
//! static ScrollLayer *s_scroll;
//! static int16_t s_base;  // content offset committed on Complete
//!
//! static void pan_handler(const Recognizer *recognizer, RecognizerEvent event) {
//!   switch (event) {
//!     case RecognizerEvent_Updated: {
//!       // delta_since_start is (0, 0) at Start, so the content does not jump.
//!       GPoint d = pan_recognizer_get_delta_since_start(recognizer);
//!       scroll_layer_set_content_offset(s_scroll, GPoint(0, s_base + d.y), false);
//!       break;
//!     }
//!     case RecognizerEvent_Completed:
//!       s_base = scroll_layer_get_content_offset(s_scroll).y;  // commit
//!       break;
//!     case RecognizerEvent_Cancelled:
//!       scroll_layer_set_content_offset(s_scroll, GPoint(0, s_base), true);  // roll back
//!       break;
//!     default:
//!       break;
//!   }
//! }
//!
//! static void window_load(Window *window) {
//!   Layer *root = window_get_root_layer(window);
//!   s_scroll = scroll_layer_create(layer_get_bounds(root));
//!   scroll_layer_set_content_size(s_scroll, GSize(layer_get_bounds(root).size.w,
//!                                                 total_content_height));
//!   // Add your custom row layers as children of s_scroll here.
//!   layer_add_child(root, scroll_layer_get_layer(s_scroll));
//!
//!   // The window owns the recognizer and destroys it when the window unloads.
//!   Recognizer *pan = pan_recognizer_create(pan_handler, NULL, PanAxis_Vertical);
//!   window_attach_recognizer(window, pan);
//! }
//! \endcode
//! While the global system recognizer set is live, attaching alone is not enough:
//! a window opts out of it with window_set_touch_bridge_disabled() (added by the
//! touch-bridge change) so its own recognizers receive the touch stream.
//! @{

struct Recognizer;
typedef struct Recognizer Recognizer;

typedef enum RecognizerEventType {
  RecognizerEvent_Started,
  RecognizerEvent_Updated,
  RecognizerEvent_Completed,
  RecognizerEvent_Cancelled,
} RecognizerEvent;

//! User event callback. When a recognizer changes state to any state other than the failed state
//! the user callback of this type will be called.
//! @param recognizer recognizer affected by the event
//! @param event_type event that occurred
typedef void (*RecognizerEventCb)(const Recognizer *recognizer, RecognizerEvent event_type);

//! This function is called to determine whether \a recognizer should be evaluated simultaneously
//! with \a simultaneous_with
//! @param recognizer recognizer to be tested
//! @param simultaneous_with recognizer with which \a recognizer would be evaluated simultaneously
//! should this test pass
//! @return true if recognizers should be evaluated simultaneously
typedef bool (*RecognizerSimultaneousWithCb)(const Recognizer *recognizer,
                                             const Recognizer *simultaneous_with);

//! Axis to which a pan recognizer is locked. A pan is only recognized when the
//! finger moves unambiguously along this axis.
typedef enum PanAxis {
  PanAxis_Horizontal,
  PanAxis_Vertical,
} PanAxis;

//! Swipe direction, also used as a bitmask when configuring which directions a swipe recognizer
//! accepts. Screen coordinates grow downward, so a positive y delta is a downward swipe.
typedef enum SwipeDirection {
  SwipeDirection_None = 0,
  SwipeDirection_Up = 1 << 0,
  SwipeDirection_Down = 1 << 1,
  SwipeDirection_Left = 1 << 2,
  SwipeDirection_Right = 1 << 3,
} SwipeDirection;

//! Create a tap recognizer. The default recognizer recognizes a single tap from a single finger
//! @param event_cb event callback
//! @param user_data user data associated with recognizer
//! @return recognizer reference
Recognizer *tap_recognizer_create(RecognizerEventCb event_cb, void *user_data);

//! Create a pan recognizer locked to a single axis. The recognizer stays in the
//! Possible state until the finger moves unambiguously along \a axis and crosses
//! the start threshold, at which point it Starts. It Fails if the finger instead
//! moves unambiguously along the foreign axis.
//! @param event_cb event callback
//! @param user_data user data associated with recognizer
//! @param axis axis to which the pan is locked
//! @return recognizer reference
Recognizer *pan_recognizer_create(RecognizerEventCb event_cb, void *user_data, PanAxis axis);

//! Create a swipe recognizer that accepts the directions set in \a direction_mask. The recognizer
//! stays Possible while tracking the path and Completes on liftoff if the path is a fast, straight,
//! long-enough flick whose direction is in the mask; otherwise it Fails.
//! @param event_cb event callback
//! @param user_data user data associated with recognizer
//! @param direction_mask bitwise-OR of the \ref SwipeDirection values to accept
//! @return recognizer reference
Recognizer *swipe_recognizer_create(RecognizerEventCb event_cb, void *user_data,
                                    uint8_t direction_mask);

//! Get the coordinate of the recognized tap. The coordinate is taken from the last position update,
//! not the liftoff. Valid once the recognizer has completed.
//! @param recognizer recognizer from which to get the tap coordinate
//! @return tap coordinate
GPoint tap_recognizer_get_tap_point(const Recognizer *recognizer);

//! Get the total movement of the pan since the touchdown point. Component-wise.
//! @param recognizer recognizer from which to get the delta
//! @return total delta from touchdown
GPoint pan_recognizer_get_total_delta(const Recognizer *recognizer);

//! Get the movement of the pan since it Started (i.e. since the start threshold was crossed). This
//! is exactly (0, 0) at the instant the recognizer transitions to Started, so live scroll that
//! consumes this value does not jump at gesture start. Component-wise.
//! @param recognizer recognizer from which to get the delta
//! @return delta since the pan started
GPoint pan_recognizer_get_delta_since_start(const Recognizer *recognizer);

//! Get the movement of the pan since the previous position update. Component-wise.
//! @param recognizer recognizer from which to get the delta
//! @return delta since the previous event
GPoint pan_recognizer_get_delta_since_prev(const Recognizer *recognizer);

//! Get the current velocity of the pan, in pixels per second, component-wise. Computed over the
//! most-recent events within a short time window (see PAN_VELOCITY_WINDOW_MS). Zero when the
//! elapsed time across the sampled events is zero.
//! @param recognizer recognizer from which to get the velocity
//! @return velocity in px/s
GPoint pan_recognizer_get_velocity(const Recognizer *recognizer);

//! Get the recognized swipe direction. Valid once the recognizer has Completed; otherwise
//! \ref SwipeDirection_None.
//! @param recognizer recognizer from which to get the direction
//! @return recognized swipe direction
SwipeDirection swipe_recognizer_get_direction(const Recognizer *recognizer);

//! Get the velocity of the swipe, in pixels per second, component-wise. Computed over the
//! most-recent events within a short time window. Zero when the elapsed time is zero.
//! @param recognizer recognizer from which to get the velocity
//! @return velocity in px/s
GPoint swipe_recognizer_get_velocity(const Recognizer *recognizer);

//! Destroy an un-owned recognizer. If a recognizer is not owned, this will destroy the recognizer
//! freeing it's data and calling the destructor (see \ref recognizer_set_on_destroy), if set. If it
//! is owned, this will do nothing.
//! @param recognizer \ref Recognizer to destroy
void recognizer_destroy(Recognizer *recognizer);

//! Specify a callback to determine whether a recognizer should be evaluated simultaneously with
//! another recognizer
//! @param recognizer recognizer to modify
//! @param simultaneous_with_cb callback that determines whether this recognizer will be evaluated
//! simultaneous with another recognizer
void recognizer_set_simultaneous_with(Recognizer *recognizer,
                                      RecognizerSimultaneousWithCb simultaneous_with_cb);

//! Tell a recognizer to only evaluate after the another recognizer fails
//! @param recognizer recognizer to modify
//! @param fail_after recognizer after which the modified gesture will be evaluated
void recognizer_set_fail_after(Recognizer *recognizer, Recognizer *fail_after);

//! @} // group Recognizer

//! @} // group UI
