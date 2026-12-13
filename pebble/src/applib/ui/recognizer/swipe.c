/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "recognizer_impl.h"
#include "velocity.h"

#include <string.h>

#include <pbl/kernel/types.h>
#include <pbl/util/math.h>

#include <pebble/applib/ui/recognizer/recognizer.h>
#include <pebble/applib/ui/recognizer/swipe.h>
#include <pebble/syscall/syscall.h>

// SWIPE_MIN_LENGTH_PX and SWIPE_MAX_DURATION_MS live in swipe.h: synthetic gesture generators size
// their paths from the same limits this recognizer enforces.

// Once the major-axis travel exceeds this, the path is committed enough that we start enforcing
// straightness: any further wandering on the minor axis fails the swipe early. The drag threshold
// value comes from the reference PT2 touch-nav gesture spec.
#define SWIPE_STRAIGHTNESS_MIN_PX (10)

struct SwipeRecognizerData {
  // Recognizer config
  struct {
    uint8_t direction_mask;
  } config;

  // Gesture state
  struct {
    GPoint touch_down_point;   // Touchdown point; the path is measured from here
    GPoint last_point;         // Most recent position update point (liftoff coords are ignored)
    uint64_t touch_down_ticks; // Touchdown time, used for the duration check
    SwipeDirection direction;  // Recognized direction, valid once Completed
    RecognizerVelocity velocity;
  } state;
};

static void prv_handle_touch_event(Recognizer *recognizer, const TouchEvent *touch_event);
static void prv_reset(Recognizer *recognizer);
static bool prv_cancel(Recognizer *recognizer);

static const RecognizerImpl s_swipe_recognizer_impl = {
  .handle_touch_event = prv_handle_touch_event, .reset = prv_reset, .cancel = prv_cancel
};

static uint32_t prv_touch_duration_ms(const SwipeRecognizerData *data) {
  return pbl_ticks_to_ms(sys_get_ticks() - data->state.touch_down_ticks);
}

// Resolve the swipe direction from the total delta, using the dominant axis. Screen y grows
// downward, so a positive y delta is downward.
static SwipeDirection prv_direction_from_delta(GPoint delta) {
  const int32_t adx = PBL_ABS(delta.x);
  const int32_t ady = PBL_ABS(delta.y);
  if (adx >= ady) {
    return (delta.x >= 0) ? SwipeDirection_Right : SwipeDirection_Left;
  }
  return (delta.y >= 0) ? SwipeDirection_Down : SwipeDirection_Up;
}

static void prv_handle_touch_event(Recognizer *recognizer, const TouchEvent *touch_event) {
  SwipeRecognizerData *data =
      recognizer_get_impl_data((Recognizer *)recognizer, &s_swipe_recognizer_impl);

  switch (touch_event->type) {
    case TouchEvent_Touchdown: {
      const GPoint point = GPoint(touch_event->x, touch_event->y);
      const uint64_t now = sys_get_ticks();
      data->state.touch_down_point = point;
      data->state.last_point = point;
      data->state.touch_down_ticks = now;
      data->state.direction = SwipeDirection_None;
      data->state.velocity = (RecognizerVelocity){0};
      recognizer_velocity_record(&data->state.velocity, point, now);
      break;
    }

    case TouchEvent_PositionUpdate: {
      const GPoint point = GPoint(touch_event->x, touch_event->y);
      recognizer_velocity_record(&data->state.velocity, point, sys_get_ticks());
      data->state.last_point = point;

      const GPoint total_delta = gpoint_sub(point, data->state.touch_down_point);
      const int32_t adx = PBL_ABS(total_delta.x);
      const int32_t ady = PBL_ABS(total_delta.y);
      const int32_t major = PBL_MAX(adx, ady);
      const int32_t minor = PBL_MIN(adx, ady);

      // Too crooked: once the path is committed (major axis past the drag threshold), the
      // minor-axis projection must stay within half the major axis, otherwise this is not a
      // straight swipe.
      if ((major > SWIPE_STRAIGHTNESS_MIN_PX) && ((minor * 2) > major)) {
        recognizer_transition_state(recognizer, RecognizerState_Failed);
        break;
      }
      // Too slow: a swipe is a quick flick; a longer contact is a pan.
      if (prv_touch_duration_ms(data) > SWIPE_MAX_DURATION_MS) {
        recognizer_transition_state(recognizer, RecognizerState_Failed);
        break;
      }
      break;
    }

    case TouchEvent_Liftoff: {
      // Liftoff coordinates are ignored (the driver reports finger-up at (0, 0)); the gesture end
      // is the last position update.
      const GPoint total_delta = gpoint_sub(data->state.last_point, data->state.touch_down_point);
      const int32_t adx = PBL_ABS(total_delta.x);
      const int32_t ady = PBL_ABS(total_delta.y);
      const int32_t major = PBL_MAX(adx, ady);
      const int32_t minor = PBL_MIN(adx, ady);

      const bool long_enough = (major >= SWIPE_MIN_LENGTH_PX);
      const bool fast_enough = (prv_touch_duration_ms(data) <= SWIPE_MAX_DURATION_MS);
      // Clear major axis: the minor-axis projection is within half the major axis.
      const bool has_clear_major = (major > 0) && ((minor * 2) <= major);

      const SwipeDirection direction = prv_direction_from_delta(total_delta);
      const bool direction_allowed = (data->config.direction_mask & direction) != 0;

      if (long_enough && fast_enough && has_clear_major && direction_allowed) {
        data->state.direction = direction;
        recognizer_transition_state(recognizer, RecognizerState_Completed);
      } else {
        recognizer_transition_state(recognizer, RecognizerState_Failed);
      }
      break;
    }
  }
}

static void prv_reset(Recognizer *recognizer) {
  SwipeRecognizerData *data =
      recognizer_get_impl_data((Recognizer *)recognizer, &s_swipe_recognizer_impl);
  memset(&data->state, 0, sizeof(data->state));
}

static bool prv_cancel(Recognizer *recognizer) {
  prv_reset(recognizer);
  return false;
}

Recognizer *swipe_recognizer_create(RecognizerEventCb event_cb, void *user_data,
                                    uint8_t direction_mask) {
  SwipeRecognizerData data = {
    .config = {
      .direction_mask = direction_mask,
    },
  };

  return recognizer_create_with_data(&s_swipe_recognizer_impl, &data, sizeof(data), event_cb,
                                     user_data);
}

Recognizer *swipe_recognizer_init_static(void *storage, RecognizerEventCb event_cb, void *user_data,
                                         uint8_t direction_mask) {
  static_assert(
      RECOGNIZER_INSTANCE_SIZE + sizeof(SwipeRecognizerData) <= SWIPE_RECOGNIZER_STATIC_SIZE,
      "SWIPE_RECOGNIZER_STATIC_SIZE too small for a static swipe recognizer");
  SwipeRecognizerData data = {
    .config = {
      .direction_mask = direction_mask,
    },
  };

  return recognizer_init_static_with_data(storage, &s_swipe_recognizer_impl, &data, sizeof(data),
                                          event_cb, user_data);
}

const SwipeRecognizerData *swipe_recognizer_get_data(const Recognizer *recognizer) {
  return recognizer_get_impl_data((Recognizer *)recognizer, &s_swipe_recognizer_impl);
}

SwipeDirection swipe_recognizer_get_direction(const Recognizer *recognizer) {
  const SwipeRecognizerData *data =
      recognizer_get_impl_data((Recognizer *)recognizer, &s_swipe_recognizer_impl);
  if (!data) {
    // SDK-reachable with a NULL or non-swipe recognizer: reject, don't crash.
    return SwipeDirection_None;
  }
  return data->state.direction;
}

GPoint swipe_recognizer_get_velocity(const Recognizer *recognizer) {
  const SwipeRecognizerData *data =
      recognizer_get_impl_data((Recognizer *)recognizer, &s_swipe_recognizer_impl);
  if (!data) {
    return GPointZero;
  }
  return recognizer_velocity_compute(&data->state.velocity);
}
