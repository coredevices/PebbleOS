/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "test_timeline_app_includes.h"

#include <pebble/applib/app_timer.h>
#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/resource/resource.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <resource/resource_ids.auto.h>

// Setup and Teardown
////////////////////////////////////

typedef struct TimelineTestData {
  TimelineAppData app;
} TimelineTestData;

TimelineTestData s_data;

PBL_TEST_SETUP(timeline_no_events) {
  fake_app_state_init();
  load_system_resources_fixture();

  s_data = (TimelineTestData){};
}

PBL_TEST_TEARDOWN(timeline_no_events) {
}

// Helpers
//////////////////////

void prv_init_peek_layer(TimelineAppData *data);
void prv_setup_no_events_peek(TimelineAppData *data);

static void prv_create_no_events_and_render(bool past) {
  Window *window = &s_data.app.timeline_window;
  window_init(window, "Timeline");
  const GColor color = past ? TIMELINE_PAST_COLOR : TIMELINE_FUTURE_COLOR;
  window_set_background_color(window, color);

  prv_init_peek_layer(&s_data.app);
  prv_setup_no_events_peek(&s_data.app);
  peek_layer_play(&s_data.app.peek_layer);
  fake_animation_complete(s_data.app.peek_layer.kino_layer.player.animation);
  app_timer_trigger(s_data.app.peek_layer.hidden_fields_timer);

  window_set_on_screen(window, true, true);
  window_render(window, fake_graphics_context_get_context());
}

// Tests
//////////////////////

PBL_TEST(timeline_no_events, future) {
  prv_create_no_events_and_render(false /* past */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(timeline_no_events, past) {
  prv_create_no_events_and_render(true /* past */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
