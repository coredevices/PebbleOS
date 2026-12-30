/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_workout_app_includes.h"

#include <apps/normal/system/workout/dialog.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/shell/prefs.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

uint16_t time_ms(time_t *tloc, uint16_t *out_ms) {
  return 0;
}

static bool s_dark_mode;

bool system_theme_is_dark_mode(void) {
  return s_dark_mode;
}

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(workout_dialog) {
  display_orientation_set_left(false);
  s_dark_mode = false;

  // Setup graphics context
  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  framebuffer_clear(&s_fb);
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
  s_app_state_get_graphics_context = &s_ctx.gcontext;

  // Setup resources
  fake_spi_flash_init(0 /* offset */, 0x1000000 /* length */);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();

  // Setup content indicator
  ContentIndicatorsBuffer *buffer = content_indicator_get_current_buffer();
  content_indicator_init_buffer(buffer);
}

PBL_TEST_TEARDOWN(workout_dialog) {
}

// Tests
//////////////////////

static void prv_render_end_workout(void) {
  WorkoutDialog *workout_dialog = workout_dialog_create("Workout End");
  Dialog *dialog = workout_dialog_get_dialog(workout_dialog);

  dialog_show_status_bar_layer(dialog, true);
  dialog_set_fullscreen(dialog, true);
  dialog_set_text(dialog, "End Workout?");
  dialog_set_background_color(dialog, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  dialog_set_text_color(dialog, GColorBlack);
  dialog_set_icon(dialog, RESOURCE_ID_WORKOUT_APP_END);
  dialog_set_icon_animate_direction(dialog, DialogIconAnimateNone);

  window_set_on_screen(&dialog->window, true, true);
  window_render(&dialog->window, &s_ctx.gcontext);
}

PBL_TEST(workout_dialog, render_end_workout) {
  prv_render_end_workout();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_detected_workout(void) {
  WorkoutDialog *workout_dialog = workout_dialog_create("Workout Detected");
  Dialog *dialog = workout_dialog_get_dialog(workout_dialog);

  dialog_show_status_bar_layer(dialog, true);
  dialog_set_fullscreen(dialog, true);
  dialog_set_background_color(dialog, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  dialog_set_text_color(dialog, GColorBlack);
  dialog_set_icon(dialog, RESOURCE_ID_WORKOUT_APP_DETECTED);
  dialog_set_icon_animate_direction(dialog, DialogIconAnimateNone);

  workout_dialog_set_text(workout_dialog, "Run\nDetected");
  workout_dialog_set_subtext(workout_dialog, "03:42");

  window_set_on_screen(&dialog->window, true, true);
  window_render(&dialog->window, &s_ctx.gcontext);
}

PBL_TEST(workout_dialog, render_detected_workout) {
  prv_render_detected_workout();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_dialog, render_workout_ended) {
  WorkoutDialog *workout_dialog = workout_dialog_create("Workout Ended");
  Dialog *dialog = workout_dialog_get_dialog(workout_dialog);

  dialog_show_status_bar_layer(dialog, true);
  dialog_set_fullscreen(dialog, true);
  dialog_set_background_color(dialog, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  dialog_set_text_color(dialog, GColorBlack);
  dialog_set_icon(dialog, RESOURCE_ID_WORKOUT_APP_DETECTED);
  dialog_set_icon_animate_direction(dialog, DialogIconAnimateNone);

  workout_dialog_set_text(workout_dialog, "Workout\nEnded");
  workout_dialog_set_action_bar_hidden(workout_dialog, true);

  window_set_on_screen(&dialog->window, true, true);
  window_render(&dialog->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_dialog, left_hand_render_end_workout) {
  display_orientation_set_left(true);
  prv_render_end_workout();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_dialog, left_hand_render_detected_workout) {
  display_orientation_set_left(true);
  prv_render_detected_workout();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_dialog, dark_render_detected_workout) {
  s_dark_mode = true;
  prv_render_detected_workout();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_dialog, dark_render_workout_ended) {
  s_dark_mode = true;
  WorkoutDialog *workout_dialog = workout_dialog_create("Workout Ended");
  Dialog *dialog = workout_dialog_get_dialog(workout_dialog);

  dialog_show_status_bar_layer(dialog, true);
  dialog_set_fullscreen(dialog, true);
  dialog_set_background_color(dialog, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  dialog_set_text_color(dialog, GColorBlack);
  dialog_set_icon(dialog, RESOURCE_ID_WORKOUT_APP_END);
  dialog_set_icon_animate_direction(dialog, DialogIconAnimateNone);

  workout_dialog_set_text(workout_dialog, "Workout\nEnded");
  workout_dialog_set_action_bar_hidden(workout_dialog, true);

  window_set_on_screen(&dialog->window, true, true);
  window_render(&dialog->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
