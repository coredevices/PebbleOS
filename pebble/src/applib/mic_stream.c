/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/event_service_client.h>
#include <pebble/applib/mic_stream.h>
#include <pebble/applib/mic_stream_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/mic_stream.h>
#include <pebble/syscall/syscall.h>

_Static_assert((int)MicStreamStartErrUnavailable == (int)MicStreamServiceStartErrUnavailable,
               "MicStreamStartResult must match the kernel");
_Static_assert((int)MicStreamStopReasonError == (int)MicStreamServiceStopReasonError,
               "MicStreamStopReason must match the kernel");

static MicStreamState *prv_get_state(void) {
  if (pebble_task_get_current() != PebbleTask_App) {
    return nullptr;
  }
  return app_state_get_mic_stream_state();
}

static void prv_teardown(MicStreamState *state) {
  pbl_wire_unsubscribe(&state->subscriber);
  state->handlers = (MicStreamHandlers){};
  state->context = nullptr;
  state->active = false;
  state->stream_id = 0;
}

static void prv_handle_event(void *data, void *context) {
  MicStreamState *state = context;
  if (!state->active || (mic_stream_event_stream_id(data) != state->stream_id)) {
    return;
  }
  if (mic_stream_event_type(data) == MicStreamEventStarted) {
    if (state->handlers.started) {
      state->handlers.started(state->context);
    }
    return;
  }
  const MicStreamStoppedHandler stopped = state->handlers.stopped;
  void *ctx = state->context;
  prv_teardown(state);
  stopped((MicStreamStopReason)mic_stream_event_stop_reason(data), ctx);
}

MicStreamStartResult mic_stream_to_phone_start(MicStreamHandlers handlers, void *context) {
  MicStreamState *state = prv_get_state();
  if (!state) {
    return MicStreamStartErrNotForeground;
  }
  if (!handlers.stopped) {
    return MicStreamStartErrInvalidArgs;
  }
  if (state->active) {
    return MicStreamStartErrBusy;
  }
  state->handlers = handlers;
  state->context = context;
  state->active = true;
  // Subscribe first so an early answer from the phone cannot be missed
#ifdef CONFIG_SERVICE_MIC_STREAM
  pbl_wire_subscribe(&state->subscriber);
#endif
  uint32_t stream_id = 0;
  const MicStreamStartResult rv = (MicStreamStartResult)sys_mic_stream_start(&stream_id);
  if (rv != MicStreamStartOk) {
    prv_teardown(state);
    return rv;
  }
  state->stream_id = stream_id;
  return MicStreamStartOk;
}

void mic_stream_to_phone_stop(void) {
  MicStreamState *state = prv_get_state();
  if (!state || !state->active) {
    return;
  }
  sys_mic_stream_stop();
  prv_teardown(state);
}

bool mic_stream_to_phone_is_active(void) {
  MicStreamState *state = prv_get_state();
  return state ? state->active : false;
}

void mic_stream_state_init(MicStreamState *state) {
  *state = (MicStreamState){
    .subscriber = {
#ifdef CONFIG_SERVICE_MIC_STREAM
      .chan = &mic_stream_chan,
#endif
      .fn = prv_handle_event,
      .context = state,
    },
  };
}
