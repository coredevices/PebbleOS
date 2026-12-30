/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "backlight_color.h"

#ifdef CONFIG_BACKLIGHT_HAS_COLOR

#include "window.h"

#include <stdio.h>
#include <string.h>

#include <pbl/drivers/backlight.h>
#include <pbl/i18n/i18n.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/apps/system/settings/menu.h>
#include <pebble/apps/system/settings/option_menu.h>
#include <pebble/services/clock.h>
#include <pebble/services/light.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/selection_layer.h>
#include <pebble/ui/time_range_selection_window.h>
#include <pebble/ui/ui.h>

// The phone app's quick picks. Any other color is edited channel by channel
static const uint32_t s_colors[] = {
  BACKLIGHT_COLOR_WARM_WHITE,
  BACKLIGHT_COLOR_WHITE,
  0xFF0000,
  0xFF7F00,
  0xFFFF00,
  0x7FFF00,
  0x00FF00,
  0x00FFFF,
  0x0000FF,
  0x7F00FF,
  0xFF00FF,
  0xFF66CC,
};

static const char *s_color_labels[] = {
  pbl_i18n_noop("Warm White"), pbl_i18n_noop("Cool White"), pbl_i18n_noop("Red"),
  pbl_i18n_noop("Orange"),     pbl_i18n_noop("Yellow"),     pbl_i18n_noop("Lime"),
  pbl_i18n_noop("Green"),      pbl_i18n_noop("Cyan"),       pbl_i18n_noop("Blue"),
  pbl_i18n_noop("Purple"),     pbl_i18n_noop("Magenta"),    pbl_i18n_noop("Pink"),
  pbl_i18n_noop("Custom"),
};

#define CUSTOM_COLOR_INDEX PBL_ARRAY_SIZE(s_colors)
#define CHANNEL_MAX        255
#define CHANNEL_COUNT      3
#define CHANNEL_CELL_WIDTH 58
#define CHANNEL_PADDING    4
#define CHANNEL_LABEL_H    34

static const char *s_channel_labels[CHANNEL_COUNT] = {
  pbl_i18n_noop("Red"),
  pbl_i18n_noop("Green"),
  pbl_i18n_noop("Blue"),
};

typedef enum {
  BacklightColorItemDayColor,
  BacklightColorItemNightEnabled,
  BacklightColorItemNightColor,
  BacklightColorItemNightHours,
  BacklightColorItemCount,
} BacklightColorItem;

typedef struct {
  SettingsCallbacks callbacks;
  TimeRangeSelectionWindowData hours_window;
  bool hours_window_initialized;
  bool night_color_selected;
  Window editor_window;
  bool editor_initialized;
  SelectionLayer channel_layer;
  TextLayer channel_text_layers[CHANNEL_COUNT];
  uint8_t channels[CHANNEL_COUNT];
  char channel_buffer[4];
  char hours_buffer[24];
} BacklightColorData;

static int prv_color_index(uint32_t color) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_colors); i++) {
    if (s_colors[i] == color) {
      return (int)i;
    }
  }
  return (int)CUSTOM_COLOR_INDEX;
}

static const char *prv_color_label(uint32_t color) {
  return s_color_labels[prv_color_index(color)];
}

static void prv_refresh(void) {
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
}

static uint32_t prv_selected_color(const BacklightColorData *data) {
  return data->night_color_selected ? backlight_get_night_color() : backlight_get_default_color();
}

static void prv_save_color(const BacklightColorData *data, uint32_t color) {
  if (data->night_color_selected) {
    backlight_set_night_color(color);
  } else {
    backlight_set_default_color(color);
  }
  light_enable_interaction();
}

static uint32_t prv_edited_color(const BacklightColorData *data) {
  return ((uint32_t)data->channels[0] << 16) | ((uint32_t)data->channels[1] << 8) |
         data->channels[2];
}

static void prv_preview_edited_color(const BacklightColorData *data) {
  light_set_color_rgb888(prv_edited_color(data));
  light_enable_interaction();
}

static char *prv_channel_text(unsigned index, void *context) {
  BacklightColorData *data = context;
  snprintf(data->channel_buffer, sizeof(data->channel_buffer), "%u", data->channels[index]);
  return data->channel_buffer;
}

// Channels wrap like the time pickers do, so either end is a press away from the other
static void prv_channel_increment(unsigned index, void *context) {
  BacklightColorData *data = context;
  data->channels[index]++;
  prv_preview_edited_color(data);
}

static void prv_channel_decrement(unsigned index, void *context) {
  BacklightColorData *data = context;
  data->channels[index]--;
  prv_preview_edited_color(data);
}

static void prv_channel_complete(void *context) {
  BacklightColorData *data = context;
  prv_save_color(data, prv_edited_color(data));
  app_window_stack_remove(&data->editor_window, true /* animated */);
}

static void prv_editor_deinit(BacklightColorData *data) {
  if (!data->editor_initialized) {
    return;
  }
  data->editor_initialized = false;
  selection_layer_deinit(&data->channel_layer);
  for (int i = 0; i < CHANNEL_COUNT; i++) {
    text_layer_deinit(&data->channel_text_layers[i]);
  }
  window_deinit(&data->editor_window);
}

static void prv_custom_color_push(BacklightColorData *data) {
  const uint32_t color = prv_selected_color(data);
  for (int i = 0; i < CHANNEL_COUNT; i++) {
    data->channels[i] = (color >> (16 - 8 * i)) & CHANNEL_MAX;
  }

  prv_editor_deinit(data);
  data->editor_initialized = true;
  Window *window = &data->editor_window;
  window_init(window, WINDOW_NAME("Backlight Custom Color"));

  const int width = CHANNEL_COUNT * CHANNEL_CELL_WIDTH + (CHANNEL_COUNT - 1) * CHANNEL_PADDING;
  const GRect frame =
      GRect((window->layer.bounds.size.w - width) / 2,
            (window->layer.bounds.size.h - selection_layer_default_cell_height()) / 2, width,
            selection_layer_default_cell_height());

  SelectionLayer *channel_layer = &data->channel_layer;
  selection_layer_init(channel_layer, &frame, CHANNEL_COUNT);
  for (int i = 0; i < CHANNEL_COUNT; i++) {
    selection_layer_set_cell_width(channel_layer, i, CHANNEL_CELL_WIDTH);

    TextLayer *text_layer = &data->channel_text_layers[i];
    // The label box takes half of the padding either side, to fit the longest name
    const GRect text_rect = GRect(
        frame.origin.x + i * (CHANNEL_CELL_WIDTH + CHANNEL_PADDING) - CHANNEL_PADDING / 2,
        frame.origin.y - CHANNEL_LABEL_H, CHANNEL_CELL_WIDTH + CHANNEL_PADDING, CHANNEL_LABEL_H);
    text_layer_init_with_parameters(text_layer, &text_rect, pbl_i18n_get(s_channel_labels[i], data),
                                    system_theme_get_font_for_default_size(TextStyleFont_Subtitle),
                                    GColorBlack, GColorClear, GTextAlignmentCenter,
                                    GTextOverflowModeTrailingEllipsis);
    text_layer_set_text_color_follows_theme(text_layer);
    layer_add_child(&window->layer, &text_layer->layer);
  }
  selection_layer_set_cell_padding(channel_layer, CHANNEL_PADDING);
  selection_layer_set_active_bg_color(channel_layer, shell_prefs_get_theme_highlight_color());
  selection_layer_set_inactive_bg_color(channel_layer, GColorDarkGray);
  selection_layer_set_callbacks(channel_layer, data,
                                (SelectionLayerCallbacks){
                                  .get_cell_text = prv_channel_text,
                                  .complete = prv_channel_complete,
                                  .increment = prv_channel_increment,
                                  .decrement = prv_channel_decrement,
                                });
  selection_layer_set_click_config_onto_window(channel_layer, window);
  layer_add_child(&window->layer, &channel_layer->layer);

  app_window_stack_push(window, true /* animated */);
  prv_preview_edited_color(data);
}

static void prv_color_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  if (selection == (int)CUSTOM_COLOR_INDEX) {
    // Push the editor first: the settings menu must not come into view and drop the preview
    prv_custom_color_push(data);
    app_window_stack_remove(&option_menu->window, false /* animated */);
    return;
  }
  app_window_stack_remove(&option_menu->window, true /* animated */);
  prv_save_color(data, s_colors[selection]);
  prv_refresh();
}

static void prv_color_menu_push(BacklightColorData *data, bool night) {
  data->night_color_selected = night;
  const uint32_t color = prv_selected_color(data);
  const OptionMenuCallbacks callbacks = {
    .select = prv_color_select,
  };
  const char *title = night ? pbl_i18n_noop("Night Color") : pbl_i18n_noop("Color");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, prv_color_index(color),
                            &callbacks, PBL_ARRAY_SIZE(s_color_labels), true /* icons_enabled */,
                            s_color_labels, data);
}

static void prv_hours_complete(TimeRangeSelectionWindowData *window, void *context) {
  const uint16_t sunset = window->from.hour * PBL_MIN_PER_HOUR + window->from.minute;
  uint16_t sunrise = window->to.hour * PBL_MIN_PER_HOUR + window->to.minute;
  // An empty range would silently disable the night color
  if (sunrise == sunset) {
    sunrise = (sunrise + 1) % PBL_MIN_PER_DAY;
  }
  backlight_set_sunset_minute(sunset);
  backlight_set_sunrise_minute(sunrise);
  app_window_stack_remove(&window->window, true /* animated */);
  prv_refresh();
}

static void prv_hours_push(BacklightColorData *data) {
  const uint16_t sunset = backlight_get_sunset_minute();
  const uint16_t sunrise = backlight_get_sunrise_minute();
  TimeRangeSelectionWindowData *window = &data->hours_window;
  if (data->hours_window_initialized) {
    time_range_selection_window_deinit(window);
  }
  data->hours_window_initialized = true;
  time_range_selection_window_init(window, shell_prefs_get_theme_highlight_color(),
                                   prv_hours_complete, data);
  window->from.hour = sunset / PBL_MIN_PER_HOUR;
  window->from.minute = sunset % PBL_MIN_PER_HOUR;
  window->to.hour = sunrise / PBL_MIN_PER_HOUR;
  window->to.minute = sunrise % PBL_MIN_PER_HOUR;
  app_window_stack_push(&window->window, true /* animated */);
}

static void prv_format_hours(char *buffer, size_t size) {
  const uint16_t sunset = backlight_get_sunset_minute();
  const uint16_t sunrise = backlight_get_sunrise_minute();
  clock_format_time(buffer, size, sunset / PBL_MIN_PER_HOUR, sunset % PBL_MIN_PER_HOUR, true);
  strncat(buffer, " - ", size - strlen(buffer) - 1);
  const size_t length = strlen(buffer);
  clock_format_time(buffer + length, size - length, sunrise / PBL_MIN_PER_HOUR,
                    sunrise % PBL_MIN_PER_HOUR, true);
}

static void prv_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  BacklightColorData *data = (BacklightColorData *)context;
  switch ((BacklightColorItem)row) {
    case BacklightColorItemDayColor:
      prv_color_menu_push(data, false /* night */);
      break;
    case BacklightColorItemNightEnabled: {
      const bool enable = !backlight_day_night_color_is_enabled();
      backlight_day_night_color_set_enabled(enable);
      // Switching between two identical colors would look like it does nothing
      if (enable && backlight_get_night_color() == backlight_get_default_color()) {
        prv_color_menu_push(data, true /* night */);
      }
      break;
    }
    case BacklightColorItemNightColor:
      prv_color_menu_push(data, true /* night */);
      break;
    case BacklightColorItemNightHours:
      prv_hours_push(data);
      break;
    default:
      break;
  }
  prv_refresh();
}

static void prv_draw_row_cb(SettingsCallbacks *context, GContext *ctx, const Layer *cell_layer,
                            uint16_t row, bool selected) {
  BacklightColorData *data = (BacklightColorData *)context;
  const char *title = nullptr;
  const char *subtitle = nullptr;
  switch ((BacklightColorItem)row) {
    case BacklightColorItemDayColor:
      title = pbl_i18n_noop("Color");
      subtitle = prv_color_label(backlight_get_default_color());
      break;
    case BacklightColorItemNightEnabled:
      title = pbl_i18n_noop("Change at Night");
      subtitle =
          backlight_day_night_color_is_enabled() ? pbl_i18n_noop("On") : pbl_i18n_noop("Off");
      break;
    case BacklightColorItemNightColor:
      title = pbl_i18n_noop("Night Color");
      subtitle = prv_color_label(backlight_get_night_color());
      break;
    case BacklightColorItemNightHours:
      title = pbl_i18n_noop("Night Hours");
      prv_format_hours(data->hours_buffer, sizeof(data->hours_buffer));
      break;
    default:
      return;
  }
  // The formatted hours are not a translation key
  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(title, data),
                       subtitle ? pbl_i18n_get(subtitle, data) : data->hours_buffer, nullptr);
}

static uint16_t prv_num_rows_cb(SettingsCallbacks *context) {
  // The night rows only matter while the color changes at night
  return backlight_day_night_color_is_enabled() ? BacklightColorItemCount
                                                : BacklightColorItemNightColor;
}

// The menu comes back into view when the channel editor closes, however it was left
static void prv_appear_cb(SettingsCallbacks *context) {
  light_set_system_color();
  settings_menu_reload_data(SettingsMenuItemDisplay);
}

static void prv_deinit_cb(SettingsCallbacks *context) {
  BacklightColorData *data = (BacklightColorData *)context;
  prv_editor_deinit(data);
  if (data->hours_window_initialized) {
    time_range_selection_window_deinit(&data->hours_window);
  }
  pbl_i18n_free_all(data);
  app_free(data);
}

void settings_backlight_color_push(void) {
  BacklightColorData *data = app_malloc_check(sizeof(*data));
  *data = (BacklightColorData){};

  data->callbacks = (SettingsCallbacks){
    .appear = prv_appear_cb,
    .deinit = prv_deinit_cb,
    .draw_row = prv_draw_row_cb,
    .select_click = prv_select_click_cb,
    .num_rows = prv_num_rows_cb,
  };

  Window *window = settings_window_create_with_title(
      SettingsMenuItemDisplay, pbl_i18n_noop("Backlight Color"), &data->callbacks);
  app_window_stack_push(window, true /* animated */);
}

#endif // CONFIG_BACKLIGHT_HAS_COLOR
