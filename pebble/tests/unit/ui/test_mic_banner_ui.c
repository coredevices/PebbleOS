/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pebble/graphics/ui/window_private.h>
#include <pebble/popups/mic_banner.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

// The fixture resource packs do not hold the banner's icon, so the test loads it itself from the
// application's drawing (test_images/test_mic_banner_ui__icon.svg is a copy of it)
#define RESOURCE_ID_MIC_BANNER_ICON 0

// Included to hand the banner that icon
#include <apps/common/popups/mic_banner.c>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static Window *s_window;

void modal_window_push(Window *window, ModalPriority priority, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

void app_manager_get_framebuffer_size(GSize *size) {
  *size = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(mic_banner_ui) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(mic_banner_ui) {
}

// Helpers
////////////////////////////////////

// Draws over a plain watchface of the theme's own shade, as the banner's window is transparent
static void prv_render(bool dark) {
  GContext *ctx = fake_graphics_context_get_context();
  graphics_context_set_fill_color(ctx, dark ? GColorBlack : GColorWhite);
  graphics_fill_rect(ctx, &GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  window_render(s_window, ctx);
}

static void prv_load_icon(void) {
  static uint8_t s_pdc[1024];
  FILE *file = fopen(TEST_IMAGES_PATH "/test_mic_banner_ui__icon.pdc", "r");
  pbl_test_assert(file != nullptr);
  pbl_test_assert(fread(s_pdc, 1, sizeof(s_pdc), file) > 0);
  fclose(file);
  // The image follows the file's magic word and size
  s_banner.icon = (GDrawCommandImage *)(s_pdc + 2 * sizeof(uint32_t));
}

static void prv_slide_in(void) {
  mic_banner_init();
  prv_load_icon();
  mic_banner_show();
  // Where the slide ends
  const GRect visible = prv_frame(true);
  layer_set_frame(&s_banner.shape, &visible);
}

// Tests
////////////////////////////////////

PBL_TEST(mic_banner_ui, listening) {
  prv_slide_in();
  prv_render(false /* dark */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(mic_banner_ui, listening_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_slide_in();
  prv_render(true /* dark */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

#if PBL_RECT
PBL_TEST(mic_banner_ui, collapsed) {
  prv_slide_in();
  prv_collapse_update(nullptr, ANIMATION_NORMALIZED_MAX);
  prv_render(false /* dark */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(mic_banner_ui, collapsed_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_slide_in();
  prv_collapse_update(nullptr, ANIMATION_NORMALIZED_MAX);
  prv_render(true /* dark */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
#endif
