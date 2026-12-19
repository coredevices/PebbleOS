/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/recognizer.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>

typedef struct TapRecognizerData TapRecognizerData;

//! @addtogroup UI
//! @{
//!   @addtogroup Recognizer
//!   @{

//! Bytes of pointer-aligned storage required to hold a static (by-value) tap recognizer plus its
//! implementation data. Use to declare embedded storage; a build-time assert in tap.c keeps it in
//! sync with the real data size.
#define TAP_RECOGNIZER_STATIC_SIZE (RECOGNIZER_INSTANCE_SIZE + 40)

//! Initialize a default single-tap recognizer into caller-provided storage without heap allocation.
//! @param storage storage of at least \ref TAP_RECOGNIZER_STATIC_SIZE bytes, pointer-aligned
//! @param event_cb event callback
//! @param user_data user data associated with recognizer
//! @return recognizer reference (equal to \a storage), or NULL if \a event_cb is NULL
Recognizer *tap_recognizer_init_static(void *storage, RecognizerEventCb event_cb, void *user_data);

//!   @} // end addtogroup Recognizer
//! @} // end addtogroup UI
