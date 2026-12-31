/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup Microphone
//!   @{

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
//! Sets the microphone gain of the running capture. The gain is absolute, not relative to the
//! default, and the default is back when capture ends: call this after each
//! \ref mic_capture_start. It may be called again at any time during the capture.
//! More gain brings quiet voices up from the quantization floor, but loud sounds clip sooner.
//! @param gain_mdb Gain in thousandths of a decibel, e.g. 42000 for +42 dB. Clamped to the range
//! of the watch's microphone, which differs between models: a Pebble Time 2 takes -15 to +45 dB
//! and defaults to +36 dB.
//! @return true if the gain was set, false if this app is not capturing or the microphone failed
bool mic_capture_set_gain(int32_t gain_mdb);

//!   @} // end addtogroup Microphone
//! @} // end addtogroup Foundation
