/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "backlight_color.h"

#ifdef CONFIG_BACKLIGHT_HAS_COLOR

#include "window.h"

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
#include <pebble/ui/time_range_selection_window.h>
#include <pebble/ui/ui.h>

// Same colors as the phone app offers
static const uint32_t s_colors[] = {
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
  BACKLIGHT_COLOR_WARM_WHITE,
  BACKLIGHT_COLOR_WHITE,
};

static const char *s_color_labels[] = {
  pbl_i18n_noop("Red"),  pbl_i18n_noop("Orange"),     pbl_i18n_noop("Yellow"),
  pbl_i18n_noop("Lime"), pbl_i18n_noop("Green"),      pbl_i18n_noop("Cyan"),
  pbl_i18n_noop("Blue"), pbl_i18n_noop("Purple"),     pbl_i18n_noop("Magenta"),
  pbl_i18n_noop("Pink"), pbl_i18n_noop("Warm White"), pbl_i18n_noop("Cool White"),
};

static const char *s_transition_labels[BacklightColorTransitionCount] = {
  [BacklightColorTransition_Instant] = pbl_i18n_noop("Instant"),
  [BacklightColorTransition_Gradual] = pbl_i18n_noop("Gradual"),
  [BacklightColorTransition_Sun] = pbl_i18n_noop("Sun Position"),
};

typedef enum {
  BacklightColorItemDayColor,
  BacklightColorItemNightEnabled,
  BacklightColorItemNightColor,
  BacklightColorItemTransition,
  BacklightColorItemNightHours,
  BacklightColorItemCount,
} BacklightColorItem;

typedef struct {
  SettingsCallbacks callbacks;
  TimeRangeSelectionWindowData hours_window;
  bool hours_window_initialized;
  bool night_color_selected;
  char hours_buffer[24];
} BacklightColorData;

static int prv_color_index(uint32_t color) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_colors); i++) {
    if (s_colors[i] == color) {
      return (int)i;
    }
  }
  // The phone can set any color
  return OPTION_MENU_CHOICE_NONE;
}

static const char *prv_color_label(uint32_t color) {
  const int index = prv_color_index(color);
  return (index == OPTION_MENU_CHOICE_NONE) ? pbl_i18n_noop("Custom") : s_color_labels[index];
}

static void prv_refresh(void) {
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
}

static void prv_color_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  if (data->night_color_selected) {
    backlight_set_night_color(s_colors[selection]);
  } else {
    backlight_set_default_color(s_colors[selection]);
  }
  light_enable_interaction();
  app_window_stack_remove(&option_menu->window, true /* animated */);
  prv_refresh();
}

static void prv_color_menu_push(BacklightColorData *data, bool night) {
  data->night_color_selected = night;
  const uint32_t color = night ? backlight_get_night_color() : backlight_get_default_color();
  const OptionMenuCallbacks callbacks = {
    .select = prv_color_select,
  };
  const char *title = night ? pbl_i18n_noop("Night Color") : pbl_i18n_noop("Color");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, prv_color_index(color),
                            &callbacks, PBL_ARRAY_SIZE(s_colors), true /* icons_enabled */,
                            s_color_labels, data);
}

static void prv_transition_select(OptionMenu *option_menu, int selection, void *context) {
  backlight_set_color_transition((BacklightColorTransition)selection);
  light_enable_interaction();
  app_window_stack_remove(&option_menu->window, true /* animated */);
  prv_refresh();
}

static void prv_transition_menu_push(BacklightColorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_transition_select,
  };
  settings_option_menu_push(pbl_i18n_noop("Transition"), OptionMenuContentType_SingleLine,
                            backlight_get_color_transition(), &callbacks,
                            PBL_ARRAY_SIZE(s_transition_labels), true /* icons_enabled */,
                            s_transition_labels, data);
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
    case BacklightColorItemTransition:
      prv_transition_menu_push(data);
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
    case BacklightColorItemTransition:
      title = pbl_i18n_noop("Transition");
      subtitle = s_transition_labels[backlight_get_color_transition()];
      // The night hours stand in until the phone sends a location
      if (backlight_get_color_transition() == BacklightColorTransition_Sun &&
          !light_has_location()) {
        subtitle = pbl_i18n_noop("Sun: No Location");
      }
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

static void prv_deinit_cb(SettingsCallbacks *context) {
  BacklightColorData *data = (BacklightColorData *)context;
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
