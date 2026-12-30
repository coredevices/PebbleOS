/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/click.h>
#include <pebble/graphics/ui/click_internal.h>
#include <pebble/graphics/ui/window.h>

PBL_WEAK ButtonId click_recognizer_get_button_id(ClickRecognizerRef recognizer) {
  return 0;
}

PBL_WEAK void click_recognizer_handle_button_up(ClickRecognizer *recognizer) {
  return;
}

PBL_WEAK void click_recognizer_handle_button_down(ClickRecognizer *recognizer) {
  return;
}

PBL_WEAK uint8_t click_number_of_clicks_counted(ClickRecognizerRef recognizer) {
  return 0;
}

PBL_WEAK bool click_recognizer_is_held_down(ClickRecognizerRef recognizer) {
  return false;
}

PBL_WEAK bool click_recognizer_is_repeating(ClickRecognizerRef recognizer) {
  return false;
}

PBL_WEAK void app_click_config_setup_with_window(ClickManager *click_manager, Window *window) {
}
