/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/recognizer.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>

//! @addtogroup UI
//! @{
//!   @addtogroup Recognizer
//!   @{

typedef struct PanRecognizerData PanRecognizerData;

//! Bytes of pointer-aligned storage required to hold a static (by-value) pan recognizer plus its
//! implementation data. A build-time assert in pan.c keeps it in sync with the real data size.
#define PAN_RECOGNIZER_STATIC_SIZE (RECOGNIZER_INSTANCE_SIZE + 112)

//! Initialize a pan recognizer locked to \a axis into caller-provided storage without heap
//! allocation.
//! @param storage storage of at least \ref PAN_RECOGNIZER_STATIC_SIZE bytes, pointer-aligned
//! @param event_cb event callback
//! @param user_data user data associated with recognizer
//! @param axis axis to which the pan is locked
//! @return recognizer reference (equal to \a storage), or NULL if \a event_cb is NULL
Recognizer *pan_recognizer_init_static(void *storage, RecognizerEventCb event_cb, void *user_data,
                                       PanAxis axis);

//!   @} // end addtogroup Recognizer
//! @} // end addtogroup UI
