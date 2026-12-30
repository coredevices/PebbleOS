/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/voice/transcription_dialog.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static TranscriptionDialog s_dialog;

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(transcription_dialog) {
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(transcription_dialog) {
}

// Helpers
////////////////////////////////////

// Long enough to be shown at once, without the typing animation
static void prv_show_transcription(void) {
  static char s_text[] = "Running a little late, start without me and save me a seat near the door";
  transcription_dialog_init(&s_dialog);
  transcription_dialog_update_text(&s_dialog, s_text, sizeof(s_text) - 1);
}

static void prv_render(void) {
  Window *window = &s_dialog.e_dialog.dialog.window;
  window_set_on_screen(window, true, true);
  window_render(window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(transcription_dialog, long_text) {
  prv_show_transcription();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(transcription_dialog, long_text_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_show_transcription();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
