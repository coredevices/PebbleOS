/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/mic_capture_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/mic_capture.h>
#include <pebble/syscalls.h>

static MicCaptureState *prv_state(void) {
  return pebble_task_get_current() == PebbleTask_App ? app_state_get_mic_capture_state() : nullptr;
}

static void prv_free_frame(MicCaptureState *state) {
  applib_free(state->frame);
  state->frame = nullptr;
}

static void prv_teardown(MicCaptureState *state) {
  pbl_wire_unsubscribe(&state->subscriber);
  state->session = 0;
  state->handlers = (MicCaptureHandlers){};
  state->context = nullptr;
  // A data handler that stops capture may still be reading the frame; free it once it returns
  if (!state->in_data_handler) {
    prv_free_frame(state);
  }
}

static void prv_event(void *data, void *context) {
  MicCaptureState *state = context;
  if (!state->session || state->session != mic_capture_event_session(data)) {
    return;
  }
  if (mic_capture_event_type(data) == MicCaptureEventData) {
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
  stopped(mic_capture_event_stop_reason(data), ctx);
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
#ifdef CONFIG_SERVICE_MIC_CAPTURE
  pbl_wire_subscribe(&state->subscriber);
#endif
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

bool mic_capture_set_gain(int32_t gain_mdb) {
  MicCaptureState *state = prv_state();
  return state && state->session && sys_mic_capture_set_gain(state->session, gain_mdb);
}

void mic_capture_state_init(MicCaptureState *state) {
  *state = (MicCaptureState){
    .subscriber = {
#ifdef CONFIG_SERVICE_MIC_CAPTURE
      .chan = &mic_capture_chan,
#endif
      .fn = prv_event,
      .context = state,
    },
  };
}
