/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "backlight_color.h"

#ifdef CONFIG_BACKLIGHT_HAS_COLOR

#include "backlight_preview.h"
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
#include <pebble/services/light_circadian.h>
#include <pebble/shell/prefs.h>
#include <pebble/ui/dialogs/confirmation_dialog.h>
#include <pebble/ui/time_range_selection_window.h>
#include <pebble/ui/time_selection_window.h>
#include <pebble/ui/ui.h>
#include <resource/resource_ids.auto.h>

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

// In minutes; 0 interpolates from keyframe to keyframe
static const uint8_t s_fade_minutes[] = {0, 15, 30, 60, 120};

static const char *s_fade_labels[PBL_ARRAY_SIZE(s_fade_minutes)] = {
  pbl_i18n_noop("Continuous"), pbl_i18n_noop("15 Minutes"), pbl_i18n_noop("30 Minutes"),
  pbl_i18n_noop("1 Hour"),     pbl_i18n_noop("2 Hours"),
};

typedef enum {
  ColorModeSingle,
  ColorModeDayNight,
  ColorModeCircadian,
  ColorModeCount,
} ColorMode;

static const char *s_mode_labels[ColorModeCount] = {
  [ColorModeSingle] = pbl_i18n_noop("One Color"),
  [ColorModeDayNight] = pbl_i18n_noop("Day and Night"),
  [ColorModeCircadian] = pbl_i18n_noop("Circadian"),
};

// Indexed by BacklightAnchor; a fixed time is picked rather than shown by name
static const char *s_anchor_labels[BacklightAnchorCount] = {
  [BacklightAnchor_Time] = pbl_i18n_noop("Set Time"),
  [BacklightAnchor_Dawn] = pbl_i18n_noop("Dawn"),
  [BacklightAnchor_Sunrise] = pbl_i18n_noop("Sunrise"),
  [BacklightAnchor_Noon] = pbl_i18n_noop("Solar Noon"),
  [BacklightAnchor_Sunset] = pbl_i18n_noop("Sunset"),
  [BacklightAnchor_Dusk] = pbl_i18n_noop("Dusk"),
  [BacklightAnchor_Bedtime] = pbl_i18n_noop("Bedtime"),
  [BacklightAnchor_Wake] = pbl_i18n_noop("Wake Up"),
};

// In steps of BRIGHTNESS_STEP below the usual brightness
static const char *s_brightness_labels[] = {
  pbl_i18n_noop("100%"),
  pbl_i18n_noop("75%"),
  pbl_i18n_noop("50%"),
  pbl_i18n_noop("25%"),
};
#define BRIGHTNESS_STEP 25

// Delete comes last: a lone keyframe cannot be deleted
static const char *s_keyframe_actions[] = {
  pbl_i18n_noop("Change Time"),
  pbl_i18n_noop("Change Color"),
  pbl_i18n_noop("Brightness"),
  pbl_i18n_noop("Delete"),
};

typedef enum {
  KeyframeActionTime,
  KeyframeActionColor,
  KeyframeActionBrightness,
  KeyframeActionDelete,
} KeyframeAction;

typedef enum {
  BacklightColorItemMode,
  BacklightColorItemDayColor,
  BacklightColorItemNightColor,
  BacklightColorItemTransition,
  BacklightColorItemNightHours,
  BacklightColorItemKeyframe,
  BacklightColorItemAddKeyframe,
  BacklightColorItemResetKeyframes,
  BacklightColorItemPreview,
  BacklightColorItemSleepHours,
  BacklightColorItemFade,
} BacklightColorItem;

//! What a color picked from the color menu applies to
typedef enum {
  ColorTargetDay,
  ColorTargetNight,
  ColorTargetKeyframe,
} ColorTarget;

typedef struct {
  SettingsCallbacks callbacks;
  TimeRangeSelectionWindowData hours_window;
  bool hours_window_initialized;
  //! The hours picker sets the sleep hours rather than the night hours
  bool editing_sleep;
  TimeSelectionWindowData time_window;
  bool time_window_initialized;
  ColorTarget color_target;
  uint8_t keyframe;
  //! A new keyframe is only saved once its time has been picked
  bool adding;
  char hours_buffer[48];
  char title_buffer[32];
} BacklightColorData;

static ColorMode prv_mode(void) {
  if (backlight_circadian_is_enabled()) {
    return ColorModeCircadian;
  }
  return backlight_day_night_color_is_enabled() ? ColorModeDayNight : ColorModeSingle;
}

const char *backlight_anchor_label(uint8_t anchor) {
  return s_anchor_labels[anchor];
}

static TimeData prv_time_data(uint16_t minute) {
  return (TimeData){.hour = minute / PBL_MIN_PER_HOUR, .minute = minute % PBL_MIN_PER_HOUR};
}

static uint16_t prv_minute_of(int hour, int minute) {
  return hour * PBL_MIN_PER_HOUR + minute;
}

void backlight_format_minute(char *buffer, size_t size, uint16_t minute) {
  const TimeData time = prv_time_data(minute);
  clock_format_time(buffer, size, time.hour, time.minute, true);
}

static uint16_t prv_keyframe_minute(uint8_t index) {
  const BacklightSunTimes sun = light_get_sun_times();
  return light_circadian_keyframe_minute(backlight_get_circadian(), &sun, index);
}

//! The keyframe `position` rows down the list, which is in the order they happen today
static uint8_t prv_keyframe_at(uint16_t position) {
  const uint8_t count = backlight_get_circadian()->count;
  // Keyframes at the same minute stay in the order they are stored
  uint32_t order[BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES];
  const BacklightSunTimes sun = light_get_sun_times();
  for (uint8_t i = 0; i < count; i++) {
    order[i] = light_circadian_keyframe_minute(backlight_get_circadian(), &sun, i) *
                   BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES +
               i;
  }
  for (uint8_t i = 0; i < count; i++) {
    uint16_t earlier = 0;
    for (uint8_t j = 0; j < count; j++) {
      earlier += (order[j] < order[i]);
    }
    if (earlier == position) {
      return i;
    }
  }
  return 0;
}

//! The item on a row, and for a keyframe row which keyframe it is
static BacklightColorItem prv_item_at(uint16_t row, uint8_t *keyframe) {
  if (row == 0) {
    return BacklightColorItemMode;
  }
  if (prv_mode() != ColorModeCircadian) {
    // The single and day and night rows are in enum order
    return (BacklightColorItem)row;
  }
  const uint8_t count = backlight_get_circadian()->count;
  if (row == 1) {
    return BacklightColorItemPreview;
  }
  if (row == 2) {
    return BacklightColorItemSleepHours;
  }
  if (row == 3) {
    return BacklightColorItemFade;
  }
  uint16_t index = row - 4;
  if (index < count) {
    *keyframe = prv_keyframe_at(index);
    return BacklightColorItemKeyframe;
  }
  index -= count;
  if (count < BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES) {
    if (index == 0) {
      return BacklightColorItemAddKeyframe;
    }
    index--;
  }
  return (index == 0) ? BacklightColorItemResetKeyframes : BacklightColorItemNightHours;
}

static int prv_color_index(uint32_t color) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_colors); i++) {
    if (s_colors[i] == color) {
      return (int)i;
    }
  }
  // The phone can set any color
  return OPTION_MENU_CHOICE_NONE;
}

const char *backlight_color_label(uint32_t color) {
  const int index = prv_color_index(color);
  return (index == OPTION_MENU_CHOICE_NONE) ? pbl_i18n_noop("Custom") : s_color_labels[index];
}

static void prv_refresh(void) {
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
}

static void prv_save_keyframe(uint8_t index, BacklightKeyframe keyframe) {
  BacklightCircadian config = *backlight_get_circadian();
  config.keyframes[index] = keyframe;
  backlight_set_circadian(&config);
}

//! Leaves a menu after its choice has been saved
static void prv_close_menu(OptionMenu *option_menu) {
  light_enable_interaction();
  app_window_stack_remove(&option_menu->window, true /* animated */);
  prv_refresh();
}

static void prv_color_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  switch (data->color_target) {
    case ColorTargetDay:
      backlight_set_default_color(s_colors[selection]);
      break;
    case ColorTargetNight:
      backlight_set_night_color(s_colors[selection]);
      break;
    case ColorTargetKeyframe: {
      BacklightKeyframe keyframe = backlight_get_circadian()->keyframes[data->keyframe];
      keyframe.color = s_colors[selection];
      prv_save_keyframe(data->keyframe, keyframe);
      break;
    }
  }
  prv_close_menu(option_menu);
}

//! Lights the backlight in a color while it is being chosen
static void prv_preview_color(uint32_t color) {
  light_set_color_rgb888(color);
  light_enable_interaction();
}

static void prv_color_highlight(OptionMenu *option_menu, uint16_t new_row, uint16_t old_row,
                                void *context) {
  prv_preview_color(s_colors[new_row]);
}

static void prv_color_menu_unload(OptionMenu *option_menu, void *context) {
  light_set_system_color();
}

static void prv_color_menu_push(BacklightColorData *data, ColorTarget target) {
  data->color_target = target;
  uint32_t color = backlight_get_default_color();
  const char *title = pbl_i18n_noop("Color");
  if (target == ColorTargetNight) {
    color = backlight_get_night_color();
    title = pbl_i18n_noop("Night Color");
  } else if (target == ColorTargetKeyframe) {
    color = backlight_get_circadian()->keyframes[data->keyframe].color;
  }
  const OptionMenuCallbacks callbacks = {
    .select = prv_color_select,
    .selection_will_change = prv_color_highlight,
    .unload = prv_color_menu_unload,
  };
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, prv_color_index(color),
                            &callbacks, PBL_ARRAY_SIZE(s_colors), true /* icons_enabled */,
                            s_color_labels, data);
  prv_preview_color(color);
}

static void prv_mode_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  const ColorMode mode = (ColorMode)selection;
  backlight_circadian_set_enabled(mode == ColorModeCircadian);
  if (mode != ColorModeCircadian) {
    backlight_day_night_color_set_enabled(mode == ColorModeDayNight);
  }
  prv_close_menu(option_menu);
  // Switching between two identical colors would look like it does nothing
  if (mode == ColorModeDayNight && backlight_get_night_color() == backlight_get_default_color()) {
    prv_color_menu_push(data, ColorTargetNight);
  }
}

static void prv_mode_menu_push(BacklightColorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_mode_select,
  };
  settings_option_menu_push(pbl_i18n_noop("Mode"), OptionMenuContentType_SingleLine, prv_mode(),
                            &callbacks, ColorModeCount, true /* icons_enabled */, s_mode_labels,
                            data);
}

static void prv_save_keyframe_time(BacklightColorData *data, BacklightAnchor anchor,
                                   uint16_t minute) {
  BacklightCircadian config = *backlight_get_circadian();
  BacklightKeyframe *keyframe = &config.keyframes[data->keyframe];
  if (data->adding) {
    keyframe->color = BACKLIGHT_COLOR_WARM_WHITE;
    config.count++;
  }
  keyframe->anchor = anchor;
  keyframe->minute = minute;
  backlight_set_circadian(&config);
}

//! A new keyframe goes on to have its color picked
static void prv_finish_adding(BacklightColorData *data) {
  if (data->adding) {
    data->adding = false;
    prv_color_menu_push(data, ColorTargetKeyframe);
  }
}

static void prv_time_complete(TimeSelectionWindowData *window, void *context) {
  BacklightColorData *data = context;
  prv_save_keyframe_time(data, BacklightAnchor_Time,
                         prv_minute_of(window->time_data.hour, window->time_data.minute));
  light_enable_interaction();
  app_window_stack_remove(&window->window, true /* animated */);
  prv_refresh();
  prv_finish_adding(data);
}

static void prv_time_push(BacklightColorData *data) {
  const TimeSelectionWindowConfig config = {
    .label = pbl_i18n_get("Set Time", data),
    .color = shell_prefs_get_theme_highlight_color(),
    .callback = {
      .update = true,
      .complete = prv_time_complete,
      .context = data,
    },
  };
  TimeSelectionWindowData *window = &data->time_window;
  if (data->time_window_initialized) {
    time_selection_window_deinit(window);
  }
  data->time_window_initialized = true;
  time_selection_window_init(window, &config);
  // A new keyframe starts at the current time, an existing one where it falls today
  struct pbl_tm now;
  clock_get_time_tm(&now);
  const uint16_t minute =
      data->adding ? prv_minute_of(now.tm_hour, now.tm_min) : prv_keyframe_minute(data->keyframe);
  window->time_data = prv_time_data(minute);
  app_window_stack_push(&window->window, true /* animated */);
}

static void prv_anchor_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  app_window_stack_remove(&option_menu->window, true /* animated */);
  if (selection == BacklightAnchor_Time) {
    prv_time_push(data);
    return;
  }
  prv_save_keyframe_time(data, (BacklightAnchor)selection, 0);
  light_enable_interaction();
  prv_refresh();
  prv_finish_adding(data);
}

static void prv_anchor_menu_push(BacklightColorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_anchor_select,
  };
  settings_option_menu_push(
      pbl_i18n_noop("Change Time"), OptionMenuContentType_SingleLine,
      data->adding ? OPTION_MENU_CHOICE_NONE
                   : backlight_get_circadian()->keyframes[data->keyframe].anchor,
      &callbacks, BacklightAnchorCount, true /* icons_enabled */, s_anchor_labels, data);
}

static void prv_delete_keyframe(uint8_t index) {
  BacklightCircadian config = *backlight_get_circadian();
  config.count--;
  memmove(&config.keyframes[index], &config.keyframes[index + 1],
          (config.count - index) * sizeof(config.keyframes[0]));
  config.keyframes[config.count] = (BacklightKeyframe){};
  backlight_set_circadian(&config);
}

static void prv_add_keyframe(BacklightColorData *data) {
  data->adding = true;
  data->keyframe = backlight_get_circadian()->count;
  prv_anchor_menu_push(data);
}

static void prv_brightness_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  BacklightKeyframe keyframe = backlight_get_circadian()->keyframes[data->keyframe];
  keyframe.dim = selection * BRIGHTNESS_STEP;
  prv_save_keyframe(data->keyframe, keyframe);
  prv_close_menu(option_menu);
}

static void prv_brightness_menu_push(BacklightColorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_brightness_select,
  };
  settings_option_menu_push(
      pbl_i18n_noop("Brightness"), OptionMenuContentType_SingleLine,
      backlight_get_circadian()->keyframes[data->keyframe].dim / BRIGHTNESS_STEP, &callbacks,
      PBL_ARRAY_SIZE(s_brightness_labels), true /* icons_enabled */, s_brightness_labels, data);
}

static void prv_keyframe_action_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightColorData *data = settings_option_menu_get_context(context);
  app_window_stack_remove(&option_menu->window, true /* animated */);
  switch ((KeyframeAction)selection) {
    case KeyframeActionTime:
      prv_anchor_menu_push(data);
      break;
    case KeyframeActionColor:
      prv_color_menu_push(data, ColorTargetKeyframe);
      break;
    case KeyframeActionBrightness:
      prv_brightness_menu_push(data);
      break;
    case KeyframeActionDelete:
      prv_delete_keyframe(data->keyframe);
      prv_refresh();
      break;
  }
}

static void prv_keyframe_menu_push(BacklightColorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_keyframe_action_select,
  };
  const uint16_t num_actions = (backlight_get_circadian()->count > 1)
                                   ? PBL_ARRAY_SIZE(s_keyframe_actions)
                                   : KeyframeActionDelete;
  settings_option_menu_push(pbl_i18n_noop("Keyframe"), OptionMenuContentType_SingleLine,
                            OPTION_MENU_CHOICE_NONE, &callbacks, num_actions,
                            false /* icons_enabled */, s_keyframe_actions, data);
}

static void prv_transition_select(OptionMenu *option_menu, int selection, void *context) {
  backlight_set_color_transition((BacklightColorTransition)selection);
  prv_close_menu(option_menu);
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

static int prv_fade_index(void) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_fade_minutes); i++) {
    if (s_fade_minutes[i] == backlight_get_circadian()->transition_minutes) {
      return (int)i;
    }
  }
  return OPTION_MENU_CHOICE_NONE;
}

static void prv_fade_select(OptionMenu *option_menu, int selection, void *context) {
  BacklightCircadian config = *backlight_get_circadian();
  config.transition_minutes = s_fade_minutes[selection];
  backlight_set_circadian(&config);
  prv_close_menu(option_menu);
}

static void prv_fade_menu_push(BacklightColorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_fade_select,
  };
  settings_option_menu_push(pbl_i18n_noop("Transition"), OptionMenuContentType_SingleLine,
                            prv_fade_index(), &callbacks, PBL_ARRAY_SIZE(s_fade_minutes),
                            true /* icons_enabled */, s_fade_labels, data);
}

static void prv_hours_complete(TimeRangeSelectionWindowData *window, void *context) {
  BacklightColorData *data = context;
  const uint16_t from = prv_minute_of(window->from.hour, window->from.minute);
  uint16_t to = prv_minute_of(window->to.hour, window->to.minute);
  // An empty range would silently disable the night color
  if (to == from) {
    to = (to + 1) % PBL_MIN_PER_DAY;
  }
  if (data->editing_sleep) {
    BacklightCircadian config = *backlight_get_circadian();
    config.bed_minute = from;
    config.wake_minute = to;
    backlight_set_circadian(&config);
  } else {
    backlight_set_sunset_minute(from);
    backlight_set_sunrise_minute(to);
  }
  app_window_stack_remove(&window->window, true /* animated */);
  prv_refresh();
}

static void prv_hours_push(BacklightColorData *data, bool sleep) {
  const BacklightCircadian *config = backlight_get_circadian();
  const uint16_t from = sleep ? config->bed_minute : backlight_get_sunset_minute();
  const uint16_t to = sleep ? config->wake_minute : backlight_get_sunrise_minute();
  data->editing_sleep = sleep;
  TimeRangeSelectionWindowData *window = &data->hours_window;
  if (data->hours_window_initialized) {
    time_range_selection_window_deinit(window);
  }
  data->hours_window_initialized = true;
  time_range_selection_window_init(window, shell_prefs_get_theme_highlight_color(),
                                   prv_hours_complete, data);
  window->from = prv_time_data(from);
  window->to = prv_time_data(to);
  app_window_stack_push(&window->window, true /* animated */);
}

static void prv_format_hours(char *buffer, size_t size, uint16_t from, uint16_t to) {
  backlight_format_minute(buffer, size, from);
  strncat(buffer, " - ", size - strlen(buffer) - 1);
  const size_t length = strlen(buffer);
  backlight_format_minute(buffer + length, size - length, to);
}

static void prv_reset_confirmed(ClickRecognizerRef recognizer, void *context) {
  BacklightCircadian defaults = BACKLIGHT_CIRCADIAN_DEFAULT;
  // Only the keyframes are reset
  defaults.bed_minute = backlight_get_circadian()->bed_minute;
  defaults.wake_minute = backlight_get_circadian()->wake_minute;
  defaults.transition_minutes = backlight_get_circadian()->transition_minutes;
  backlight_set_circadian(&defaults);
  light_enable_interaction();
  confirmation_dialog_pop((ConfirmationDialog *)context);
  prv_refresh();
}

static void prv_reset_declined(ClickRecognizerRef recognizer, void *context) {
  confirmation_dialog_pop((ConfirmationDialog *)context);
}

static void prv_reset_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_reset_confirmed);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_reset_declined);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_reset_declined);
}

static void prv_reset_push(void) {
  ConfirmationDialog *confirmation_dialog = confirmation_dialog_create("Reset Keyframes");
  Dialog *dialog = confirmation_dialog_get_dialog(confirmation_dialog);
  dialog_set_text(dialog, pbl_i18n_get("Reset keyframes?", confirmation_dialog));
  pbl_i18n_free_all(confirmation_dialog);
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_QUESTION_LARGE);
  confirmation_dialog_set_click_config_provider(confirmation_dialog, prv_reset_click_config);
  app_confirmation_dialog_push(confirmation_dialog);
}

static void prv_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  BacklightColorData *data = (BacklightColorData *)context;
  uint8_t keyframe = 0;
  switch (prv_item_at(row, &keyframe)) {
    case BacklightColorItemMode:
      prv_mode_menu_push(data);
      break;
    case BacklightColorItemDayColor:
      prv_color_menu_push(data, ColorTargetDay);
      break;
    case BacklightColorItemNightColor:
      prv_color_menu_push(data, ColorTargetNight);
      break;
    case BacklightColorItemTransition:
      prv_transition_menu_push(data);
      break;
    case BacklightColorItemNightHours:
      prv_hours_push(data, false /* sleep */);
      break;
    case BacklightColorItemSleepHours:
      prv_hours_push(data, true /* sleep */);
      break;
    case BacklightColorItemFade:
      prv_fade_menu_push(data);
      break;
    case BacklightColorItemKeyframe:
      data->adding = false;
      data->keyframe = keyframe;
      prv_keyframe_menu_push(data);
      break;
    case BacklightColorItemAddKeyframe:
      prv_add_keyframe(data);
      break;
    case BacklightColorItemResetKeyframes:
      prv_reset_push();
      break;
    case BacklightColorItemPreview:
      backlight_preview_push();
      break;
  }
  prv_refresh();
}

static void prv_draw_row_cb(SettingsCallbacks *context, GContext *ctx, const Layer *cell_layer,
                            uint16_t row, bool selected) {
  BacklightColorData *data = (BacklightColorData *)context;
  const char *title = nullptr;
  const char *subtitle = nullptr;
  // Formatted times are shown as they are rather than translated
  const char *formatted_title = nullptr;
  const char *formatted_subtitle = nullptr;
  uint8_t index = 0;
  switch (prv_item_at(row, &index)) {
    case BacklightColorItemMode:
      title = pbl_i18n_noop("Mode");
      subtitle = s_mode_labels[prv_mode()];
      break;
    case BacklightColorItemDayColor:
      title = pbl_i18n_noop("Color");
      subtitle = backlight_color_label(backlight_get_default_color());
      break;
    case BacklightColorItemNightColor:
      title = pbl_i18n_noop("Night Color");
      subtitle = backlight_color_label(backlight_get_night_color());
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
      // Circadian only lists the hours when they stand in for the sun
      title = (prv_mode() == ColorModeCircadian) ? pbl_i18n_noop("Sun: No Location")
                                                 : pbl_i18n_noop("Night Hours");
      prv_format_hours(data->hours_buffer, sizeof(data->hours_buffer),
                       backlight_get_sunset_minute(), backlight_get_sunrise_minute());
      formatted_subtitle = data->hours_buffer;
      break;
    case BacklightColorItemKeyframe: {
      const BacklightCircadian *config = backlight_get_circadian();
      const BacklightKeyframe *keyframe = &config->keyframes[index];
      const BacklightSunTimes sun = light_get_sun_times();
      const uint16_t minute = light_circadian_keyframe_minute(config, &sun, index);
      char time[TIME_STRING_REQUIRED_LENGTH];
      backlight_format_minute(time, sizeof(time), minute);
      // A set time is its own title; the other keyframes name what they follow and say when
      const bool set_time = (keyframe->anchor == BacklightAnchor_Time);
      if (!set_time) {
        title = backlight_anchor_label(keyframe->anchor);
        // Say when the sleep hours have moved a sun keyframe off the sun's own time
        const int shift = light_circadian_keyframe_shift(config, &sun, index);
        if (shift != 0) {
          snprintf(data->title_buffer, sizeof(data->title_buffer), "%s (%s)",
                   (const char *)pbl_i18n_get(title, data),
                   (const char *)pbl_i18n_get(shift > 0 ? "Later" : "Earlier", data));
          formatted_title = data->title_buffer;
          title = nullptr;
        }
      }
      size_t length = 0;
      if (!set_time) {
        length = snprintf(data->hours_buffer, sizeof(data->hours_buffer), "%s, ", time);
      }
      length += snprintf(data->hours_buffer + length, sizeof(data->hours_buffer) - length, "%s",
                         (const char *)pbl_i18n_get(backlight_color_label(keyframe->color), data));
      if (keyframe->dim > 0 && length < sizeof(data->hours_buffer)) {
        snprintf(data->hours_buffer + length, sizeof(data->hours_buffer) - length, " %d%%",
                 100 - keyframe->dim);
      }
      if (set_time) {
        strncpy(data->title_buffer, time, sizeof(data->title_buffer) - 1);
        formatted_title = data->title_buffer;
      }
      formatted_subtitle = data->hours_buffer;
      break;
    }
    case BacklightColorItemFade: {
      title = pbl_i18n_noop("Transition");
      const int fade = prv_fade_index();
      subtitle = (fade == OPTION_MENU_CHOICE_NONE) ? pbl_i18n_noop("Custom") : s_fade_labels[fade];
      break;
    }
    case BacklightColorItemAddKeyframe:
      title = pbl_i18n_noop("Add Keyframe");
      break;
    case BacklightColorItemResetKeyframes:
      title = pbl_i18n_noop("Reset Keyframes");
      break;
    case BacklightColorItemPreview:
      title = pbl_i18n_noop("Preview");
      break;
    case BacklightColorItemSleepHours:
      title = pbl_i18n_noop("Sleep Hours");
      prv_format_hours(data->hours_buffer, sizeof(data->hours_buffer),
                       backlight_get_circadian()->bed_minute,
                       backlight_get_circadian()->wake_minute);
      formatted_subtitle = data->hours_buffer;
      break;
  }
  if (title) {
    formatted_title = pbl_i18n_get(title, data);
  }
  if (subtitle) {
    formatted_subtitle = pbl_i18n_get(subtitle, data);
  }
  menu_cell_basic_draw(ctx, cell_layer, formatted_title, formatted_subtitle, nullptr);
}

static uint16_t prv_num_rows_cb(SettingsCallbacks *context) {
  switch (prv_mode()) {
    case ColorModeSingle:
      return BacklightColorItemDayColor + 1;
    case ColorModeDayNight:
      return BacklightColorItemNightHours + 1;
    default:
      break;
  }
  const uint8_t count = backlight_get_circadian()->count;
  uint16_t rows = 4 + count + 1; // mode, preview, sleep hours, transition, keyframes, reset
  if (count < BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES) {
    rows++;
  }
  // Without a location the solar keyframes are placed from the night hours
  if (!light_has_location()) {
    rows++;
  }
  return rows;
}

static void prv_deinit_cb(SettingsCallbacks *context) {
  BacklightColorData *data = (BacklightColorData *)context;
  if (data->hours_window_initialized) {
    time_range_selection_window_deinit(&data->hours_window);
  }
  if (data->time_window_initialized) {
    time_selection_window_deinit(&data->time_window);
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
