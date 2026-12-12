/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/uuid.h>

#include <pebble/applib/mic_capture.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/observers/observers.h>

#define MIC_CAPTURE_FRAME_SAMPLES 320

//! Largest session token, so that it fits in an event datum
#define MIC_CAPTURE_SESSION_MAX 0xFFFFFFU

typedef enum MicCaptureEventType {
  MicCaptureEventData = 0, //!< Frames are waiting, read them with mic_capture_service_read()
  MicCaptureEventStopped,
} MicCaptureEventType;

//! Notified on capture events, with a datum built by mic_capture_event_datum()
OBSERVERS_DECLARE(mic_capture_observers);

static inline void *mic_capture_event_datum(uint32_t session, MicCaptureEventType type,
                                            MicCaptureStopReason reason) {
  return (void *)(uintptr_t)(((session & MIC_CAPTURE_SESSION_MAX) << 8) | ((reason & 0x7FU) << 1) |
                             (type & 0x1U));
}

static inline uint32_t mic_capture_event_session(void *datum) {
  return ((uintptr_t)datum >> 8) & MIC_CAPTURE_SESSION_MAX;
}

static inline MicCaptureEventType mic_capture_event_type(void *datum) {
  return (MicCaptureEventType)((uintptr_t)datum & 0x1U);
}

//! Valid for MicCaptureEventStopped only
static inline MicCaptureStopReason mic_capture_event_stop_reason(void *datum) {
  return (MicCaptureStopReason)(((uintptr_t)datum >> 1) & 0x7FU);
}

void mic_capture_service_init(void);
// Positive session token on success; negated MicCaptureStartResult on failure.
int32_t mic_capture_service_start(PebbleTask task);
size_t mic_capture_service_read(PebbleTask task, uint32_t session, int16_t *samples);
bool mic_capture_service_is_active(PebbleTask task, uint32_t session);
void mic_capture_service_stop(PebbleTask task, uint32_t session);
void mic_capture_service_stop_for_task(PebbleTask task);
void mic_capture_service_handle_focus_lost(void);
//! The app's microphone grant changed. A null uuid means every app's.
void mic_capture_service_handle_permission_changed(const Uuid *uuid, bool granted);
