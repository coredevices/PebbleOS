/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Included so the window is built by its public call handlers
#include <apps/common/popups/phone_ui.c>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static Window *s_window;

void modal_window_push(Window *window, ModalPriority priority, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

bool launcher_popups_are_blocked(void) {
  return false;
}

void phone_call_answer(void) {
}

void phone_call_decline(void) {
}

unsigned int vibe_score_get_duration_ms(VibeScore *score) {
  return 0;
}

unsigned int vibe_score_get_repeat_delay_ms(VibeScore *score) {
  return 0;
}

GContext *system_ui_get_graphics_context(void) {
  return fake_graphics_context_get_context();
}

// The layer slides land where they are headed, as nothing here interpolates them
PropertyAnimation *property_animation_create_bounds_origin(Layer *layer, GPoint *from, GPoint *to) {
  layer->bounds.origin = *to;
  return property_animation_create(nullptr, layer, nullptr, nullptr);
}

PropertyAnimation *property_animation_create_layer_frame(Layer *layer, GRect *from, GRect *to) {
  layer_set_frame(layer, to);
  return property_animation_create(nullptr, layer, nullptr, nullptr);
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(phone_ui) {
  s_window = nullptr;
  s_phone_ui_data = nullptr;
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(phone_ui) {
  fake_animation_cleanup();
}

// Helpers
////////////////////////////////////

static void prv_incoming_call(void) {
  PebblePhoneCaller caller = {
    .name = "Ada Lovelace",
    .number = "555-0100",
  };
  phone_ui_handle_incoming_call(&caller, true /* show_ongoing_call_ui */,
                                PhoneCallSource_Handsfree);
}

// Renders the window as it rests, with every transition finished
static void prv_render(void) {
  for (Animation *animation = fake_animation_get_first_animation(); animation;
       animation = fake_animation_get_next_animation(animation)) {
    if (animation_is_scheduled(animation)) {
      fake_animation_complete(animation);
    }
  }
  // The icon the transition settles on, as the fakes do not run the unfold itself
  kino_layer_set_reel_with_resource(&s_phone_ui_data->icon_layer, s_phone_ui_data->current_icon_id);
  window_render(s_window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(phone_ui, incoming) {
  prv_incoming_call();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(phone_ui, incoming_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_incoming_call();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(phone_ui, ongoing) {
  prv_incoming_call();
  phone_ui_handle_call_start(true /* can_decline */);
  // The colour slides in from the right
  s_phone_ui_data->bg_color.boundary = 0;
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(phone_ui, ongoing_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_incoming_call();
  phone_ui_handle_call_start(true /* can_decline */);
  // The colour slides in from the right
  s_phone_ui_data->bg_color.boundary = 0;
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(phone_ui, declined) {
  prv_incoming_call();
  phone_ui_handle_call_end(false /* call_accepted */, false /* disconnected */);
  // The colour slides in from the left
  s_phone_ui_data->bg_color.boundary = s_window->layer.bounds.size.w;
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(phone_ui, declined_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_incoming_call();
  phone_ui_handle_call_end(false /* call_accepted */, false /* disconnected */);
  // The colour slides in from the left
  s_phone_ui_data->bg_color.boundary = s_window->layer.bounds.size.w;
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
