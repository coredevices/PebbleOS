/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/graphics/text.h>
#include <pebble/process_state/app_state/app_state.h>

// helper macro to avoid source code duplication
// we call this instead of a true function to keep the stack as low as possible as this is
// on a critical path.
#define APP_TEXT_GET_CONTENT_SIZE(text, font, box, overflow_mode, alignment, text_attributes)     \
  do {                                                                                            \
    GContext *ctx = app_state_get_graphics_context();                                             \
    return graphics_text_layout_get_max_used_size(ctx, text, font, box, overflow_mode, alignment, \
                                                  text_attributes);                               \
  } while (0)

GSize app_graphics_text_layout_get_content_size_with_attributes(
    const char *text, GFont const font, const GRect box, const GTextOverflowMode overflow_mode,
    const GTextAlignment alignment, GTextAttributes *text_attributes) {
  APP_TEXT_GET_CONTENT_SIZE(text, font, box, overflow_mode, alignment, text_attributes);
}

GSize app_graphics_text_layout_get_content_size(const char *text, GFont const font, const GRect box,
                                                const GTextOverflowMode overflow_mode,
                                                const GTextAlignment alignment) {
  APP_TEXT_GET_CONTENT_SIZE(text, font, box, overflow_mode, alignment, nullptr);
}
