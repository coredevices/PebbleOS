/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/graphics/display.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/dialogs/dialog.h>

APPLIB_TYPE_SIZE(Dialog, 0, 640);

void dialog_set_fullscreen(Dialog *dialog, bool is_fullscreen) {
  window_set_fullscreen(&dialog->window, is_fullscreen);
}

void dialog_show_status_bar_layer(Dialog *dialog, bool show_status_layer) {
  dialog->show_status_layer = show_status_layer;
}

void dialog_set_text(Dialog *dialog, const char *text) {
  dialog_set_text_buffer(dialog, nullptr, false);
  uint16_t len = strlen(text);
  dialog->is_buffer_owned = true;
  dialog->buffer = applib_malloc(len + 1);
  strncpy(dialog->buffer, text, len + 1);
  text_layer_set_text(&dialog->text_layer, dialog->buffer);
}

void dialog_set_text_buffer(Dialog *dialog, char *buffer, bool take_ownership) {
  if (dialog->buffer && dialog->is_buffer_owned) {
    applib_free(dialog->buffer);
  }
  dialog->is_buffer_owned = take_ownership;
  dialog->buffer = buffer;
}

void dialog_set_text_color(Dialog *dialog, GColor text_color) {
#if CONFIG_GRAPHICS_DRAW_FORMAT_1BIT
  // Black-and-white dialogs have no colors of their own, so the theme's text color stands
  if (dialog->text_follows_theme) {
    return;
  }
#endif
  dialog->text_color = GRAPHICS_IF_COLOR_ELSE(text_color, GColorBlack);
  dialog->text_follows_theme = false;
  text_layer_set_text_color(&dialog->text_layer, dialog->text_color);
}

void dialog_set_background_color(Dialog *dialog, GColor background_color) {
#if CONFIG_GRAPHICS_DRAW_FORMAT_1BIT
  // Every background is white here, so the dialog keeps following dark mode
  dialog_set_colors_follow_theme(dialog, true /* dimmed */);
#else
  window_set_background_color(&dialog->window,
                              GRAPHICS_IF_COLOR_ELSE(background_color, GColorWhite));
  if (dialog->text_follows_theme) {
    // The icon keeps its own colors on a custom background
    kino_layer_set_invert_colors(&dialog->icon_layer, false);
    // A custom background keeps the default dark text
    dialog_set_text_color(dialog, GColorBlack);
  }
#endif
}

void dialog_set_colors_follow_theme(Dialog *dialog, bool dimmed) {
  window_set_background_color_follows_theme(&dialog->window, dimmed);
  window_set_background_black_when_dark(&dialog->window);
  dialog->text_color = system_theme_get_fg_color();
  dialog->text_follows_theme = true;
  text_layer_set_text_color_follows_theme(&dialog->text_layer);
  kino_layer_set_colors_follow_theme(&dialog->icon_layer);
}

void dialog_set_icon(Dialog *dialog, uint32_t icon_id) {
  if (dialog->icon_id == icon_id) {
    // Why bother destroying and then recreating the same icon?
    // Restart the animation to preserve behavior.
    kino_layer_rewind(&dialog->icon_layer);
    kino_layer_play(&dialog->icon_layer);
    return;
  }

  dialog->icon_id = icon_id;
  if (window_is_loaded(&dialog->window)) {
    kino_layer_set_reel_with_resource(&dialog->icon_layer, icon_id);
  }
}

void dialog_set_icon_animate_direction(Dialog *dialog, DialogIconAnimationDirection direction) {
  dialog->icon_anim_direction = direction;
}

void dialog_set_vibe(Dialog *dialog, bool vibe_on_show) {
  dialog->vibe_on_show = vibe_on_show;
}

void dialog_set_timeout(Dialog *dialog, uint32_t timeout) {
  dialog->timeout = timeout;
}

void dialog_set_callbacks(Dialog *dialog, const DialogCallbacks *callbacks,
                          void *callback_context) {
  if (!callbacks) {
    dialog->callbacks = (DialogCallbacks){};
    return;
  }

  dialog->callbacks = *callbacks;
  dialog->callback_context = callback_context;
}

void dialog_set_destroy_on_pop(Dialog *dialog, bool destroy_on_pop) {
  dialog->destroy_on_pop = destroy_on_pop;
}

void dialog_appear(Dialog *dialog) {
  KinoLayer *icon_layer = &dialog->icon_layer;
  if (kino_layer_get_reel(icon_layer)) {
    kino_layer_play(icon_layer);
  }
}
