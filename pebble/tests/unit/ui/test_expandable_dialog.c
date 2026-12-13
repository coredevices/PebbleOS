/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/util/hash.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/graphics_context.h>
#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/app_window_stack.h>
#include <pebble/graphics/ui/content_indicator.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/graphics/ui/dialogs/expandable_dialog.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

static GTextContext s_ctx;

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

// Stubs
/////////////////////

#include <stubs_buffer.h>

AnimationProgress animation_timing_scaled(AnimationProgress time_normalized,
                                          AnimationProgress interval_start,
                                          AnimationProgress interval_end) {
  return interval_end;
}

AnimationProgress animation_timing_curve(AnimationProgress time_normalized, AnimationCurve curve) {
  return time_normalized;
}

KinoReel *kino_reel_scale_segmented_create(KinoReel *from_reel, bool take_ownership,
                                           GRect screen_frame) {
  return nullptr;
}

void kino_reel_scale_segmented_set_deflate_effect(KinoReel *reel, int16_t expand) {
}

bool kino_reel_scale_segmented_set_delay_by_distance(KinoReel *reel, GPoint target) {
  return false;
}

uint16_t time_ms(time_t *tloc, uint16_t *out_ms) {
  return 0;
}

// Helper Functions
/////////////////////

#include "../graphics/test_graphics.h"
#include "../graphics/util.h"

// Setup and Teardown
////////////////////////////////////

static FrameBuffer *fb = nullptr;

PBL_TEST_SETUP(expandable_dialog) {
  display_orientation_set_left(false);
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  // Must use System init mode to enable orphan avoidance algorithm
  const GContextInitializationMode context_init_mode = GContextInitializationMode_System;
  graphics_text_context_init(&s_ctx, fb, context_init_mode);
  framebuffer_clear(fb);

  // Setup resources
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);

  resource_init();
}

PBL_TEST_TEARDOWN(expandable_dialog) {
  free(fb);
}

// Helpers
//////////////////////

void prv_manual_scroll(ScrollLayer *scroll_layer, int8_t dir);

void prv_push_and_render_expandable_dialog(ExpandableDialog *expandable_dialog,
                                           uint32_t num_times_to_scroll_down) {
  Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
  dialog_set_timeout(dialog, DIALOG_TIMEOUT_INFINITE /* no timeout */);

  window_set_on_screen(&dialog->window, true, true);

  for (uint32_t i = 0; i < num_times_to_scroll_down; i++) {
    scroll_layer_scroll(&expandable_dialog->scroll_layer, ScrollDirectionDown,
                        false /* animated */);
  }

  window_render(&dialog->window, &s_ctx.gcontext);
}

// Tests
//////////////////////

PBL_TEST(expandable_dialog, dismiss_tutorial_portuguese_orphan) {
  const char *tutorial_msg =
      "Remova rapidamente todas as notificações ao segurar o botão Select "
      "durante 2 segundos a partir de qualquer notificação.";

  ExpandableDialog *expandable_dialog = expandable_dialog_create_with_params(
      "Dismiss First Use", RESOURCE_ID_QUICK_DISMISS, tutorial_msg,
      gcolor_legible_over(GColorLightGray), GColorLightGray, nullptr,
      RESOURCE_ID_ACTION_BAR_ICON_CHECK, nullptr);

  // Scroll down to the last page where we will observe the orphan avoidance effect
  const uint32_t num_times_to_scroll_down = 2;
  prv_push_and_render_expandable_dialog(expandable_dialog, num_times_to_scroll_down);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(expandable_dialog, status_bar_keeps_icon_and_content_below_it) {
  ExpandableDialog *expandable_dialog = expandable_dialog_create("Status bar");
  Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_WARNING_TINY);
  dialog_set_text(dialog, "Wakeup events occurred.");
  dialog_show_status_bar_layer(dialog, true);
  expandable_dialog_set_header(expandable_dialog, "Wakeup");

  prv_push_and_render_expandable_dialog(expandable_dialog, 0);

  pbl_test_assert_eq(expandable_dialog->scroll_layer.layer.frame.origin.y, STATUS_BAR_LAYER_HEIGHT);
  pbl_test_assert_eq(dialog->icon_layer.layer.frame.origin.y, PBL_IF_RECT_ELSE(0, 5));
  pbl_test_assert_eq(expandable_dialog->header_layer.layer.frame.origin.y,
                     dialog->icon_layer.layer.frame.size.h);
  pbl_test_assert_eq(
      dialog->text_layer.layer.frame.origin.y,
      dialog->icon_layer.layer.frame.size.h + expandable_dialog->header_layer.layer.frame.size.h);
  pbl_test_assert_eq(
      scroll_layer_get_content_size(&expandable_dialog->scroll_layer).h,
      dialog->text_layer.layer.frame.origin.y + dialog->text_layer.layer.frame.size.h + 6);
}

PBL_TEST(expandable_dialog, without_status_bar_retains_icon_margin) {
  ExpandableDialog *expandable_dialog = expandable_dialog_create("No status bar");
  Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_WARNING_TINY);
  dialog_set_text(dialog, "Wakeup events occurred.");

  prv_push_and_render_expandable_dialog(expandable_dialog, 0);

  pbl_test_assert_eq(dialog->icon_layer.layer.frame.origin.y, 16 + PBL_IF_RECT_ELSE(0, 5));
  pbl_test_assert_eq(dialog->text_layer.layer.frame.origin.y,
                     16 + dialog->icon_layer.layer.frame.size.h);
}

PBL_TEST(expandable_dialog, left_hand_status_bar_remains_centered) {
  display_orientation_set_left(true);
  ExpandableDialog *expandable_dialog = expandable_dialog_create_with_params(
      "Left hand", RESOURCE_ID_QUICK_DISMISS, "Confirm this action.", GColorBlack, GColorWhite,
      nullptr, RESOURCE_ID_ACTION_BAR_ICON_CHECK, nullptr);
  Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);
  dialog_show_status_bar_layer(dialog, true);
  prv_push_and_render_expandable_dialog(expandable_dialog, 0);
  pbl_test_assert_eq(dialog->status_layer.layer.frame.origin.x, 0);
  pbl_test_assert_eq(dialog->status_layer.layer.frame.size.w, PBL_DISPLAY_WIDTH);
}

PBL_TEST(expandable_dialog, left_hand_content_mirrors_right_hand_margins) {
  GRect right_frames[3];
  for (int left = 0; left < 2; ++left) {
    display_orientation_set_left(left);
    ExpandableDialog *expandable = expandable_dialog_create_with_params(
        "Margins", RESOURCE_ID_QUICK_DISMISS, "Confirm this action.", GColorBlack, GColorWhite,
        nullptr, RESOURCE_ID_ACTION_BAR_ICON_CHECK, nullptr);
    expandable_dialog_set_header(expandable, "Confirm");
    prv_push_and_render_expandable_dialog(expandable, 0);
    const GRect frames[] = {
      expandable->header_layer.layer.frame,
      expandable->dialog.text_layer.layer.frame,
      expandable->dialog.icon_layer.layer.frame,
    };
    for (unsigned i = 0; i < PBL_ARRAY_SIZE(frames); ++i) {
      if (!left) {
        right_frames[i] = frames[i];
      } else {
        pbl_test_assert_eq(frames[i].size.w, right_frames[i].size.w);
        pbl_test_assert_eq(frames[i].origin.x,
                           PBL_DISPLAY_WIDTH - grect_get_max_x(&right_frames[i]));
      }
    }
    window_deinit(&expandable->dialog.window);
  }
}

PBL_TEST(expandable_dialog, left_hand_dismiss_tutorial) {
  display_orientation_set_left(true);
  ExpandableDialog *expandable_dialog = expandable_dialog_create_with_params(
      "Dismiss First Use", RESOURCE_ID_QUICK_DISMISS,
      "Quickly dismiss all notifications by holding Select for 2 seconds from any notification.",
      gcolor_legible_over(GColorLightGray), GColorLightGray, nullptr,
      RESOURCE_ID_ACTION_BAR_ICON_CHECK, nullptr);
  expandable_dialog_set_header(expandable_dialog, "Quick Dismiss");
  prv_push_and_render_expandable_dialog(expandable_dialog, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
