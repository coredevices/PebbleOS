/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/applib/mic_capture_private.h>
#include <pebble/core/events.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/mic_capture.h>
#include <pebble/syscall/syscall.h>

static MicCaptureState *prv_state(void) {
  return pebble_task_get_current() == PebbleTask_App ? app_state_get_mic_capture_state() : nullptr;
}

static void prv_free_frame(MicCaptureState *state) {
  applib_free(state->frame);
  state->frame = nullptr;
}

static void prv_teardown(MicCaptureState *state) {
  event_service_client_unsubscribe(&state->event_info);
  state->session = 0;
  state->handlers = (MicCaptureHandlers){};
  state->context = nullptr;
  // A data handler that stops capture may still be reading the frame; free it once it returns
  if (!state->in_data_handler) {
    prv_free_frame(state);
  }
}

static void prv_event(PebbleEvent *event, void *context) {
  MicCaptureState *state = context;
  if (!state->session || state->session != event->mic_capture.session) {
    return;
  }
  if (event->mic_capture.type == MicCaptureEventData) {
    const size_t count = sys_mic_capture_read(state->session, state->frame);
    if (count) {
      state->in_data_handler = true;
      state->handlers.data(state->frame, count, state->context);
      state->in_data_handler = false;
      if (!state->session) {
        prv_free_frame(state);
      }
    }
    return;
  }
  const MicCaptureStoppedHandler stopped = state->handlers.stopped;
  void *ctx = state->context;
  prv_teardown(state);
  stopped((MicCaptureStopReason)event->mic_capture.stop_reason, ctx);
}

MicCaptureStartResult mic_capture_start(MicCaptureHandlers handlers, void *context) {
  MicCaptureState *state = prv_state();
  if (!state)
    return MicCaptureStartErrNotForeground;
  if (!handlers.data || !handlers.stopped)
    return MicCaptureStartErrInvalidArgs;
  if (state->session)
    return MicCaptureStartErrBusy;
  // Freed when the session ends; a restart from inside the data handler reuses it
  if (!state->frame)
    state->frame = applib_malloc(MIC_CAPTURE_FRAME_SAMPLES * sizeof(*state->frame));
  if (!state->frame)
    return MicCaptureStartErrNoMemory;
  state->handlers = handlers;
  state->context = context;
  // Subscribe before starting hardware so the first frame cannot be lost.
  event_service_client_subscribe(&state->event_info);
  const int32_t result = sys_mic_capture_start();
  if (result <= 0) {
    prv_teardown(state);
    return (MicCaptureStartResult)-result;
  }
  state->session = (uint32_t)result;
  return MicCaptureStartOk;
}

void mic_capture_stop(void) {
  MicCaptureState *state = prv_state();
  if (!state || !state->session)
    return;
  sys_mic_capture_stop(state->session);
  prv_teardown(state);
}

bool mic_capture_is_active(void) {
  MicCaptureState *state = prv_state();
  return state && state->session && sys_mic_capture_is_active(state->session);
}

void mic_capture_state_init(MicCaptureState *state) {
  *state = (MicCaptureState){
    .event_info = {.type = PEBBLE_MIC_CAPTURE_EVENT, .handler = prv_event, .context = state},
  };
}
