/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pebble/api/graphics_types.h>
#include <pebble/api/layer.h>

//! @addtogroup UI
//! @{

//! @addtogroup Microphone
//! @{

//! Result of \ref mic_stream_to_phone_start.
typedef enum MicStreamStartResult {
  //! The stream was requested; `started` is called once the phone accepts it
  MicStreamStartOk = 0,
  //! The microphone is in use (by this app or the system)
  MicStreamStartErrBusy,
  //! The app is not in the foreground
  MicStreamStartErrNotForeground,
  //! Invalid arguments
  MicStreamStartErrInvalidArgs,
  //! Not enough memory to start the stream
  MicStreamStartErrNoMemory,
  //! Watchfaces can never stream
  MicStreamStartErrWatchface,
  //! This watch has no microphone
  MicStreamStartErrUnavailable,
} MicStreamStartResult;

//! Why the stream ended.
typedef enum MicStreamStopReason {
  //! The app stopped the stream
  MicStreamStopReasonStopped = 0,
  //! The app lost focus, e.g. a notification appeared
  MicStreamStopReasonFocusLost,
  //! The system took the microphone, e.g. for dictation
  MicStreamStopReasonInterrupted,
  //! The phone refused, stopped or lost the stream
  MicStreamStopReasonPhone,
  //! An unexpected error
  MicStreamStopReasonError,
} MicStreamStopReason;

//! Handler called once the phone has accepted the stream and audio is flowing.
typedef void (*MicStreamStartedHandler)(void *context);

//! Handler called when the stream ends for a reason other than the app stopping it. The stream
//! is gone by the time it is called.
typedef void (*MicStreamStoppedHandler)(MicStreamStopReason reason, void *context);

typedef struct MicStreamHandlers {
  MicStreamStartedHandler started;
  MicStreamStoppedHandler stopped;
} MicStreamHandlers;

//! Starts streaming the microphone to the app's PebbleKit JS companion.
//! @param handlers `stopped` is required
//! @param context Passed to the handlers
MicStreamStartResult mic_stream_to_phone_start(MicStreamHandlers handlers, void *context);

//! Stops streaming. Safe to call when not streaming.
void mic_stream_to_phone_stop(void);

//! @return true while the app is streaming to the phone, including while the phone has yet to
//! accept the stream
bool mic_stream_to_phone_is_active(void);

//! Local 16 kHz mono signed 16-bit PCM capture. Requires an explicit Microphone
//! grant synced from the phone. Grants persist offline until updated by the phone.
//! Only foreground watchapps can capture. The system displays its Listening banner (see
//! \ref layer_get_mic_accessory_bounds).
//! Capture and \ref mic_stream_to_phone_start cannot run at the same time.
#define MIC_CAPTURE_SAMPLE_RATE 16000

typedef enum MicCaptureStartResult {
  MicCaptureStartOk = 0,
  MicCaptureStartErrBusy,
  MicCaptureStartErrNotForeground,
  MicCaptureStartErrInvalidArgs,
  MicCaptureStartErrWatchface,
  MicCaptureStartErrUnavailable,
  MicCaptureStartErrPermissionDenied,
  MicCaptureStartErrNoMemory,
} MicCaptureStartResult;

typedef enum MicCaptureStopReason {
  MicCaptureStopReasonFocusLost = 0,
  MicCaptureStopReasonInterrupted,
  MicCaptureStopReasonPermissionRevoked,
} MicCaptureStopReason;

//! Runs on the app task. Samples are valid only during this callback. Slow consumers
//! drop frames; each callback receives 320 samples (20 ms).
typedef void (*MicCaptureDataHandler)(const int16_t *samples, size_t sample_count, void *context);

//! Called on the app task when capture ends involuntarily.
typedef void (*MicCaptureStoppedHandler)(MicCaptureStopReason reason, void *context);

typedef struct MicCaptureHandlers {
  MicCaptureDataHandler data;
  MicCaptureStoppedHandler stopped;
} MicCaptureHandlers;

//! Both handlers are required. Capture starts immediately on success.
MicCaptureStartResult mic_capture_start(MicCaptureHandlers handlers, void *context);

//! Stops capture without calling stopped. Safe while idle.
void mic_capture_stop(void);

bool mic_capture_is_active(void);

//! Get the area next to the system Listening indicator, for the app's own content while it uses
//! the microphone. On rectangular displays the indicator is a bar along the bottom of the screen
//! that shrinks into a square in the bottom-left corner after a few seconds. The bar's height stays
//! obstructed (see \ref layer_get_unobstructed_bounds) and this is the rest of it, to the right of
//! the square: a place for a timer, a level meter or a hint.
//!
//! Draw in it whenever this returns true. The bar covers it at first and uncovers it as it shrinks,
//! so there is nothing to time. It keeps the bar's height while the indicator slides in and out,
//! so what is drawn in it moves with the indicator. The app redraws whenever it moves, as for the
//! unobstructed area.
//!
//! It is true from when the app starts using the microphone until the indicator has slid away.
//! On round displays the indicator is a small dome that leaves no room, so this is always false:
//! show that content in the unobstructed area instead.
//! @param layer The layer for which to get the area, in its coordinates. The area is clipped to
//! the layer's sides, but not to its top or bottom.
//! @param bounds_out The area, or an empty rectangle when there is none.
//! @return false when the app is not using the microphone, on round displays and when the area is
//! beside the layer.
//! @see UnobstructedArea
bool layer_get_mic_accessory_bounds(const Layer *layer, GRect *bounds_out);

//! @} // group Microphone

//! @} // group UI
