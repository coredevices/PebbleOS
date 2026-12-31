/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "display.h"

#include "backlight_color.h"
#include "content_size.h"
#include "window.h"

#include <stdio.h>
#include <string.h>

#include <pbl/drivers/als.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/fatal.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/apps/system/settings/menu.h>
#include <pebble/apps/system/settings/option_menu.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/resource/language_pack.h>
#include <pebble/services/language_pack.h>
#include <pebble/services/light.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/ui.h>

// Forward decl so the parent menu can push the Backlight submenu.
#ifdef CONFIG_BACKLIGHT
static void prv_backlight_submenu_push(void);
#endif

#ifdef PEBBLE_FREEINK_MENUS
#define FI_LABEL(code, label, table, pool, crc) label,
static const char *const s_menu_names[] = {FI_MENU_ROWS(FI_LABEL)};
#undef FI_LABEL
#else
#define FI_MENU_COUNT 0
#endif

typedef struct SettingsDisplayData {
  SettingsCallbacks callbacks;
  struct pbl_i18n_catalog_info packs[LANGUAGE_PACK_COUNT];
  uint8_t pack_slots[LANGUAGE_PACK_COUNT];
  uint8_t pack_count;
  const char *language_labels[LANGUAGE_PACK_COUNT + 1 + FI_MENU_COUNT];
} SettingsDisplayData;

#ifdef CONFIG_BACKLIGHT
typedef struct SettingsBacklightData {
  SettingsCallbacks callbacks;
#ifdef CONFIG_ALS
  char als_value_buffer[16]; // Buffer for ALS value display
#endif
  char backlight_percent_buffer[16]; // Buffer for backlight percentage display
  AppTimer *update_timer;            // Timer for live updating debug values
#ifdef CONFIG_ALS
  bool als_primed; // Whether we currently hold a pbl_als_prime() ref
#endif
} SettingsBacklightData;
#endif

static void prv_language_menu_select(OptionMenu *option_menu, int selection, void *context) {
  SettingsDisplayData *data = settings_option_menu_get_context((SettingsOptionMenuData *)context);
  ShellLanguage language = ShellLanguageEnglish;
#ifdef PEBBLE_FREEINK_MENUS
  if (selection > 0 && selection <= FI_MENU_COUNT) {
    language = (ShellLanguage)(ShellLanguageBuiltIn + selection - 1);
  }
#endif
  if (selection > FI_MENU_COUNT) {
    const uint8_t slot = data->pack_slots[selection - 1 - FI_MENU_COUNT];
    struct pbl_i18n_catalog_info current;
    const struct pbl_i18n_catalog_info *previous = &data->packs[slot];
    if (!language_pack_get_info(slot, &current) || current.version != previous->version ||
        strcmp(current.locale, previous->locale) != 0) {
      app_window_stack_remove(&option_menu->window, true /* animated */);
      return;
    }
    language = shell_language_for_pack_slot(slot);
  }
  app_window_stack_remove(&option_menu->window, true /* animated */);
  shell_prefs_set_language(language);
}

static void prv_language_menu_push(SettingsDisplayData *data) {
  data->pack_count = 0;
  data->language_labels[0] = "English";
  int selected = 0;
#ifdef PEBBLE_FREEINK_MENUS
  for (int i = 0; i < FI_MENU_COUNT; i++) {
    data->language_labels[1 + i] = s_menu_names[i];
    if (!shell_prefs_get_language_english() &&
        shell_prefs_get_language() == (ShellLanguage)(ShellLanguageBuiltIn + i)) {
      selected = 1 + i;
    }
  }
#endif
  for (uint8_t slot = 0; slot < LANGUAGE_PACK_COUNT; ++slot) {
    struct pbl_i18n_catalog_info *pack = &data->packs[slot];
    const bool valid = language_pack_get_info(slot, pack);
    if (!valid) {
      continue;
    }
    data->pack_slots[data->pack_count] = slot;
    data->language_labels[FI_MENU_COUNT + ++data->pack_count] = pack->name;
    if (!shell_prefs_get_language_english() &&
        shell_prefs_get_language() == shell_language_for_pack_slot(slot)) {
      selected = FI_MENU_COUNT + data->pack_count;
    }
  }
  const uint8_t count = data->pack_count + 1 + FI_MENU_COUNT;
  const OptionMenuCallbacks callbacks = {
    .select = prv_language_menu_select,
  };
  settings_option_menu_push(pbl_i18n_noop("Language"), OptionMenuContentType_SingleLine, selected,
                            &callbacks, count, false /* icons_enabled */, data->language_labels,
                            data);
}

// Text Size
/////////////////////////////

static const char *s_text_size_names[] = {
  [SettingsContentSize_Small] = pbl_i18n_noop("Smaller"),
  [SettingsContentSize_Default] = pbl_i18n_ctx_noop("TextSize", "Default"),
  [SettingsContentSize_Large] = pbl_i18n_noop("Larger"),
};

static void prv_text_size_menu_select(OptionMenu *option_menu, int selection, void *context) {
  system_theme_set_content_size(settings_content_size_to_preferred_size(selection));
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_text_size_menu_push(SettingsDisplayData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_text_size_menu_select,
  };
  /// The option in the Settings app for choosing the text size of the system UI.
  const char *title = pbl_i18n_noop("Text Size");
  const SettingsContentSize index =
      settings_content_size_from_preferred_size(system_theme_get_content_size());
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            SettingsContentSizeCount, true /* icons_enabled */, s_text_size_names,
                            data);
}

#ifdef CONFIG_BACKLIGHT
// Intensity Settings
/////////////////////////////

static const uint32_t s_intensity_values[] = {10, 25, 50, 100};

static const char *s_intensity_labels[] = {
  pbl_i18n_noop("Low"), pbl_i18n_noop("Medium"), pbl_i18n_noop("High"), pbl_i18n_noop("Blinding")
};

#define BACKLIGHT_SCALE_GRANULARITY 5
// Normalize the result from light get brightness as it sometimes
// will round down/up by a %
static uint8_t prv_get_scaled_brightness(void) {
  return BACKLIGHT_SCALE_GRANULARITY *
         PBL_DIV_ROUND_UP(backlight_get_intensity(), BACKLIGHT_SCALE_GRANULARITY);
}

static int prv_intensity_get_selection_index() {
  const uint8_t intensity = prv_get_scaled_brightness();
  for (int i = 0; i < (int)PBL_ARRAY_SIZE(s_intensity_values); i++) {
    if (s_intensity_values[i] == intensity) {
      return i;
    }
  }
  return 0;
}

static void prv_intensity_menu_select(OptionMenu *option_menu, int selection, void *context) {
  backlight_set_intensity(s_intensity_values[selection]);
  app_window_stack_remove(&option_menu->window, true /*animated*/);
}

static void prv_intensity_menu_push(SettingsBacklightData *data) {
  const int index = prv_intensity_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_intensity_menu_select,
  };
  const char *title = PBL_IF_RECT_ELSE(pbl_i18n_noop("INTENSITY"), pbl_i18n_noop("Intensity"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_intensity_labels), true /* icons_enabled */,
                            s_intensity_labels, data);
}
#endif // CONFIG_BACKLIGHT

#ifdef CONFIG_ORIENTATION_MANAGER
// Orientation Settings
/////////////////////////////
static const char *s_display_orientation_labels[] = {
  pbl_i18n_ctx_noop("Orientation", "Default"),
  pbl_i18n_noop("Left-Handed"),
};

static int prv_display_orientation_get_selection_index() {
  return display_orientation_is_left() ? 1 : 0;
}

static void prv_display_orientation_menu_select(OptionMenu *option_menu, int selection,
                                                void *context) {
  if (prv_display_orientation_get_selection_index() == selection) {
    // No change
    app_window_stack_remove(&option_menu->window, true /* animated */);
    return;
  }

  display_orientation_set_left(!display_orientation_is_left());
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_display_orientation_menu_push(SettingsDisplayData *data) {
  const int index = prv_display_orientation_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_display_orientation_menu_select,
  };

  const char *title = pbl_i18n_noop("Orientation");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_display_orientation_labels), true,
                            s_display_orientation_labels, data);
}
#endif

#ifdef CONFIG_BACKLIGHT
// Timeout Settings
/////////////////////////////

static const uint32_t s_timeout_values[] = {3000, 5000, 8000};

static const char *s_timeout_labels[] = {
  pbl_i18n_noop("3 Seconds"), pbl_i18n_noop("5 Seconds"), pbl_i18n_noop("8 Seconds")
};

static int prv_timeout_get_selection_index() {
  uint32_t timeout_ms = backlight_get_timeout_ms();
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_timeout_values); i++) {
    if (s_timeout_values[i] == timeout_ms) {
      return i;
    }
  }
  return 0;
}

static void prv_timeout_menu_select(OptionMenu *option_menu, int selection, void *context) {
  backlight_set_timeout_ms(s_timeout_values[selection]);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_timeout_menu_push(SettingsBacklightData *data) {
  int index = prv_timeout_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_timeout_menu_select,
  };
  const char *title = PBL_IF_RECT_ELSE(pbl_i18n_noop("TIMEOUT"), pbl_i18n_noop("Timeout"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_timeout_labels), true /* icons_enabled */,
                            s_timeout_labels, data);
}

// Touch Wake Settings
/////////////////////////////
#ifdef CONFIG_TOUCH
static const char *s_touch_wake_labels[] = {
  [BacklightTouchWake_DoubleTap] = pbl_i18n_noop("Double Tap"),
  [BacklightTouchWake_Tap] = pbl_i18n_noop("Tap"),
  [BacklightTouchWake_Off] = pbl_i18n_ctx_noop("TouchWake", "Off"),
};

static void prv_touch_wake_menu_select(OptionMenu *option_menu, int selection, void *context) {
  backlight_set_touch_wake((BacklightTouchWake)selection);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_touch_wake_menu_push(SettingsBacklightData *data) {
  const int index = (int)backlight_get_touch_wake();
  const OptionMenuCallbacks callbacks = {
    .select = prv_touch_wake_menu_select,
  };
  const char *title =
      PBL_IF_RECT_ELSE(pbl_i18n_noop("WAKE ON TOUCH"), pbl_i18n_noop("Wake on touch"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_touch_wake_labels), true /* icons_enabled */,
                            s_touch_wake_labels, data);
}
#endif

// Dynamic Backlight Settings
/////////////////////////////
#ifdef CONFIG_DYNAMIC_BACKLIGHT
static const char *s_dynamic_mode_labels[BacklightDynamicModeCount] = {
  [BacklightDynamicMode_Off] = pbl_i18n_ctx_noop("DynBacklight", "Off"),
  [BacklightDynamicMode_Bright] = pbl_i18n_noop("Bright"),
  [BacklightDynamicMode_Standard] = pbl_i18n_noop("Standard"),
  [BacklightDynamicMode_Dim] = pbl_i18n_noop("Dim"),
};

static void prv_dynamic_mode_menu_select(OptionMenu *option_menu, int selection, void *context) {
  light_set_dynamic_mode((BacklightDynamicMode)selection);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_dynamic_mode_menu_push(SettingsBacklightData *data) {
  const int index = (int)backlight_get_dynamic_mode();
  const OptionMenuCallbacks callbacks = {
    .select = prv_dynamic_mode_menu_select,
  };
  const char *title =
      PBL_IF_RECT_ELSE(pbl_i18n_noop("DYNAMIC BACKLIGHT"), pbl_i18n_noop("Dynamic Backlight"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_dynamic_mode_labels), true /* icons_enabled */,
                            s_dynamic_mode_labels, data);
}
#endif

// Backlight Preset Settings
/////////////////////////////
static const char *s_backlight_preset_labels[BacklightPresetCount] = {
  [BacklightPreset_MaxBrightness] = pbl_i18n_noop("Max Brightness"),
  [BacklightPreset_Standard] = pbl_i18n_noop("Standard"),
  [BacklightPreset_BatterySaver] = pbl_i18n_noop("Battery Saver"),
  [BacklightPreset_Advanced] = pbl_i18n_noop("Advanced"),
};

static void prv_preset_menu_select(OptionMenu *option_menu, int selection, void *context) {
  backlight_set_preset((BacklightPreset)selection);
  if (selection != BacklightPreset_Advanced) {
    // Briefly turn the light on so the user sees the new preset's brightness.
    light_enable_interaction();
  }
  // Selecting (or leaving) Advanced adds/removes the Backlight Settings row.
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_preset_menu_push(SettingsDisplayData *data) {
  const int index = (int)backlight_get_preset();
  const OptionMenuCallbacks callbacks = {
    .select = prv_preset_menu_select,
  };
  const char *title = PBL_IF_RECT_ELSE(pbl_i18n_noop("BACKLIGHT"), pbl_i18n_noop("Backlight"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_backlight_preset_labels), true /* icons_enabled */,
                            s_backlight_preset_labels, data);
}
#endif // CONFIG_BACKLIGHT

// Legacy App Mode Settings (Obelix only)
/////////////////////////////
#ifdef CONFIG_APP_SCALING
static const char *s_legacy_app_mode_labels[] = {
  pbl_i18n_noop("Centered"), pbl_i18n_noop("Scaled (Nearest)"), pbl_i18n_noop("Scaled (Bilinear)")
};

static void prv_legacy_app_mode_menu_select(OptionMenu *option_menu, int selection, void *context) {
  shell_prefs_set_legacy_app_render_mode((LegacyAppRenderMode)selection);
  app_window_stack_remove(&option_menu->window, true /*animated*/);
}

static void prv_legacy_app_mode_menu_push(SettingsDisplayData *data) {
  const int index = (int)shell_prefs_get_legacy_app_render_mode();
  const OptionMenuCallbacks callbacks = {
    .select = prv_legacy_app_mode_menu_select,
  };
  const char *title = pbl_i18n_noop("Legacy App Display");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_legacy_app_mode_labels), false /* icons_enabled */,
                            s_legacy_app_mode_labels, data);
}
#endif

#ifdef CONFIG_BACKLIGHT
// Backlight submenu
//////////////////////////////////////////////////////////////////////////////

enum SettingsBacklightItem {
  SettingsBacklightMode,
#ifdef CONFIG_ALS
  SettingsBacklightAmbientSensor,
#endif
#ifdef CONFIG_DYNAMIC_BACKLIGHT
  SettingsBacklightDynamicIntensity,
#endif
  SettingsBacklightIntensity,
#ifdef CONFIG_SENSOR_ACCEL
  SettingsBacklightMotionWake,
#endif
#ifdef CONFIG_TOUCH
  SettingsBacklightTouchWake,
#endif
  SettingsBacklightTimeout,
  NumSettingsBacklightItems
};

static bool prv_backlight_item_is_visible(uint16_t item) {
  switch (item) {
    case SettingsBacklightMode:
    case SettingsBacklightTimeout:
      // Always shown, even when the backlight is off.
      return true;
#ifdef CONFIG_TOUCH
    // The wake-on-touch row is only relevant when global touch is enabled.
    // It gets hidden dynamically (not just gated at compile time) so users
    // don't see a dangling backlight option that can't do anything.
    case SettingsBacklightTouchWake:
      return backlight_is_enabled() && touch_is_globally_enabled();
#endif
    default:
      return backlight_is_enabled();
  }
}

static uint16_t prv_backlight_item_from_row(uint16_t row) {
  uint16_t visible_row = 0;
  for (uint16_t item = 0; item < NumSettingsBacklightItems; item++) {
    if (!prv_backlight_item_is_visible(item)) {
      continue;
    }
    if (visible_row == row) {
      return item;
    }
    visible_row++;
  }
  pbl_panic();
}

static void prv_backlight_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  SettingsBacklightData *data = (SettingsBacklightData *)context;
  switch (prv_backlight_item_from_row(row)) {
    case SettingsBacklightMode:
      light_toggle_enabled();
      break;
#ifdef CONFIG_SENSOR_ACCEL
    case SettingsBacklightMotionWake:
      backlight_set_motion_enabled(!backlight_is_motion_enabled());
      break;
#endif
#ifdef CONFIG_TOUCH
    case SettingsBacklightTouchWake:
      prv_touch_wake_menu_push(data);
      break;
#endif
#ifdef CONFIG_ALS
    case SettingsBacklightAmbientSensor:
      light_toggle_ambient_sensor_enabled();
      break;
#endif
#ifdef CONFIG_DYNAMIC_BACKLIGHT
    case SettingsBacklightDynamicIntensity:
      prv_dynamic_mode_menu_push(data);
      break;
#endif
    case SettingsBacklightIntensity:
      prv_intensity_menu_push(data);
      break;
    case SettingsBacklightTimeout:
      prv_timeout_menu_push(data);
      break;
    default:
      pbl_panic();
  }
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
}

static void prv_backlight_draw_row_cb(SettingsCallbacks *context, GContext *ctx,
                                      const Layer *cell_layer, uint16_t row, bool selected) {
  SettingsBacklightData *data = (SettingsBacklightData *)context;
  const char *title = nullptr;
  const char *subtitle = nullptr;
  switch (prv_backlight_item_from_row(row)) {
    case SettingsBacklightMode:
      title = pbl_i18n_noop("Backlight");
      if (backlight_is_enabled()) {
#ifdef CONFIG_DYNAMIC_BACKLIGHT
        if (backlight_is_dynamic_intensity_enabled()) {
          uint8_t current_percent = light_get_current_brightness_percent();
          snprintf(data->backlight_percent_buffer, sizeof(data->backlight_percent_buffer),
                   pbl_i18n_get("On - %d%%", data), (int)current_percent);
          subtitle = data->backlight_percent_buffer;
        } else {
          subtitle = pbl_i18n_ctx_noop("DeviceState", "On");
        }
#else
        subtitle = pbl_i18n_ctx_noop("DeviceState", "On");
#endif
      } else {
        subtitle = pbl_i18n_ctx_noop("DeviceState", "Off");
      }
      break;
#ifdef CONFIG_SENSOR_ACCEL
    case SettingsBacklightMotionWake:
      title = pbl_i18n_noop("Wake on motion");
      subtitle = backlight_is_motion_enabled() ? pbl_i18n_noop("On") : pbl_i18n_noop("Off");
      break;
#endif
#ifdef CONFIG_TOUCH
    case SettingsBacklightTouchWake:
      title = pbl_i18n_noop("Wake on touch");
      subtitle = s_touch_wake_labels[backlight_get_touch_wake()];
      break;
#endif
#ifdef CONFIG_ALS
    case SettingsBacklightAmbientSensor:
      title = pbl_i18n_noop("Ambient Sensor");
      if (backlight_is_ambient_sensor_enabled()) {
        uint32_t als_value = light_get_ambient_gate_lux();
        snprintf(data->als_value_buffer, sizeof(data->als_value_buffer),
                 pbl_i18n_get("On (%d)", data), (int)als_value);
        subtitle = data->als_value_buffer;
      } else {
        subtitle = pbl_i18n_ctx_noop("DeviceState", "Off");
      }
      break;
#endif
#ifdef CONFIG_DYNAMIC_BACKLIGHT
    case SettingsBacklightDynamicIntensity:
      title = pbl_i18n_noop("Dynamic Backlight");
      subtitle = s_dynamic_mode_labels[backlight_get_dynamic_mode()];
      break;
#endif
    case SettingsBacklightIntensity:
#ifdef CONFIG_DYNAMIC_BACKLIGHT
      title = backlight_is_dynamic_intensity_enabled() ? pbl_i18n_noop("Max Intensity")
                                                       : pbl_i18n_noop("Intensity");
#else
      title = pbl_i18n_noop("Intensity");
#endif
      subtitle = s_intensity_labels[prv_intensity_get_selection_index()];
      break;
    case SettingsBacklightTimeout:
      title = pbl_i18n_noop("Timeout");
      subtitle = s_timeout_labels[prv_timeout_get_selection_index()];
      break;
    default:
      pbl_panic();
  }
  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(title, data), pbl_i18n_get(subtitle, data),
                       nullptr);
}

static uint16_t prv_backlight_num_rows_cb(SettingsCallbacks *context) {
  uint16_t rows = 0;
  for (uint16_t item = 0; item < NumSettingsBacklightItems; item++) {
    if (prv_backlight_item_is_visible(item)) {
      rows++;
    }
  }
  return rows;
}

// Timer refresh while the Backlight submenu is visible — lets us live-update
// the ALS reading and the dynamic-backlight percentage subtitle.
#define UPDATE_INTERVAL_MS 500
static void prv_backlight_update_timer_cb(void *context) {
  SettingsBacklightData *data = (SettingsBacklightData *)context;
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
  data->update_timer = app_timer_register(UPDATE_INTERVAL_MS, prv_backlight_update_timer_cb, data);
}

static void prv_backlight_appear_cb(SettingsCallbacks *context) {
  SettingsBacklightData *data = (SettingsBacklightData *)context;
  if (!data->update_timer) {
    data->update_timer =
        app_timer_register(UPDATE_INTERVAL_MS, prv_backlight_update_timer_cb, data);
  }
#ifdef CONFIG_ALS
  // Hold the ALS in continuous mode while this submenu is visible so the
  // 500 ms refresh tick doesn't pay a full integration time per read.
  if (!data->als_primed) {
    pbl_als_prime(ALS);
    data->als_primed = true;
  }
#endif
}

static void prv_backlight_hide_cb(SettingsCallbacks *context) {
  SettingsBacklightData *data = (SettingsBacklightData *)context;
  if (data->update_timer) {
    app_timer_cancel(data->update_timer);
    data->update_timer = nullptr;
  }
#ifdef CONFIG_ALS
  if (data->als_primed) {
    pbl_als_release(ALS);
    data->als_primed = false;
  }
#endif
}

static void prv_backlight_deinit_cb(SettingsCallbacks *context) {
  SettingsBacklightData *data = (SettingsBacklightData *)context;
  if (data->update_timer) {
    app_timer_cancel(data->update_timer);
    data->update_timer = nullptr;
  }
#ifdef CONFIG_ALS
  if (data->als_primed) {
    pbl_als_release(ALS);
    data->als_primed = false;
  }
#endif
  pbl_i18n_free_all(data);
  app_free(data);
}

static void prv_backlight_submenu_push(void) {
  SettingsBacklightData *data = app_malloc_check(sizeof(*data));
  *data = (SettingsBacklightData){};

  data->callbacks = (SettingsCallbacks){
    .deinit = prv_backlight_deinit_cb,
    .draw_row = prv_backlight_draw_row_cb,
    .select_click = prv_backlight_select_click_cb,
    .num_rows = prv_backlight_num_rows_cb,
    .appear = prv_backlight_appear_cb,
    .hide = prv_backlight_hide_cb,
  };

  const char *title = pbl_i18n_noop("Backlight Settings");
  Window *window =
      settings_window_create_with_title(SettingsMenuItemDisplay, title, &data->callbacks);
  app_window_stack_push(window, true /* animated */);
}
#endif // CONFIG_BACKLIGHT

// Touch submenu
//////////////////////////////////////////////////////////////////////////////

#ifdef CONFIG_TOUCH
typedef struct SettingsTouchData {
  SettingsCallbacks callbacks;
} SettingsTouchData;

// Touch Navigation needs the touchscreen, and the items after it need Touch Navigation. Items
// without effect are hidden.
enum SettingsTouchItem {
  SettingsTouchEnabled,
  SettingsTouchNavigation,
#ifdef CONFIG_HAPTICS
  SettingsTouchHaptics,
#endif
  SettingsTouchNotifications,
  NumSettingsTouchItems
};

static uint16_t prv_touch_num_rows_cb(SettingsCallbacks *context) {
  if (!touch_is_globally_enabled()) {
    return SettingsTouchEnabled + 1;
  }
  if (!touch_navigation_menu_is_enabled()) {
    return SettingsTouchNavigation + 1;
  }
  return NumSettingsTouchItems;
}

#define TOUCH_HINT_VERTICAL_MARGIN_PX (4)

static const char *prv_touch_get_hint(SettingsTouchData *data) {
  return touch_is_globally_enabled()
             ? pbl_i18n_get("Enable touch navigation to see available options", data)
             : pbl_i18n_get("Enable touchscreen to see available options", data);
}

static GRect prv_touch_get_hint_box(void) {
  const int16_t inset = menu_cell_basic_horizontal_inset() * 3;
  return GRect(inset, TOUCH_HINT_VERTICAL_MARGIN_PX, PBL_DISPLAY_WIDTH - inset * 2,
               PBL_DISPLAY_HEIGHT);
}

// The hint takes the place of the hidden rows, below the last visible one.
static int16_t prv_touch_get_hint_height(SettingsTouchData *data, uint16_t row) {
  const uint16_t num_rows = prv_touch_num_rows_cb(&data->callbacks);
  if (num_rows == NumSettingsTouchItems || row != num_rows - 1) {
    return 0;
  }
  const GSize size = graphics_text_layout_get_max_used_size(
      graphics_context_get_current_context(), prv_touch_get_hint(data),
      system_theme_get_font(TextStyleFont_MenuCellSubtitle), prv_touch_get_hint_box(),
      GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
  return size.h + TOUCH_HINT_VERTICAL_MARGIN_PX * 2;
}

static void prv_touch_draw_hint(SettingsTouchData *data, GContext *ctx, const GRect *cell_bounds,
                                int16_t hint_height) {
  const GRect bounds = GRect(cell_bounds->origin.x, cell_bounds->size.h - hint_height,
                             cell_bounds->size.w, hint_height);
  // The hint is not part of the row's highlight.
  graphics_context_set_fill_color(ctx, system_theme_get_bg_color());
  graphics_fill_rect(ctx, &bounds);

  GRect box = prv_touch_get_hint_box();
  box.origin.y += bounds.origin.y;
  box.size.h = hint_height;
  graphics_context_set_text_color(ctx, system_theme_get_fg_color());
  graphics_draw_text(ctx, prv_touch_get_hint(data),
                     system_theme_get_font(TextStyleFont_MenuCellSubtitle), box,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
}

static int16_t prv_touch_row_height_cb(SettingsCallbacks *context, uint16_t row, bool is_selected) {
  const int16_t height = PBL_IF_RECT_ELSE(menu_cell_basic_cell_height(),
                                          is_selected ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                                                      : MENU_CELL_ROUND_UNFOCUSED_TALL_CELL_HEIGHT);
  return height + prv_touch_get_hint_height((SettingsTouchData *)context, row);
}

static void prv_touch_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  switch (row) {
    case SettingsTouchEnabled:
      // The global touch kill switch:
      // off = sensor down, events dropped, nothing touch-driven anywhere.
      touch_set_globally_enabled(!touch_is_globally_enabled());
      break;
    case SettingsTouchNavigation:
      touch_set_navigation_menu_enabled(!touch_navigation_menu_is_enabled());
      break;
#ifdef CONFIG_HAPTICS
    case SettingsTouchHaptics:
      touch_set_haptics_enabled(!touch_haptics_is_enabled());
      break;
#endif
    case SettingsTouchNotifications:
      touch_set_navigation_notifications_enabled(!touch_navigation_notifications_is_enabled());
      break;
    default:
      pbl_panic();
  }
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
}

static void prv_touch_draw_row_cb(SettingsCallbacks *context, GContext *ctx,
                                  const Layer *cell_layer, uint16_t row, bool selected) {
  SettingsTouchData *data = (SettingsTouchData *)context;
  const char *title = nullptr;
  bool enabled = false;
  switch (row) {
    case SettingsTouchEnabled:
      title = pbl_i18n_noop("Touchscreen");
      enabled = touch_is_globally_enabled();
      break;
    case SettingsTouchNavigation:
      title = pbl_i18n_noop("Touch Navigation");
      enabled = touch_navigation_menu_is_enabled();
      break;
#ifdef CONFIG_HAPTICS
    case SettingsTouchHaptics:
      title = pbl_i18n_noop("Touch Haptics");
      enabled = touch_haptics_is_enabled();
      break;
#endif
    case SettingsTouchNotifications:
      title = pbl_i18n_noop("Touch on Notifications");
      enabled = touch_navigation_notifications_is_enabled();
      break;
    default:
      pbl_panic();
  }
  const char *subtitle = enabled ? pbl_i18n_noop("On") : pbl_i18n_noop("Off");
  const int16_t hint_height = prv_touch_get_hint_height(data, row);
  ((Layer *)cell_layer)->bounds.size.h -= hint_height;
  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(title, data), pbl_i18n_get(subtitle, data),
                       nullptr);
  ((Layer *)cell_layer)->bounds.size.h += hint_height;
  if (hint_height) {
    prv_touch_draw_hint(data, ctx, &cell_layer->bounds, hint_height);
  }
}

static void prv_touch_deinit_cb(SettingsCallbacks *context) {
  SettingsTouchData *data = (SettingsTouchData *)context;
  pbl_i18n_free_all(data);
  app_free(data);
}

static void prv_touch_submenu_push(void) {
  SettingsTouchData *data = app_malloc_check(sizeof(*data));
  *data = (SettingsTouchData){};

  data->callbacks = (SettingsCallbacks){
    .deinit = prv_touch_deinit_cb,
    .draw_row = prv_touch_draw_row_cb,
    .select_click = prv_touch_select_click_cb,
    .num_rows = prv_touch_num_rows_cb,
    .row_height = prv_touch_row_height_cb,
  };

  const char *title = pbl_i18n_noop("Touch Settings");
  Window *window =
      settings_window_create_with_title(SettingsMenuItemDisplay, title, &data->callbacks);
  app_window_stack_push(window, true /* animated */);
}
#endif

// Display top-level menu
//////////////////////////////////////////////////////////////////////////////

enum SettingsDisplayItem {
#ifdef CONFIG_BACKLIGHT
  SettingsDisplayBacklight,
  SettingsDisplayBacklightSettings,
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  SettingsDisplayBacklightColor,
#endif
#endif
#ifdef CONFIG_TOUCH
  SettingsDisplayTouch,
#endif
#ifdef CONFIG_ORIENTATION_MANAGER
  SettingsDisplayOrientation,
#endif
  SettingsDisplayTextSize,
  SettingsDisplayLanguage,
#ifdef CONFIG_APP_SCALING
  SettingsDisplayLegacyAppMode,
#endif
  NumSettingsDisplayItems
};

static bool prv_display_item_is_visible(uint16_t item) {
#ifdef CONFIG_BACKLIGHT
  // The full backlight submenu only shows for the Advanced backlight mode;
  // the presets cover everything it contains.
  if (item == SettingsDisplayBacklightSettings) {
    return backlight_get_preset() == BacklightPreset_Advanced;
  }
#endif
  return true;
}

static uint16_t prv_display_item_from_row(uint16_t row) {
  uint16_t visible_row = 0;
  for (uint16_t item = 0; item < NumSettingsDisplayItems; item++) {
    if (!prv_display_item_is_visible(item)) {
      continue;
    }
    if (visible_row == row) {
      return item;
    }
    visible_row++;
  }
  pbl_panic();
}

static void prv_display_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  switch (prv_display_item_from_row(row)) {
#ifdef CONFIG_BACKLIGHT
    case SettingsDisplayBacklight:
      prv_preset_menu_push((SettingsDisplayData *)context);
      break;
    case SettingsDisplayBacklightSettings:
      prv_backlight_submenu_push();
      break;
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
    case SettingsDisplayBacklightColor:
      settings_backlight_color_push();
      break;
#endif
#endif
#ifdef CONFIG_TOUCH
    case SettingsDisplayTouch:
      prv_touch_submenu_push();
      break;
#endif
#ifdef CONFIG_ORIENTATION_MANAGER
    case SettingsDisplayOrientation:
      prv_display_orientation_menu_push((SettingsDisplayData *)context);
      break;
#endif
    case SettingsDisplayTextSize:
      prv_text_size_menu_push((SettingsDisplayData *)context);
      break;
    case SettingsDisplayLanguage:
      prv_language_menu_push((SettingsDisplayData *)context);
      break;
#ifdef CONFIG_APP_SCALING
    case SettingsDisplayLegacyAppMode:
      prv_legacy_app_mode_menu_push((SettingsDisplayData *)context);
      break;
#endif
    default:
      pbl_panic();
  }
  settings_menu_reload_data(SettingsMenuItemDisplay);
  settings_menu_mark_dirty(SettingsMenuItemDisplay);
}

static void prv_display_draw_row_cb(SettingsCallbacks *context, GContext *ctx,
                                    const Layer *cell_layer, uint16_t row, bool selected) {
  SettingsDisplayData *data = (SettingsDisplayData *)context;
  const char *title = nullptr;
  const char *subtitle = nullptr;
  switch (prv_display_item_from_row(row)) {
#ifdef CONFIG_BACKLIGHT
    case SettingsDisplayBacklight:
      title = pbl_i18n_noop("Backlight");
      subtitle = backlight_is_enabled() ? s_backlight_preset_labels[backlight_get_preset()]
                                        : pbl_i18n_ctx_noop("DeviceState", "Off");
      break;
    case SettingsDisplayBacklightSettings:
      title = pbl_i18n_noop("Backlight Settings");
      break;
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
    case SettingsDisplayBacklightColor:
      title = pbl_i18n_noop("Backlight Color");
      break;
#endif
#endif
#ifdef CONFIG_TOUCH
    case SettingsDisplayTouch:
      title = pbl_i18n_noop("Touch Settings");
      break;
#endif
#ifdef CONFIG_ORIENTATION_MANAGER
    case SettingsDisplayOrientation:
      title = pbl_i18n_noop("Orientation");
      subtitle = s_display_orientation_labels[prv_display_orientation_get_selection_index()];
      break;
#endif
    case SettingsDisplayTextSize: {
      /// String within Settings->Display that describes the text font size
      title = pbl_i18n_noop("Text Size");
      const SettingsContentSize index =
          settings_content_size_from_preferred_size(system_theme_get_content_size());
      subtitle = (index < SettingsContentSizeCount) ? s_text_size_names[index] : "";
      break;
    }
    case SettingsDisplayLanguage:
      title = pbl_i18n_noop("Language");
      subtitle = pbl_i18n_get_lang_name();
      break;
#ifdef CONFIG_APP_SCALING
    case SettingsDisplayLegacyAppMode:
      title = pbl_i18n_noop("Legacy Apps");
      subtitle = s_legacy_app_mode_labels[shell_prefs_get_legacy_app_render_mode()];
      break;
#endif
    default:
      pbl_panic();
  }
  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(title, data), pbl_i18n_get(subtitle, data),
                       nullptr);
}

static uint16_t prv_display_num_rows_cb(SettingsCallbacks *context) {
  uint16_t rows = 0;
  for (uint16_t item = 0; item < NumSettingsDisplayItems; item++) {
    if (prv_display_item_is_visible(item)) {
      rows++;
    }
  }
  return rows;
}

static void prv_display_deinit_cb(SettingsCallbacks *context) {
  SettingsDisplayData *data = (SettingsDisplayData *)context;
  pbl_i18n_free_all(data);
  app_free(data);
}

static Window *prv_init(void) {
  SettingsDisplayData *data = app_malloc_check(sizeof(*data));
  *data = (SettingsDisplayData){};

  data->callbacks = (SettingsCallbacks){
    .deinit = prv_display_deinit_cb,
    .draw_row = prv_display_draw_row_cb,
    .select_click = prv_display_select_click_cb,
    .num_rows = prv_display_num_rows_cb,
  };

  return settings_window_create(SettingsMenuItemDisplay, &data->callbacks);
}

const SettingsModuleMetadata *settings_display_get_info(void) {
  static const SettingsModuleMetadata s_module_info = {
    .name = pbl_i18n_noop("Display"),
    .init = prv_init,
  };

  return &s_module_info;
}
