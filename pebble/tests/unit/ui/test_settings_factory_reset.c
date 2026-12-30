/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <apps/normal/system/settings/factory_reset.h>
#include <pebble/apps/system/timeline/peek_layer.h>
#include <pebble/graphics/ui/click_internal.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static Window *s_window;

void app_window_stack_push(Window *window, bool animated) {
  s_window = window;
}

Window *app_window_stack_pop(bool animated) {
  return nullptr;
}

static ClickManager s_click_manager;

Window *window_manager_get_top_window(void) {
  return s_window;
}

ClickManager *window_manager_get_window_click_manager(Window *window) {
  return &s_click_manager;
}

void app_click_config_setup_with_window(ClickManager *click_manager, Window *window) {
  if (!window->click_config_provider) {
    return;
  }
  window->in_click_config_provider = true;
  window->click_config_provider(window->click_config_context);
  window->in_click_config_provider = false;
}

void factory_reset(bool should_shutdown) {
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(settings_factory_reset) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(settings_factory_reset) {
}

// Helpers
////////////////////////////////////

static void prv_push(void) {
  settings_factory_reset_window_push();
  window_set_on_screen(s_window, true, true);
}

static void prv_render(void) {
  window_render(s_window, fake_graphics_context_get_context());
}

static void prv_render_resetting(void) {
  prv_push();
  s_click_manager.recognizers[BUTTON_ID_UP].config.click.handler(nullptr, s_window);
  // The peek layer is the window's last child; run its icon animation to the end
  Layer *layer = s_window->layer.first_child;
  while (layer->next_sibling) {
    layer = layer->next_sibling;
  }
  PeekLayer *peek_layer = (PeekLayer *)layer;
  fake_animation_complete(peek_layer->kino_layer.player.animation);
  prv_render();
}

// Tests
////////////////////////////////////

PBL_TEST(settings_factory_reset, confirm) {
  prv_push();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(settings_factory_reset, confirm_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_push();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(settings_factory_reset, resetting) {
  prv_render_resetting();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(settings_factory_reset, resetting_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_render_resetting();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
