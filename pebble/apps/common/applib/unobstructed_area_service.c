/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/app.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/unobstructed_area_service.h>
#include <pebble/applib/unobstructed_area_service_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscalls.h>

//! Events kept for the subscribers to read, enough for an obstruction animation
#define EVENT_HISTORY 16

PBL_WIRE_USER_CHANNEL_DEFINE(unobstructed_area_chan);

static UnobstructedAreaEvent s_events[EVENT_HISTORY];
static uint32_t s_next_seq;

static void prv_handle_unobstructed_area_event(void *data, void *context);
static void prv_origin_y_to_area(int16_t origin_y, GRect *area_out);

void unobstructed_area_service_init(UnobstructedAreaState *state, int16_t current_y) {
  PBL_ASSERTN(state);
  *state = (UnobstructedAreaState){};
  prv_origin_y_to_area(current_y, &state->area);
  state->subscriber = (struct pbl_wire_subscriber){
    .chan = &unobstructed_area_chan,
    .fn = prv_handle_unobstructed_area_event,
    .context = state,
  };
  pbl_wire_subscribe(&state->subscriber);
}

void unobstructed_area_service_deinit(UnobstructedAreaState *state) {
  PBL_ASSERTN(state);
  pbl_wire_unsubscribe(&state->subscriber);
}

static void prv_put_area_event(UnobstructedAreaEventType type, int16_t current_y, int16_t final_y,
                               AnimationProgress progress) {
  pbl_irq_lock();
  const uint32_t seq = s_next_seq++;
  s_events[seq % EVENT_HISTORY] = (UnobstructedAreaEvent){
    .current_y = current_y,
    .final_y = final_y,
    .progress = progress,
    .type = type,
  };
  pbl_irq_unlock();
  pbl_wire_publish(&unobstructed_area_chan, (void *)(uintptr_t)seq);
}

bool unobstructed_area_service_get_event(uint32_t seq, UnobstructedAreaEvent *event) {
  pbl_irq_lock();
  // Unsigned, so a sequence number not issued yet is out of range too
  const bool kept = (s_next_seq - seq - 1) < EVENT_HISTORY;
  const UnobstructedAreaEvent copy =
      kept ? s_events[seq % EVENT_HISTORY] : (UnobstructedAreaEvent){};
  pbl_irq_unlock();
  if (kept) {
    *event = copy;
  }
  return kept;
}

PBL_SYSCALL(bool, sys_unobstructed_area_get_event, (VAL, uint32_t, seq),
            (OUT, UnobstructedAreaEvent *, event)) {
  return unobstructed_area_service_get_event(seq, event);
}

static void prv_clip_area(GRect *area_out) {
  PBL_ASSERTN(area_out);
  const GRect display_frame = {.size = framebuffer_get_size(app_state_get_framebuffer())};
  grect_clip(area_out, &display_frame);
}

//! Currently, the unobstructed area is derived from the origin of the obstruction.
//! This is equivalent to the height of the unobstructed area.
static void prv_origin_y_to_area(int16_t origin_y, GRect *area_out) {
  PBL_ASSERTN(area_out);
  *area_out = (GRect){
    .size = {PBL_DISPLAY_WIDTH, origin_y},
  };
  prv_clip_area(area_out);
}

void unobstructed_area_service_will_change(int16_t current_y, int16_t final_y) {
  prv_put_area_event(UnobstructedAreaEventType_WillChange, current_y, final_y,
                     ANIMATION_NORMALIZED_MIN);
}

void unobstructed_area_service_change(int16_t current_y, int16_t final_y,
                                      AnimationProgress progress) {
  prv_put_area_event(UnobstructedAreaEventType_Change, current_y, final_y, progress);
}

void unobstructed_area_service_did_change(int16_t final_y) {
  prv_put_area_event(UnobstructedAreaEventType_DidChange, final_y, final_y,
                     ANIMATION_NORMALIZED_MAX);
}

static void prv_save_event_area(UnobstructedAreaState *state, const UnobstructedAreaEvent *event) {
  GRect area;
  prv_origin_y_to_area(event->current_y, &area);
  state->area = area;
  prv_clip_area(&state->area);
}

static void prv_call_will_change(UnobstructedAreaState *state, const UnobstructedAreaEvent *event) {
  if (state->is_changing) {
    return;
  }
  // Always call the will handler even if the app restarts or starts out of sync with
  // the animation and has had its app state reinitialized. Set `is_changing` to keep track.
  state->is_changing = true;
  if (state->handlers.will_change) {
    GRect final_area;
    prv_origin_y_to_area(event->final_y, &final_area);
    state->handlers.will_change(final_area, state->context);
  }
}

static void prv_call_did_change(UnobstructedAreaState *state) {
  state->is_changing = false;
  if (state->handlers.did_change) {
    state->handlers.did_change(state->context);
  }
}

static void prv_handle_will_change_event(const UnobstructedAreaEvent *event, void *context) {
  UnobstructedAreaState *state = context;
  if (state->is_changing) {
    PBL_LOG_WRN("Missed unobstructed area did change, recovering");
    prv_call_did_change(state);
  }
  prv_call_will_change(state, event);
}

static void prv_handle_change_event(const UnobstructedAreaEvent *event, void *context) {
  UnobstructedAreaState *state = context;
  prv_call_will_change(state, event);
  if (state->handlers.change) {
    state->handlers.change(event->progress, state->context);
  }
}

static void prv_handle_did_change_event(const UnobstructedAreaEvent *event, void *context) {
  UnobstructedAreaState *state = context;
  prv_call_will_change(state, event);
  prv_call_did_change(state);
}

static void prv_handle_unobstructed_area_event(void *data, void *context) {
  UnobstructedAreaEvent event;
  if (!sys_unobstructed_area_get_event((uint32_t)(uintptr_t)data, &event)) {
    // A stalled app only misses the oldest events: the newest, which tell where the area ended,
    // are still kept
    PBL_LOG_DBG("Missed an unobstructed area event");
    return;
  }
  UnobstructedAreaState *state = context;
  GRect previous_area = state->area;
  prv_save_event_area(state, &event);
  if (!grect_equal(&previous_area, &state->area)) {
    app_request_render();
  }
  switch (event.type) {
    case UnobstructedAreaEventType_WillChange:
      prv_handle_will_change_event(&event, context);
      break;
    case UnobstructedAreaEventType_Change:
      prv_handle_change_event(&event, context);
      break;
    case UnobstructedAreaEventType_DidChange:
      prv_handle_did_change_event(&event, context);
      break;
  }
}

void unobstructed_area_service_subscribe(UnobstructedAreaState *state,
                                         const UnobstructedAreaHandlers *handlers, void *context) {
  PBL_ASSERTN(state && handlers);
  state->handlers = *handlers;
  state->context = context;
  state->is_subscribed = true;
}

void unobstructed_area_service_unsubscribe(UnobstructedAreaState *state) {
  PBL_ASSERTN(state);
  state->handlers = (UnobstructedAreaHandlers){};
  state->context = nullptr;
  state->is_subscribed = false;
}

void unobstructed_area_service_get_area(UnobstructedAreaState *state, GRect *area_out) {
  if (state && area_out) {
    state->has_requested_area = true;
    *area_out = state->area;
  }
}

bool unobstructed_area_service_is_subscribed(UnobstructedAreaState *state) {
  return state ? state->is_subscribed : false;
}

bool unobstructed_area_service_has_requested_area(UnobstructedAreaState *state) {
  return state ? state->has_requested_area : false;
}

void app_unobstructed_area_service_subscribe(UnobstructedAreaHandlers handlers, void *context) {
  unobstructed_area_service_subscribe(app_state_get_unobstructed_area_state(), &handlers, context);
}

void app_unobstructed_area_service_unsubscribe(void) {
  unobstructed_area_service_unsubscribe(app_state_get_unobstructed_area_state());
}
