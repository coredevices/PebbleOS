/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/recognizer.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>

//! @addtogroup UI
//! @{
//!   @addtogroup Recognizer
//!   @{

typedef struct SwipeRecognizerData SwipeRecognizerData;

//! Minimum travel (component-wise, on the major axis) from the touchdown point for a path to count
//! as a swipe. A shorter flick is treated as a tap or noise. Value from the reference PT2 touch-nav
//! gesture spec. Exposed so synthetic gesture generators size their paths from the same number the
//! recognizer enforces.
#define SWIPE_MIN_LENGTH_PX (30)

//! Maximum touchdown-to-liftoff duration for a swipe; a slower drag is a pan, not a flick. Value
//! from the reference PT2 touch-nav gesture spec. Exposed alongside the minimum length so a
//! synthetic generator cannot produce a path this recognizer is bound to reject.
#define SWIPE_MAX_DURATION_MS (300)

//! Bytes of pointer-aligned storage required to hold a static (by-value) swipe recognizer plus its
//! implementation data. A build-time assert in swipe.c keeps it in sync with the real data size.
#define SWIPE_RECOGNIZER_STATIC_SIZE (RECOGNIZER_INSTANCE_SIZE + 112)

//! Initialize a swipe recognizer accepting \a direction_mask into caller-provided storage without
//! heap allocation.
//! @param storage storage of at least \ref SWIPE_RECOGNIZER_STATIC_SIZE bytes, pointer-aligned
//! @param event_cb event callback
//! @param user_data user data associated with recognizer
//! @param direction_mask bitwise-OR of the \ref SwipeDirection values to accept
//! @return recognizer reference (equal to \a storage), or NULL if \a event_cb is NULL
Recognizer *swipe_recognizer_init_static(void *storage, RecognizerEventCb event_cb, void *user_data,
                                         uint8_t direction_mask);

//!   @} // end addtogroup Recognizer
//! @} // end addtogroup UI
