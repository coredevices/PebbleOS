/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "system.h"

#include "certifications.h"
#include "factory_reset.h"
#include "menu.h"
#include "option_menu.h"
#include "window.h"

#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/addr.h>
#include <pbl/drivers/als.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/work.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/time.h>

#include <applib/app_malloc.h>
#include <applib/fonts/fonts.h>
#include <applib/ui/app_window_stack.h>
#include <applib/ui/dialogs/actionable_dialog.h>
#include <applib/ui/dialogs/confirmation_dialog.h>
#include <applib/ui/dialogs/dialog.h>
#include <applib/ui/dialogs/expandable_dialog.h>
#include <applib/ui/option_menu_window.h>
#include <applib/ui/ui.h>
#include <core/event_loop.h>
#include <mfg/mfg_info.h>
#include <mfg/mfg_serials.h>
#include <pebble/boot/version.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/bluetooth/local_id.h>
#include <pebble/services/light.h>
#include <pebble/services/stationary.h>
#include <pebble/services/time.h>
#include <process_management/app_manager.h>
#include <resource/resource_ids.auto.h>
#include <shell/normal/battery_ui.h>
#include <shell/normal/button_lock.h>
#include <shell/prefs.h>
#include <shell/system_app_ids.auto.h>
#include <syscall/syscall.h>
#include <system/die.h>
#include <system/version.h>
#include <ui/modals/modal_manager.h>

enum {
  SystemInformationItemBtAddress = 0,
  SystemInformationItemFirmware,
  SystemInformationItemLanguage,
  SystemInformationItemRecovery,
  SystemInformationItemBootloader,
  SystemInformationItemHardware,
  SystemInformationItemSerial,
  SystemInformationItemUptime,
  SystemInformationItemLegal,
  SystemInformationItem_Count,
};

enum {
  DebuggingItemCoreDumpNow = 0,
  DebuggingItemCoreDumpShortcut,
#ifdef CONFIG_ALS
  DebuggingItemALSThreshold,
#endif
#ifdef CONFIG_ACCEL_SENSITIVITY
  DebuggingItemMotionSensitivity,
#endif
#ifdef CONFIG_SENSOR_ACCEL
  DebuggingItemAccelShakeLogInfo,
#endif
#ifdef CONFIG_VIBE
  DebuggingItemVibeLogInfo,
#endif
  DebuggingItemSleepAlgorithm,
  DebuggingItemCompactSettingsDbs,
#if defined(CONFIG_SERVICE_HRM) && defined(CONFIG_DEMO_APP_HRM_TEST)
  DebuggingItemHrmTest,
#endif
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  DebuggingItemHandsfreeCalls,
#endif
  DebuggingItem_Count,
};

typedef struct SystemCertificationData SystemCertificationData;

typedef struct SystemCertificationMenuItem {
  void (*draw_cell_fn)(GContext *ctx, const Layer *cell_layer, SystemCertificationData *cd,
                       bool is_selected, const void *arg1, const void *arg2);
  const void *arg1;
  const void *arg2;
  void (*select_cb)(SystemCertificationData *cd);
} SystemCertificationMenuItem;

typedef struct SystemCertificationData {
  GBitmap fcc_mark;
  GBitmap kcc_mark;
  GBitmap ce_mark;
  GBitmap weee_mark;
  GBitmap ukca_mark;
  GBitmap r_mark;
  GBitmap t_mark;
  GBitmap aus_rcm_mark;
  GBitmap nom_nyce_mark;

  GBitmap **regulatory_marks;
  uint8_t regulatory_marks_count;
  // For buiding up regulatory marks cells when constructing the menu
  uint8_t current_regulatory_marks_cell_start_idx;
  uint8_t num_regulatory_marks_in_current_cell;
  uint16_t current_regulatory_marks_cell_width;

  SystemCertificationMenuItem *menu_items;
  uint16_t menu_count;

  Window kcc_window;
  BitmapLayer bmp_layer;
  TextLayer title_text;
  TextLayer info_text;
  StatusBarLayer status_layer;

  char model_buffer[MFG_INFO_MODEL_STRING_LENGTH];
} SystemCertificationData;

typedef struct SystemInformationData {
  FirmwareMetadata recovery_fw_metadata;
  char bt_mac_addr[PBL_BT_ADDR_FMT_BUFFER_SIZE];
  char boot_version_string[(sizeof(uint32_t) * 2) + 3];
  char recovery_version_string[sizeof(TINTIN_METADATA.version_tag)];
  // Ensure that OTP values are null-terminated
  char serial_string[MFG_SERIAL_NUMBER_SIZE + 1];
  char hw_version_string[MFG_HW_VERSION_SIZE + 1];
  char uptime_string[16]; // "xxd xxh xxm xxs"
  char const *subtitle_text[SystemInformationItem_Count];
  char language_string[16];
} SystemInformationData;

typedef struct SettingsSystemData {
  SettingsCallbacks callbacks;

  SystemInformationData information_data;
  SystemCertificationData certification_data;

  // The following components are shared by information, and certification.
  Window window;
  MenuLayer menu_layer;
  StatusBarLayer status_layer;

#ifdef CONFIG_ALS
  // ALS threshold data
  char als_threshold_buffer[16]; // Buffer for formatted ALS threshold
  char als_status_buffer[64];    // Buffer for NumberWindow label with status
  bool als_adjustment_active;    // Track if ALS adjustment is active
#endif
} SettingsSystemData;

typedef enum {
  SystemMenuItemInformation,
  SystemMenuItemCertification,
  SystemMenuItemStationaryToggle,
  SystemMenuItemButtonLock,
  SystemMenuItemDebugging,
  SystemMenuItemShutDown,
  SystemMenuItemFactoryReset,
  SystemMenuItem_Count,
} SystemMenuItem;

static const char *s_item_titles[SystemMenuItem_Count] = {
  [SystemMenuItemInformation] = pbl_i18n_noop("Information"),
  [SystemMenuItemCertification] = pbl_i18n_noop("Certification"),
  [SystemMenuItemStationaryToggle] = pbl_i18n_noop("Stand-By Mode"),
  [SystemMenuItemButtonLock] = pbl_i18n_noop("Button Lock"),
  [SystemMenuItemDebugging] = pbl_i18n_noop("Debugging"),
  [SystemMenuItemShutDown] = pbl_i18n_noop("Shut Down"),
  [SystemMenuItemFactoryReset] = pbl_i18n_noop("Factory Reset"),
};

// Button Lock Settings
/////////////////////////////

typedef struct {
  SettingsCallbacks callbacks;
} SettingsButtonLockData;

static const uint32_t s_button_lock_hold_values[] = {1000, 2000, 3000, 5000};

static const char *s_button_lock_hold_labels[] = {
  pbl_i18n_noop("1 Second"),
  pbl_i18n_noop("2 Seconds"),
  pbl_i18n_noop("3 Seconds"),
  pbl_i18n_noop("5 Seconds"),
};

static const char *s_button_lock_combo_labels[] = {
  [ButtonLockComboOff] = pbl_i18n_noop("Off"),
  [ButtonLockComboBackDown] = pbl_i18n_noop("Back + Down"),
  [ButtonLockComboUpSelect] = pbl_i18n_noop("Up + Center"),
  [ButtonLockComboSelectDown] = pbl_i18n_noop("Center + Down"),
};

static const uint32_t s_button_lock_auto_values[] = {0, 10000, 30000, 60000, 300000};

static const char *s_button_lock_auto_labels[] = {
  pbl_i18n_noop("Off"),      pbl_i18n_noop("10 Seconds"), pbl_i18n_noop("30 Seconds"),
  pbl_i18n_noop("1 Minute"), pbl_i18n_noop("5 Minutes"),
};

static const char *s_button_lock_scope_labels[] = {
  [ButtonLockAutoScopeGeneralUse] = pbl_i18n_noop("General Use"),
  [ButtonLockAutoScopeDuringActivity] = pbl_i18n_noop("During Activity"),
  [ButtonLockAutoScopeBoth] = pbl_i18n_noop("Both"),
};

static int prv_button_lock_get_selection_index(void) {
  const uint32_t hold_ms = shell_prefs_get_button_lock_hold_ms();
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_button_lock_hold_values); i++) {
    if (s_button_lock_hold_values[i] == hold_ms) {
      return i;
    }
  }
  return 0;
}

static int prv_button_lock_auto_get_selection_index(void) {
  const uint32_t auto_ms = shell_prefs_get_button_lock_auto_ms();
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_button_lock_auto_values); i++) {
    if (s_button_lock_auto_values[i] == auto_ms) {
      return i;
    }
  }
  return 0;
}

//! Refresh the submenu: changing the lock combo or the auto-lock duration
//! shows or hides the rows below them.
static void prv_button_lock_settings_changed(void) {
  settings_menu_reload_data(SettingsMenuItemSystem);
  settings_menu_mark_dirty(SettingsMenuItemSystem);
}

static void prv_button_lock_hold_menu_select(OptionMenu *option_menu, int selection,
                                             void *context) {
  shell_prefs_set_button_lock_hold_ms(s_button_lock_hold_values[selection]);
  prv_button_lock_settings_changed();
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_button_lock_hold_menu_push(SettingsButtonLockData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_button_lock_hold_menu_select,
  };
  const char *title =
      PBL_IF_RECT_ELSE(pbl_i18n_noop("HOLD DURATION"), pbl_i18n_noop("Hold Duration"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine,
                            prv_button_lock_get_selection_index(), &callbacks,
                            PBL_ARRAY_SIZE(s_button_lock_hold_labels), true /* icons_enabled */,
                            s_button_lock_hold_labels, data);
}

static void prv_button_lock_combo_menu_select(OptionMenu *option_menu, int selection,
                                              void *context) {
  shell_prefs_set_button_lock_combo((ButtonLockCombo)selection);
  prv_button_lock_settings_changed();
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_button_lock_combo_menu_push(SettingsButtonLockData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_button_lock_combo_menu_select,
  };
  const char *title = PBL_IF_RECT_ELSE(pbl_i18n_noop("LOCK COMBO"), pbl_i18n_noop("Lock Combo"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine,
                            (int)shell_prefs_get_button_lock_combo(), &callbacks,
                            PBL_ARRAY_SIZE(s_button_lock_combo_labels), true /* icons_enabled */,
                            s_button_lock_combo_labels, data);
}

static void prv_button_lock_auto_menu_select(OptionMenu *option_menu, int selection,
                                             void *context) {
  shell_prefs_set_button_lock_auto_ms(s_button_lock_auto_values[selection]);
  prv_button_lock_settings_changed();
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_button_lock_auto_menu_push(SettingsButtonLockData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_button_lock_auto_menu_select,
  };
  const char *title = PBL_IF_RECT_ELSE(pbl_i18n_noop("AUTO-LOCK"), pbl_i18n_noop("Auto-Lock"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine,
                            prv_button_lock_auto_get_selection_index(), &callbacks,
                            PBL_ARRAY_SIZE(s_button_lock_auto_labels), true /* icons_enabled */,
                            s_button_lock_auto_labels, data);
}

static void prv_button_lock_scope_menu_select(OptionMenu *option_menu, int selection,
                                              void *context) {
  shell_prefs_set_button_lock_auto_scope((ButtonLockAutoScope)selection);
  prv_button_lock_settings_changed();
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_button_lock_scope_menu_push(SettingsButtonLockData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_button_lock_scope_menu_select,
  };
  const char *title = PBL_IF_RECT_ELSE(pbl_i18n_noop("APPLIES TO"), pbl_i18n_noop("Applies To"));
  settings_option_menu_push(title, OptionMenuContentType_SingleLine,
                            (int)shell_prefs_get_button_lock_auto_scope(), &callbacks,
                            PBL_ARRAY_SIZE(s_button_lock_scope_labels), true /* icons_enabled */,
                            s_button_lock_scope_labels, data);
}

enum SettingsButtonLockItem {
  SettingsButtonLockHoldDuration,
  SettingsButtonLockCombo,
  SettingsButtonLockAutoLock,
  SettingsButtonLockScope,
  SettingsButtonLockNotCharging,
  NumSettingsButtonLockItems,
};

//! Auto-lock needs an unlock gesture, a Quick Launch one or the lock combo,
//! since that is the only way to release the lock, and its details are
//! pointless while auto-lock is off.
static bool prv_button_lock_item_is_visible(uint16_t item) {
  if ((item == SettingsButtonLockHoldDuration) || (item == SettingsButtonLockCombo)) {
    return true;
  }
  if (!button_lock_has_unlock_gesture()) {
    return false;
  }
  if (item == SettingsButtonLockAutoLock) {
    return true;
  }
  return shell_prefs_get_button_lock_auto_ms() != 0;
}

static uint16_t prv_button_lock_item_from_row(uint16_t row) {
  uint16_t visible_row = 0;
  for (uint16_t item = 0; item < NumSettingsButtonLockItems; item++) {
    if (!prv_button_lock_item_is_visible(item)) {
      continue;
    }
    if (visible_row == row) {
      return item;
    }
    visible_row++;
  }
  pbl_panic();
}

static uint16_t prv_button_lock_num_rows_cb(SettingsCallbacks *context) {
  uint16_t rows = 0;
  for (uint16_t item = 0; item < NumSettingsButtonLockItems; item++) {
    if (prv_button_lock_item_is_visible(item)) {
      rows++;
    }
  }
  return rows;
}

static void prv_button_lock_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  SettingsButtonLockData *data = (SettingsButtonLockData *)context;
  switch (prv_button_lock_item_from_row(row)) {
    case SettingsButtonLockHoldDuration:
      prv_button_lock_hold_menu_push(data);
      break;
    case SettingsButtonLockCombo:
      prv_button_lock_combo_menu_push(data);
      break;
    case SettingsButtonLockAutoLock:
      prv_button_lock_auto_menu_push(data);
      break;
    case SettingsButtonLockScope:
      prv_button_lock_scope_menu_push(data);
      break;
    case SettingsButtonLockNotCharging:
      shell_prefs_set_button_lock_auto_not_charging(
          !shell_prefs_get_button_lock_auto_not_charging());
      prv_button_lock_settings_changed();
      break;
    default:
      pbl_panic();
  }
}

static void prv_button_lock_draw_row_cb(SettingsCallbacks *context, GContext *ctx,
                                        const Layer *cell_layer, uint16_t row, bool selected) {
  SettingsButtonLockData *data = (SettingsButtonLockData *)context;
  const char *title = nullptr;
  const char *subtitle = nullptr;
  switch (prv_button_lock_item_from_row(row)) {
    case SettingsButtonLockHoldDuration:
      title = pbl_i18n_noop("Hold Duration");
      subtitle = s_button_lock_hold_labels[prv_button_lock_get_selection_index()];
      break;
    case SettingsButtonLockCombo:
      title = pbl_i18n_noop("Lock Combo");
      subtitle = s_button_lock_combo_labels[shell_prefs_get_button_lock_combo()];
      break;
    case SettingsButtonLockAutoLock:
      title = pbl_i18n_noop("Auto-Lock");
      // Surface the Quick Launch action's pause here, so the row never claims
      // auto-lock is active when the user switched it off from the watchface.
      subtitle = shell_prefs_get_button_lock_auto_paused()
                     ? pbl_i18n_noop("Paused")
                     : s_button_lock_auto_labels[prv_button_lock_auto_get_selection_index()];
      break;
    case SettingsButtonLockScope:
      title = pbl_i18n_noop("Applies To");
      subtitle = s_button_lock_scope_labels[shell_prefs_get_button_lock_auto_scope()];
      break;
    case SettingsButtonLockNotCharging:
      title = pbl_i18n_noop("Not While Charging");
      subtitle = shell_prefs_get_button_lock_auto_not_charging() ? pbl_i18n_noop("On")
                                                                 : pbl_i18n_noop("Off");
      break;
    default:
      pbl_panic();
  }
  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(title, data), pbl_i18n_get(subtitle, data),
                       nullptr);
}

static void prv_button_lock_deinit_cb(SettingsCallbacks *context) {
  SettingsButtonLockData *data = (SettingsButtonLockData *)context;
  pbl_i18n_free_all(data);
  app_free(data);
}

static void prv_button_lock_submenu_push(void) {
  SettingsButtonLockData *data = app_malloc_check(sizeof(*data));
  *data = (SettingsButtonLockData){};

  data->callbacks = (SettingsCallbacks){
    .deinit = prv_button_lock_deinit_cb,
    .draw_row = prv_button_lock_draw_row_cb,
    .select_click = prv_button_lock_select_click_cb,
    .num_rows = prv_button_lock_num_rows_cb,
  };

  const char *title = pbl_i18n_noop("Button Lock");
  Window *window =
      settings_window_create_with_title(SettingsMenuItemSystem, title, &data->callbacks);
  app_window_stack_push(window, true /* animated */);
}

// Common status bar component is used across all windows that need them.
// This will init it and set the correct style to be used within the settings
// app.
static void prv_init_status_bar(StatusBarLayer *status_layer, Window *window, const char *text) {
  status_bar_layer_init(status_layer);
  status_bar_layer_set_title(status_layer, text, false, false);
  status_bar_layer_set_separator_mode(status_layer, OPTION_MENU_STATUS_SEPARATOR_MODE);
  status_bar_layer_set_colors_follow_theme(status_layer, false /* transparent_background */);
  layer_add_child(&window->layer, status_bar_layer_get_layer(status_layer));
}

// Deinit the common status bar component.
static void prv_deinit_status_bar(StatusBarLayer *status_layer) {
  layer_remove_from_parent(status_bar_layer_get_layer(status_layer));
  status_bar_layer_deinit(status_layer);
}

// Dialog callbacks for confirmation.
////////////////////////////////////////////////////
static ConfirmationDialog *prv_settings_confirm(const char *title, const char *text,
                                                uint32_t resource_id) {
  ConfirmationDialog *confirmation_dialog = confirmation_dialog_create(title);
  Dialog *dialog = confirmation_dialog_get_dialog(confirmation_dialog);

  dialog_set_text(dialog, pbl_i18n_get(text, confirmation_dialog));
  dialog_set_background_color(dialog, GColorRed);
  dialog_set_text_color(dialog, GColorWhite);
  dialog_set_icon(dialog, resource_id);

  pbl_i18n_free_all(confirmation_dialog);

  return confirmation_dialog;
}

// Information Window
//////////////////////

static const char *s_information_titles[SystemInformationItem_Count] = {
  [SystemInformationItemBtAddress] = pbl_i18n_noop("BT Address"),
  [SystemInformationItemFirmware] = pbl_i18n_noop("Firmware"),
  [SystemInformationItemLanguage] = pbl_i18n_noop("Language"),
  [SystemInformationItemRecovery] = pbl_i18n_noop("Recovery"),
  [SystemInformationItemBootloader] = pbl_i18n_noop("Bootloader"),
  [SystemInformationItemHardware] = pbl_i18n_noop("Hardware"),
  [SystemInformationItemSerial] = pbl_i18n_noop("Serial"),
  [SystemInformationItemUptime] = pbl_i18n_noop("Uptime"),
  [SystemInformationItemLegal] = pbl_i18n_noop("Legal")
};

static void prv_populate_uptime_string(SystemInformationData *data) {
  uint32_t seconds_since_reboot = time_get_uptime_seconds();

  uint32_t days, hours, minutes, seconds;
  pbl_time_split_seconds(seconds_since_reboot, &days, &hours, &minutes, &seconds);

  snprintf(data->uptime_string, sizeof(data->uptime_string),
           "%" PRIu32 "d %" PRIu32 "h %" PRIu32 "m %" PRIu32 "s", days, hours, minutes, seconds);
}

static void prv_information_draw_row_callback(GContext *ctx, const Layer *cell_layer,
                                              MenuIndex *cell_index, void *context) {
  PBL_ASSERTN(cell_index->section == 0);
  PBL_ASSERTN(cell_index->row < SystemInformationItem_Count);

  SettingsSystemData *data = (SettingsSystemData *)context;
  SystemInformationData *info = &data->information_data;

  const char *title = pbl_i18n_get(s_information_titles[cell_index->row], data);
  menu_cell_basic_draw(ctx, cell_layer, title, info->subtitle_text[cell_index->row], nullptr);
}

int16_t prv_information_get_cell_height_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                                 void *context) {
  return PBL_IF_RECT_ELSE(menu_cell_basic_cell_height(),
                          (menu_layer_is_index_selected(menu_layer, cell_index)
                               ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                               : MENU_CELL_ROUND_UNFOCUSED_TALL_CELL_HEIGHT));
}

static uint16_t prv_information_get_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index,
                                                      void *context) {
  return SystemInformationItem_Count;
}

static void prv_information_window_load(Window *window) {
  SettingsSystemData *data = (SettingsSystemData *)window_get_user_data(window);

  prv_init_status_bar(&data->status_layer, &data->window, pbl_i18n_get("Information", data));

  // Create the menu
  MenuLayer *menu_layer = &data->menu_layer;
  GRect bounds = data->window.layer.bounds;
  const GEdgeInsets menu_layer_insets = (GEdgeInsets){
    .top = STATUS_BAR_LAYER_HEIGHT,
    .bottom = PBL_IF_RECT_ELSE(0, STATUS_BAR_LAYER_HEIGHT)
  };
  bounds = grect_inset(bounds, menu_layer_insets);
  menu_layer_init(menu_layer, &bounds);
  menu_layer_set_callbacks(menu_layer, data,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_information_get_num_rows_callback,
                             .get_cell_height = prv_information_get_cell_height_callback,
                             .draw_row = prv_information_draw_row_callback,
                           });
  menu_layer_set_click_config_onto_window(menu_layer, &data->window);
  menu_layer_set_scroll_wrap_around(menu_layer, shell_prefs_get_menu_scroll_wrap_around_enable());
  menu_layer_set_scroll_vibe_on_wrap(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnWrapAround);
  menu_layer_set_scroll_vibe_on_blocked(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnLocked);

  layer_add_child(&data->window.layer, menu_layer_get_layer(menu_layer));
}

static void prv_information_window_unload(Window *window) {
  SettingsSystemData *data = (SettingsSystemData *)window_get_user_data(window);
  menu_layer_deinit(&data->menu_layer);
  prv_deinit_status_bar(&data->status_layer);
}

static void prv_information_window_push(SettingsSystemData *data) {
  SystemInformationData *info = &data->information_data;
  *info = (SystemInformationData){};

  bool success = version_copy_recovery_fw_version(info->recovery_version_string,
                                                  PBL_ARRAY_SIZE(info->recovery_version_string));
  if (success == false) {
    info->recovery_version_string[0] = '\0';
  }

  uint32_t boot_version = 0U;
  (void)boot_version_get(&boot_version);
  snprintf(info->boot_version_string, sizeof(info->boot_version_string), "0x%08" PRIx32,
           boot_version);
  bt_local_id_copy_address_string(info->bt_mac_addr);

  // Ensure OTP strings are null-terminated
  mfg_info_get_serialnumber(info->serial_string, MFG_SERIAL_NUMBER_SIZE + 1);
  mfg_info_get_hw_version(info->hw_version_string, MFG_HW_VERSION_SIZE + 1);
  prv_populate_uptime_string(info);

  snprintf(info->language_string, sizeof(info->language_string), "%s, v%u", pbl_i18n_get_locale(),
           pbl_i18n_get_version());

  info->subtitle_text[SystemInformationItemBtAddress] = info->bt_mac_addr;
  info->subtitle_text[SystemInformationItemFirmware] =
      (char *)(strlen(TINTIN_METADATA.version_tag) >= 2 ? TINTIN_METADATA.version_tag
                                                        : TINTIN_METADATA.version_short);
  info->subtitle_text[SystemInformationItemLanguage] = info->language_string;
  info->subtitle_text[SystemInformationItemRecovery] = info->recovery_version_string;
  info->subtitle_text[SystemInformationItemBootloader] = info->boot_version_string;
  info->subtitle_text[SystemInformationItemHardware] = info->hw_version_string;
  info->subtitle_text[SystemInformationItemSerial] = info->serial_string;
  info->subtitle_text[SystemInformationItemUptime] = info->uptime_string;
  info->subtitle_text[SystemInformationItemLegal] = "repebble.com/terms";

  window_init(&data->window, WINDOW_NAME("System Information"));
  window_set_user_data(&data->window, data);
  window_set_window_handlers(&data->window, &(WindowHandlers){
                                              .load = prv_information_window_load,
                                              .unload = prv_information_window_unload,
                                            });

  app_window_stack_push(&data->window, true);
}

// Coredump trigger sequence
////////////////////////////

static void prv_coredump_confirm_cb(ClickRecognizerRef recognizer, void *context) {
  reset_with_core_dump(true /* force_overwrite */);
}

static void prv_confirm_pop(ClickRecognizerRef recognizer, void *context) {
  confirmation_dialog_pop((ConfirmationDialog *)context);
}

static void prv_coredump_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_coredump_confirm_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_confirm_pop);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_confirm_pop);
}

static void prv_maybe_trigger_core_dump() {
  ConfirmationDialog *confirmation_dialog = prv_settings_confirm(
      "Core Dump", pbl_i18n_noop("Core dump and reboot?"), RESOURCE_ID_RESULT_FAILED_LARGE);
  confirmation_dialog_set_click_config_provider(confirmation_dialog, prv_coredump_click_config);
  app_confirmation_dialog_push(confirmation_dialog);
}

#ifdef CONFIG_ALS
// ALS Threshold Settings
/////////////////////////////

static void prv_update_als_threshold_label(NumberWindow *number_window, SettingsSystemData *data) {
  uint32_t current_reading = light_get_ambient_gate_lux();
  uint32_t current_threshold = (uint32_t)number_window_get_value(number_window);
  bool would_backlight_be_on = current_reading <= current_threshold;

  snprintf(data->als_status_buffer, sizeof(data->als_status_buffer), "Backlight: %s",
           would_backlight_be_on ? "ON" : "OFF");

  number_window_set_label(number_window, data->als_status_buffer);
}

static void prv_als_threshold_incremented(NumberWindow *number_window, void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  prv_update_als_threshold_label(number_window, data);
}

static void prv_als_threshold_decremented(NumberWindow *number_window, void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  prv_update_als_threshold_label(number_window, data);
}

static void prv_als_threshold_selected(NumberWindow *number_window, void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  uint32_t new_threshold = (uint32_t)number_window_get_value(number_window);
  backlight_set_ambient_threshold(new_threshold);
  data->als_adjustment_active = false;
  light_allow(true);
  app_window_stack_remove(&number_window->window, true /* animated */);
}

static void prv_als_threshold_menu_push(SettingsSystemData *data) {
  // Disable backlight while adjusting ALS threshold to prevent skewing readings
  light_allow(false);
  data->als_adjustment_active = true;

  // Give time for backlight to turn off
  // If we don't do this, the text may say the false result
  // until the user changes the value
  sys_psleep(200);

  // Get current ambient light reading to show backlight status
  uint32_t current_reading = light_get_ambient_gate_lux();
  uint32_t current_threshold = backlight_get_ambient_threshold();
  bool would_backlight_be_on = current_reading <= current_threshold;

  // Create descriptive label with current status
  snprintf(data->als_status_buffer, sizeof(data->als_status_buffer), "Backlight: %s",
           would_backlight_be_on ? "ON" : "OFF");

  NumberWindow *number_window = number_window_create(data->als_status_buffer,
                                                     (NumberWindowCallbacks){
                                                       .selected = prv_als_threshold_selected,
                                                       .incremented = prv_als_threshold_incremented,
                                                       .decremented = prv_als_threshold_decremented,
                                                     },
                                                     data);

  if (!number_window) {
    // Re-enable backlight if NumberWindow creation failed
    data->als_adjustment_active = false;
    light_allow(true);
    return;
  }

  // Set reasonable min/max values for ALS threshold (lux domain)
  number_window_set_min(number_window, 0);
  number_window_set_max(number_window, pbl_als_to_lux(ALS, PBL_ALS_LEVEL_MAX));
  number_window_set_step_size(number_window, 1);
  number_window_set_value(number_window, (int32_t)current_threshold);

  const bool animated = true;
  app_window_stack_push(&number_window->window, animated);
}
#endif // CONFIG_ALS

// Motion Sensitivity Settings (Asterix/Obelix only)
/////////////////////////////
#ifdef CONFIG_ACCEL_SENSITIVITY
static const uint8_t s_motion_sensitivity_values[] = {10, 25, 40, 55, 70, 85, 100};

static const char *s_motion_sensitivity_labels[] = {
  pbl_i18n_noop("Very Low"), pbl_i18n_noop("Low"),         pbl_i18n_noop("Medium-Low"),
  pbl_i18n_noop("Medium"),   pbl_i18n_noop("Medium-High"), pbl_i18n_noop("High"),
  pbl_i18n_noop("Very High")
};

static int prv_motion_sensitivity_get_selection_index() {
  const uint8_t sensitivity = shell_prefs_get_motion_sensitivity();

  // Find closest match
  for (int i = 0; i < (int)PBL_ARRAY_SIZE(s_motion_sensitivity_values); i++) {
    if (sensitivity <= s_motion_sensitivity_values[i]) {
      return i;
    }
  }
  return PBL_ARRAY_SIZE(s_motion_sensitivity_values) - 1;
}

static void prv_motion_sensitivity_menu_select(OptionMenu *option_menu, int selection,
                                               void *context) {
  shell_prefs_set_motion_sensitivity(s_motion_sensitivity_values[selection]);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_motion_sensitivity_menu_push(SettingsSystemData *data) {
  int index = prv_motion_sensitivity_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_motion_sensitivity_menu_select,
  };
  const char *title = pbl_i18n_noop("Motion Sensitivity");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_motion_sensitivity_labels), true /* icons_enabled */,
                            s_motion_sensitivity_labels, data);
}
#endif

// Sleep algorithm
///////////////////

// Indexed by ActivitySleepAlgorithm
static const char *s_sleep_algorithm_labels[] = {
  pbl_i18n_noop("Kraepelin"),
  pbl_i18n_noop("van Hees"),
};
static_assert(PBL_ARRAY_SIZE(s_sleep_algorithm_labels) == ActivitySleepAlgorithmCount);

static void prv_sleep_algorithm_menu_select(OptionMenu *option_menu, int selection, void *context) {
  if (selection >= 0 && selection < ActivitySleepAlgorithmCount) {
    activity_prefs_set_sleep_algorithm((ActivitySleepAlgorithm)selection);
  }
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_sleep_algorithm_menu_push(SettingsSystemData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_sleep_algorithm_menu_select,
  };
  const char *title = pbl_i18n_noop("Sleep Algorithm");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine,
                            activity_prefs_get_sleep_algorithm(), &callbacks,
                            PBL_ARRAY_SIZE(s_sleep_algorithm_labels), true /* icons_enabled */,
                            s_sleep_algorithm_labels, data);
}

// Compact growable settings DBs
////////////////////////////////

static void prv_compact_settings_dbs_task_cb(void *data) {
  blob_db_compact_growable_dbs();
}

static void prv_compact_settings_dbs(void) {
  pbl_sys_work_call(prv_compact_settings_dbs_task_cb, nullptr);
}

// Debug options window
///////////////////////

static const char *s_debugging_titles[DebuggingItem_Count] = {
  [DebuggingItemCoreDumpNow] = pbl_i18n_noop("CoreDump now"),
  [DebuggingItemCoreDumpShortcut] = pbl_i18n_noop("CoreDump shortcut"),
#ifdef CONFIG_ALS
  [DebuggingItemALSThreshold] = pbl_i18n_noop("ALS Threshold"),
#endif
#ifdef CONFIG_ACCEL_SENSITIVITY
  [DebuggingItemMotionSensitivity] = pbl_i18n_noop("Motion Sensitivity"),
#endif
#ifdef CONFIG_SENSOR_ACCEL
  [DebuggingItemAccelShakeLogInfo] = pbl_i18n_noop("Shake Log Info"),
#endif
#ifdef CONFIG_VIBE
  [DebuggingItemVibeLogInfo] = pbl_i18n_noop("Vibe Log Info"),
#endif
  [DebuggingItemSleepAlgorithm] = pbl_i18n_noop("Sleep Algorithm"),
  [DebuggingItemCompactSettingsDbs] = pbl_i18n_noop("Compact Settings DBs"),
#if defined(CONFIG_SERVICE_HRM) && defined(CONFIG_DEMO_APP_HRM_TEST)
  [DebuggingItemHrmTest] = pbl_i18n_noop("HRM Test"),
#endif
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  [DebuggingItemHandsfreeCalls] = pbl_i18n_noop("Hands-free Calls"),
#endif
};

static void prv_debugging_draw_row_callback(GContext *ctx, const Layer *cell_layer,
                                            MenuIndex *cell_index, void *context) {
  PBL_ASSERTN(cell_index->section == 0);
  PBL_ASSERTN(cell_index->row < DebuggingItem_Count);

  SettingsSystemData *data = (SettingsSystemData *)context;

#ifdef CONFIG_ALS
  // Check if user canceled out of ALS adjustment (this gets called when we return to settings menu)
  if (data->als_adjustment_active) {
    data->als_adjustment_active = false;
    light_allow(true);
  }
#endif

  const char *title = pbl_i18n_get(s_debugging_titles[cell_index->row], data);
  const char *subtitle_text = nullptr;
  if (cell_index->row == DebuggingItemCoreDumpShortcut) {
    subtitle_text = shell_prefs_can_coredump_on_request()
                        ? pbl_i18n_get("10 back-button presses", data)
                        : pbl_i18n_get("Disabled", data);
  }
#ifdef CONFIG_ALS
  else if (cell_index->row == DebuggingItemALSThreshold) {
    // Show current threshold value
    uint32_t current_threshold = backlight_get_ambient_threshold();
    snprintf(data->als_threshold_buffer, sizeof(data->als_threshold_buffer), "%" PRIu32,
             current_threshold);
    subtitle_text = data->als_threshold_buffer;
  }
#endif
#ifdef CONFIG_ACCEL_SENSITIVITY
  else if (cell_index->row == DebuggingItemMotionSensitivity) {
    subtitle_text = pbl_i18n_get(
        s_motion_sensitivity_labels[prv_motion_sensitivity_get_selection_index()], data);
  }
#endif
#ifdef CONFIG_SENSOR_ACCEL
  else if (cell_index->row == DebuggingItemAccelShakeLogInfo) {
    subtitle_text = shell_prefs_get_accel_shake_log_info_enabled() ? pbl_i18n_get("Enabled", data)
                                                                   : pbl_i18n_get("Disabled", data);
  }
#endif
#ifdef CONFIG_VIBE
  else if (cell_index->row == DebuggingItemVibeLogInfo) {
    subtitle_text = shell_prefs_get_vibe_log_info_enabled() ? pbl_i18n_get("Enabled", data)
                                                            : pbl_i18n_get("Disabled", data);
  }
#endif
  else if (cell_index->row == DebuggingItemSleepAlgorithm) {
    subtitle_text =
        pbl_i18n_get(s_sleep_algorithm_labels[activity_prefs_get_sleep_algorithm()], data);
  }
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  else if (cell_index->row == DebuggingItemHandsfreeCalls) {
    subtitle_text =
        bt_handsfree_is_enabled() ? pbl_i18n_get("Enabled", data) : pbl_i18n_get("Disabled", data);
  }
#endif
  menu_cell_basic_draw(ctx, cell_layer, title, subtitle_text, nullptr);
}

int16_t prv_debugging_get_cell_height_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                               void *context) {
  return PBL_IF_RECT_ELSE(menu_cell_basic_cell_height(),
                          (menu_layer_is_index_selected(menu_layer, cell_index)
                               ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                               : MENU_CELL_ROUND_UNFOCUSED_TALL_CELL_HEIGHT));
}

static uint16_t prv_debugging_get_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index,
                                                    void *context) {
  return DebuggingItem_Count;
}

static void prv_debugging_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                          void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;

  switch (cell_index->row) {
    case DebuggingItemCoreDumpNow:
      prv_maybe_trigger_core_dump();
      break;
    case DebuggingItemCoreDumpShortcut:
      shell_prefs_set_coredump_on_request(!shell_prefs_can_coredump_on_request());
      break;
#ifdef CONFIG_ALS
    case DebuggingItemALSThreshold:
      prv_als_threshold_menu_push(data);
      break;
#endif
#ifdef CONFIG_ACCEL_SENSITIVITY
    case DebuggingItemMotionSensitivity:
      prv_motion_sensitivity_menu_push(data);
      break;
#endif
#ifdef CONFIG_SENSOR_ACCEL
    case DebuggingItemAccelShakeLogInfo:
      shell_prefs_set_accel_shake_log_info_enabled(!shell_prefs_get_accel_shake_log_info_enabled());
      break;
#endif
#ifdef CONFIG_VIBE
    case DebuggingItemVibeLogInfo:
      shell_prefs_set_vibe_log_info_enabled(!shell_prefs_get_vibe_log_info_enabled());
      break;
#endif
    case DebuggingItemSleepAlgorithm:
      prv_sleep_algorithm_menu_push(data);
      break;
    case DebuggingItemCompactSettingsDbs:
      prv_compact_settings_dbs();
      break;
#if defined(CONFIG_SERVICE_HRM) && defined(CONFIG_DEMO_APP_HRM_TEST)
    case DebuggingItemHrmTest:
      app_manager_put_launch_app_event(&(AppLaunchEventConfig){
        .id = APP_ID_HRM_TEST,
        .common.reason = APP_LAUNCH_USER,
      });
      break;
#endif
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
    case DebuggingItemHandsfreeCalls:
      bt_handsfree_set_enabled(!bt_handsfree_is_enabled());
      break;
#endif
    default:
      pbl_panic();
  }
  menu_layer_reload_data(menu_layer);
}

static void prv_debugging_window_load(Window *window) {
  SettingsSystemData *data = (SettingsSystemData *)window_get_user_data(window);

  prv_init_status_bar(&data->status_layer, &data->window, pbl_i18n_get("Debugging", data));

  // Create the menu
  MenuLayer *menu_layer = &data->menu_layer;
  GRect bounds = data->window.layer.bounds;
  const GEdgeInsets menu_layer_insets = (GEdgeInsets){
    .top = STATUS_BAR_LAYER_HEIGHT,
    .bottom = PBL_IF_RECT_ELSE(0, STATUS_BAR_LAYER_HEIGHT)
  };
  bounds = grect_inset(bounds, menu_layer_insets);
  menu_layer_init(menu_layer, &bounds);
  menu_layer_set_callbacks(menu_layer, data,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_debugging_get_num_rows_callback,
                             .get_cell_height = prv_debugging_get_cell_height_callback,
                             .draw_row = prv_debugging_draw_row_callback,
                             .select_click = prv_debugging_select_callback,
                           });
  menu_layer_set_click_config_onto_window(menu_layer, &data->window);
  menu_layer_set_scroll_wrap_around(menu_layer, shell_prefs_get_menu_scroll_wrap_around_enable());
  menu_layer_set_scroll_vibe_on_wrap(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnWrapAround);
  menu_layer_set_scroll_vibe_on_blocked(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnLocked);

  layer_add_child(&data->window.layer, menu_layer_get_layer(menu_layer));
}

static void prv_debugging_window_unload(Window *window) {
  SettingsSystemData *data = (SettingsSystemData *)window_get_user_data(window);
  menu_layer_deinit(&data->menu_layer);
  prv_deinit_status_bar(&data->status_layer);
}

static void prv_debugging_window_push(SettingsSystemData *data) {
  window_init(&data->window, WINDOW_NAME("Debugging"));
  window_set_user_data(&data->window, data);
  window_set_window_handlers(&data->window, &(WindowHandlers){
                                              .load = prv_debugging_window_load,
                                              .unload = prv_debugging_window_unload,
                                            });

  app_window_stack_push(&data->window, true);
}

// Debugging interstitial
/////////////////////////

// Only show this once per boot.
static bool s_debugging_interstitial_confirmed = false;

static void prv_debugging_confirm_cb(ClickRecognizerRef recognizer, void *context) {
  ConfirmationDialog *dialog = (ConfirmationDialog *)context;
  SettingsSystemData *data =
      (SettingsSystemData *)actionable_dialog_get_user_data((ActionableDialog *)dialog);

  confirmation_dialog_pop(dialog);

  s_debugging_interstitial_confirmed = true;
  prv_debugging_window_push(data);
}

static void prv_debugging_interstitial_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_debugging_confirm_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_confirm_pop);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_confirm_pop);
}

static void prv_debugging_interstitial_trigger(SettingsSystemData *context) {
  if (s_debugging_interstitial_confirmed) {
    prv_debugging_window_push(context);
    return;
  }

  ConfirmationDialog *confirmation_dialog =
      prv_settings_confirm("Debugging confirmation", pbl_i18n_noop("PebbleOS developers only!"),
                           RESOURCE_ID_GENERIC_WARNING_SMALL);
  actionable_dialog_set_user_data((ActionableDialog *)confirmation_dialog, (void *)context);
  confirmation_dialog_set_click_config_provider(confirmation_dialog,
                                                prv_debugging_interstitial_click_config);
  app_confirmation_dialog_push(confirmation_dialog);
}

// Certification Window
///////////////////////

int16_t prv_certification_get_cell_height_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                                   void *context) {
  return PBL_IF_RECT_ELSE(menu_cell_basic_cell_height(),
                          (menu_layer_is_index_selected(menu_layer, cell_index)
                               ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                               : MENU_CELL_ROUND_UNFOCUSED_TALL_CELL_HEIGHT));
}

static void prv_draw_mark_with_inversion(GContext *ctx, GBitmap *mark, const GRect *box,
                                         bool inverted) {
  graphics_context_set_compositing_mode(ctx, GCompOpTint);
  graphics_draw_bitmap_in_rect(ctx, mark, box);
}

static int16_t prv_draw_generic_mark(GContext *ctx, GBitmap *mark, GPoint origin, bool highlight) {
  GRect box = (GRect){.origin = origin, .size = mark->bounds.size};
  prv_draw_mark_with_inversion(ctx, mark, &box, highlight);
  return origin.x + box.size.w;
}

#define MARK_PADDING 10

#if PBL_RECT
static void prv_draw_rt_cell_rect(GContext *ctx, const Layer *cell_layer, GBitmap *mark,
                                  const char *text, [[maybe_unused]] bool is_selected) {
  int16_t x = (MARK_PADDING / 2);
  GRect box = cell_layer->bounds;
  const bool highlight = menu_cell_layer_is_highlighted(cell_layer);
  const int16_t vertical_padding = 6;
  const GPoint mark_origin = GPoint(x, vertical_padding);
  x = prv_draw_generic_mark(ctx, mark, mark_origin, highlight) + (MARK_PADDING / 2);
  box.origin.x = x;
  box.origin.y += 8;
  box.size.w -= x;
  box.size.h -= 8;
  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill, GTextAlignmentLeft, nullptr);
}
#endif

#if PBL_ROUND
static void prv_draw_rt_cell_round(GContext *ctx, const Layer *cell_layer, GBitmap *mark,
                                   const char *text, bool is_selected) {
  GRect rt_rect = cell_layer->bounds;
  const int16_t horizontal_padding = 10;
  const int16_t vertical_padding = is_selected ? 6 : 0;
  rt_rect = grect_inset_internal(rt_rect, horizontal_padding, vertical_padding);

  // Calculate where the mark should be drawn
  const GSize mark_size = mark->bounds.size;
  GRect mark_rect = (GRect){.size = mark_size};
  // If the cell is selected, align the mark at the top center so we can draw the text below it
  const GAlign alignment = is_selected ? GAlignTop : GAlignCenter;
  grect_align(&mark_rect, &rt_rect, alignment, true /* clip */);

  // Draw the mark
  const bool highlight = menu_cell_layer_is_highlighted(cell_layer);
  prv_draw_generic_mark(ctx, mark, mark_rect.origin, highlight);

  // Only draw the text if the cell is selected
  if (is_selected) {
    const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
    GRect text_rect = rt_rect;
    text_rect.size.h = fonts_get_font_height(font);
    grect_align(&text_rect, &rt_rect, GAlignBottom, true /* clip */);
    graphics_draw_text(ctx, text, font, text_rect, GTextOverflowModeFill, GTextAlignmentCenter,
                       nullptr);
  }
}
#endif

static void prv_draw_rt_cell(GContext *ctx, const Layer *cell_layer, SystemCertificationData *cd,
                             bool is_selected, const void *arg1, const void *arg2) {
  GBitmap *mark = (GBitmap *)arg1;
  const char *text = arg2;
  PBL_IF_RECT_ELSE(prv_draw_rt_cell_rect, prv_draw_rt_cell_round)(ctx, cell_layer, mark, text,
                                                                  is_selected);
}

#if PBL_ROUND
static void prv_draw_fcc_cell_round(GContext *ctx, const GRect *cell_layer_bounds,
                                    const char *fcc_title, const char *fcc_number_subtitle,
                                    GBitmap *fcc_mark_icon, bool cell_is_selected,
                                    bool cell_is_highlighted) {
  const GFont fcc_title_font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const int16_t fcc_title_font_cap_padding = 10;
  const GFont fcc_number_subtitle_font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
  const uint8_t fcc_title_height = fonts_get_font_height(fcc_title_font);
  const uint8_t fcc_number_subtitle_height = fonts_get_font_height(fcc_number_subtitle_font);
  const GTextOverflowMode text_overflow_mode = GTextOverflowModeFill;

  graphics_context_set_text_color(
      ctx, cell_is_highlighted ? PBL_IF_COLOR_ELSE(GColorWhite, system_theme_get_bg_color())
                               : system_theme_get_fg_color());

  // Calculate the container of the FCC cell content and center it within the cell
  const int16_t title_and_icon_width = 50;
  GRect container_rect =
      (GRect){.size = GSize(title_and_icon_width, fcc_title_height - fcc_title_font_cap_padding)};
  if (cell_is_selected) {
    // Note that we don't subtract the subtitle font's cap padding from the container height
    // because it exactly matches the vertical spacing we want between the title and subtitle
    container_rect.size.h += fcc_number_subtitle_height;
  }
  grect_align(&container_rect, cell_layer_bounds, GAlignCenter, true /* clip */);

  // Draw the FCC title in the top left of the container
  // We'll reuse this box for the title, subtitle, and icon frames
  GRect box = (GRect){.size = GSize(container_rect.size.w, fcc_title_height)};
  grect_align(&box, &container_rect, GAlignTopLeft, true /* clip */);
  box.origin.y -= fcc_title_font_cap_padding;
  graphics_draw_text(ctx, fcc_title, fcc_title_font, box, text_overflow_mode, GTextAlignmentLeft,
                     nullptr);

  // If the cell is selected, draw the FCC # subtitle centered at the bottom of the container
  if (cell_is_selected) {
    const int16_t fcc_number_subtitle_width = 60;
    box.size = GSize(fcc_number_subtitle_width, fcc_number_subtitle_height);
    // Note that we don't clip when we align the subtitle frame because it is wider than the
    // combined width of the title and icon
    grect_align(&box, &container_rect, GAlignBottom, false /* clip */);
    graphics_draw_text(ctx, fcc_number_subtitle, fcc_number_subtitle_font, box, text_overflow_mode,
                       GTextAlignmentCenter, nullptr);
  }

  // Align the FCC mark icon to be drawn in the top right of the container
  box.size = fcc_mark_icon->bounds.size;
  grect_align(&box, &container_rect, GAlignTopRight, true /* clip */);
  prv_draw_mark_with_inversion(ctx, fcc_mark_icon, &box, cell_is_highlighted);
}
#endif

static void prv_draw_fcc_cell(GContext *ctx, const Layer *cell_layer, SystemCertificationData *cd,
                              bool is_selected, const void *arg1, const void *arg2) {
  const char *title = arg1;
  const char *subtitle = arg2;
  const bool highlight = menu_cell_layer_is_highlighted(cell_layer);
  GBitmap *mark = &cd->fcc_mark;
#if PBL_RECT
  menu_cell_basic_draw(ctx, cell_layer, title, subtitle, nullptr);
  // FCC has a mark in the top right of its cell
  const GPoint mark_origin = GPoint(119, 7);
  const GRect box = (GRect){.origin = mark_origin, .size = mark->bounds.size};
  prv_draw_mark_with_inversion(ctx, mark, &box, highlight);
#else
  prv_draw_fcc_cell_round(ctx, &cell_layer->bounds, title, subtitle, mark, is_selected, highlight);
#endif
}

static void prv_draw_regulatory_marks_cell(GContext *ctx, const Layer *cell_layer,
                                           SystemCertificationData *cd, bool is_selected,
                                           const void *arg1, const void *arg2) {
  const GRect *cell_layer_bounds = &cell_layer->bounds;
  uint32_t start_idx = (uintptr_t)arg1;
  uint32_t num_marks = (uintptr_t)arg2;
  // Calculate rect containing generic marks
  GSize overall_size = GSize(MARK_PADDING * (num_marks + 1), 0);
  for (uint32_t i = 0; i < num_marks; i++) {
    const GSize mark_size = cd->regulatory_marks[start_idx + i]->bounds.size;
    overall_size.h = PBL_MAX(overall_size.h, mark_size.h);
    overall_size.w += mark_size.w;
  }
  GRect regulatory_marks_rect = (GRect){.size = overall_size};
  // Align the rect based on the display shape
  const GAlign alignment = PBL_IF_RECT_ELSE(GAlignLeft, GAlignCenter);
  grect_align(&regulatory_marks_rect, cell_layer_bounds, alignment,
              /* clip */ true);
  // Draw the regulatory marks
  GPoint mark_origin = regulatory_marks_rect.origin;
  mark_origin.x += MARK_PADDING;
  const bool highlight = menu_cell_layer_is_highlighted(cell_layer);
  for (uint32_t i = 0; i < num_marks; i++) {
    GBitmap *mark = cd->regulatory_marks[start_idx + i];
    // Vertically center the icon in the cell
    mark_origin.y = (cell_layer_bounds->size.h - mark->bounds.size.h) / 2;
    // Draw the icon and advance the x coordinate for drawing the next icon
    mark_origin.x = prv_draw_generic_mark(ctx, mark, mark_origin, highlight) + MARK_PADDING;
  }
}

static void prv_append_certification_menu(SystemCertificationData *cd,
                                          SystemCertificationMenuItem *item) {
  PBL_ASSERTN(item->draw_cell_fn);
  cd->menu_items = app_realloc(cd->menu_items, sizeof(*cd->menu_items) * ++cd->menu_count);
  PBL_ASSERTN(cd->menu_items);
  cd->menu_items[cd->menu_count - 1] = *item;
}

static void prv_append_regulatory_compliance_mark(SystemCertificationData *cd, GBitmap *mark) {
  // Determine whether adding this mark overflows the cell, necessitating
  // another cell for this mark.
  uint16_t mark_width = mark->bounds.size.w;
  if (cd->current_regulatory_marks_cell_width + mark_width >= PBL_DISPLAY_WIDTH) {
    // Flush the current marks to a cell and start a new one.
    prv_append_certification_menu(
        cd, &(SystemCertificationMenuItem){
              .draw_cell_fn = prv_draw_regulatory_marks_cell,
              .arg1 = (void *)(uintptr_t)cd->current_regulatory_marks_cell_start_idx,
              .arg2 = (void *)(uintptr_t)cd->num_regulatory_marks_in_current_cell,
            });
    cd->current_regulatory_marks_cell_start_idx += cd->num_regulatory_marks_in_current_cell;
    cd->num_regulatory_marks_in_current_cell = 0;
    cd->current_regulatory_marks_cell_width = 0;
  }

  cd->regulatory_marks =
      app_realloc(cd->regulatory_marks, sizeof(GBitmap *) * ++cd->regulatory_marks_count);
  PBL_ASSERTN(cd->regulatory_marks);
  cd->regulatory_marks[cd->regulatory_marks_count - 1] = mark;
  cd->num_regulatory_marks_in_current_cell++;
  cd->current_regulatory_marks_cell_width += mark_width + MARK_PADDING;
}

static void prv_finished_appending_regulatory_compliance_marks(SystemCertificationData *cd) {
  if (cd->num_regulatory_marks_in_current_cell) {
    prv_append_certification_menu(
        cd, &(SystemCertificationMenuItem){
              .draw_cell_fn = prv_draw_regulatory_marks_cell,
              .arg1 = (void *)(uintptr_t)cd->current_regulatory_marks_cell_start_idx,
              .arg2 = (void *)(uintptr_t)cd->num_regulatory_marks_in_current_cell,
            });
  }
}

static void prv_draw_regulatory_id_cell(GContext *ctx, const Layer *cell_layer,
                                        SystemCertificationData *cd, bool is_selected,
                                        const void *arg1, const void *arg2) {
  const char *title = arg1;
  const char *subtitle = arg2;
  menu_cell_basic_draw(ctx, cell_layer, title, subtitle, nullptr);
}

static void prv_draw_korea_regulatory_cell(GContext *ctx, const Layer *cell_layer,
                                           SystemCertificationData *cd, bool is_selected,
                                           const void *arg1, const void *arg2) {
  const char *title = arg1;
  const char *subtitle = pbl_i18n_get("See details...", title);
  menu_cell_basic_draw(ctx, cell_layer, title, subtitle, nullptr);
  pbl_i18n_free(subtitle, title);
}

static void prv_certification_draw_row_callback(GContext *ctx, const Layer *cell_layer,
                                                MenuIndex *cell_index, void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  PBL_ASSERTN(cell_index->section == 0);

  SystemCertificationData *cd = &data->certification_data;
  const bool is_selected = menu_layer_is_index_selected(&data->menu_layer, cell_index);
  SystemCertificationMenuItem *const item = &cd->menu_items[cell_index->row];
  item->draw_cell_fn(ctx, cell_layer, cd, is_selected, item->arg1, item->arg2);
}

static uint16_t prv_certification_get_num_rows_callback(MenuLayer *menu_layer,
                                                        uint16_t section_index, void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  return data->certification_data.menu_count;
}

static void prv_push_kcc_window(SystemCertificationData *data);

static void prv_certification_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                              void *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  SystemCertificationData *cd = &data->certification_data;
  if (cell_index->row < cd->menu_count && cd->menu_items[cell_index->row].select_cb) {
    cd->menu_items[cell_index->row].select_cb(cd);
  }
}

static void prv_certification_window_load(Window *window) {
  SettingsSystemData *data = (SettingsSystemData *)window_get_user_data(window);

  prv_init_status_bar(&data->status_layer, &data->window, pbl_i18n_get("Certification", data));

  SystemCertificationData *cd = &data->certification_data;
  *cd = (SystemCertificationData){};

  // Load up the assets
  gbitmap_init_with_resource(&cd->fcc_mark, RESOURCE_ID_SYSTEM_FCC_MARK);
  gbitmap_init_with_resource(&cd->kcc_mark, RESOURCE_ID_SYSTEM_KCC_MARK);
  gbitmap_init_with_resource(&cd->ce_mark, RESOURCE_ID_SYSTEM_CE_MARK);
  gbitmap_init_with_resource(&cd->weee_mark, RESOURCE_ID_SYSTEM_WEEE_MARK);
  gbitmap_init_with_resource(&cd->ukca_mark, RESOURCE_ID_SYSTEM_UKCA_MARK);
  gbitmap_init_with_resource(&cd->r_mark, RESOURCE_ID_SYSTEM_R_MARK);
  gbitmap_init_with_resource(&cd->t_mark, RESOURCE_ID_SYSTEM_T_MARK);
  gbitmap_init_with_resource(&cd->aus_rcm_mark, RESOURCE_ID_SYSTEM_AUS_RCM_MARK);
  gbitmap_init_with_resource(&cd->nom_nyce_mark, RESOURCE_ID_SYSTEM_NOM_NYCE_MARK);

  // Construct the certification menu
  const RegulatoryFlags *flags = prv_get_regulatory_flags();

  // Add company name
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Company", data),
                                      .arg2 = prv_get_company_name(),
                                    });

  // Add model from MFG storage
  prv_get_model(cd->model_buffer);
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Product Model", data),
                                      .arg2 = cd->model_buffer,
                                    });

  // Add product type
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Product Type", data),
                                      .arg2 = prv_get_product_type(),
                                    });

  // Add trademark
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Trademark", data),
                                      .arg2 = prv_get_trademark(),
                                    });

  // Add place of origin
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Place of Origin", data),
                                      .arg2 = prv_get_place_of_origin(),
                                    });

  // Add DC input
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("DC Input", data),
                                      .arg2 = prv_get_dc_input(),
                                    });

  // Add rated voltage
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Rated Voltage", data),
                                      .arg2 = prv_get_rated_voltage(),
                                    });

  // Add milliampere-hour
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Milliampere-hour", data),
                                      .arg2 = prv_get_milliampere_hour(),
                                    });

  // Add watt-hour
  prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                      .draw_cell_fn = prv_draw_regulatory_id_cell,
                                      .arg1 = pbl_i18n_get("Watt-hour", data),
                                      .arg2 = prv_get_watt_hour(),
                                    });

  if (flags->has_usa_fcc) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_fcc_cell,
                                        .arg1 = "FCC",
                                        .arg2 = prv_get_usa_fcc_id(),
                                      });
  }
  if (flags->has_canada_ic) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_regulatory_id_cell,
                                        .arg1 = pbl_i18n_get("Canada IC", data),
                                        .arg2 = prv_get_canada_ic_id(),
                                      });
  }
  if (flags->has_canada_ised) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_regulatory_id_cell,
                                        .arg1 = pbl_i18n_get("Canada ISED", data),
                                        .arg2 = prv_get_canada_ised_id(),
                                      });
  }
  if (flags->has_china_cmiit) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_regulatory_id_cell,
                                        .arg1 = "CMIIT ID",
                                        .arg2 = prv_get_china_cmiit_id(),
                                      });
  }
  if (flags->has_korea_kcc) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_korea_regulatory_cell,
                                        .arg1 = pbl_i18n_get("South Korea KCC", data),
                                        .select_cb = prv_push_kcc_window,
                                      });
  }
  if (flags->has_mexico_nom_nyce) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_regulatory_id_cell,
                                        .arg1 = "IFETEL",
                                        .arg2 = prv_get_mexico_ifetel_id(),
                                      });
  }

  if (flags->has_korea_kcc) {
    prv_append_regulatory_compliance_mark(cd, &cd->kcc_mark);
  }
  if (flags->has_eu_ce) {
    prv_append_regulatory_compliance_mark(cd, &cd->ce_mark);
  }
  if (flags->has_eu_weee) {
    prv_append_regulatory_compliance_mark(cd, &cd->weee_mark);
  }
  if (flags->has_ukca) {
    prv_append_regulatory_compliance_mark(cd, &cd->ukca_mark);
  }
  if (flags->has_australia_rcm) {
    prv_append_regulatory_compliance_mark(cd, &cd->aus_rcm_mark);
  }
  if (flags->has_mexico_nom_nyce) {
    prv_append_regulatory_compliance_mark(cd, &cd->nom_nyce_mark);
  }
  prv_finished_appending_regulatory_compliance_marks(cd);

  if (flags->has_japan_telec_r) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_rt_cell,
                                        .arg1 = &cd->r_mark,
                                        .arg2 = prv_get_japan_telec_r_id()
                                      });
  }
  if (flags->has_japan_telec_t) {
    prv_append_certification_menu(cd, &(SystemCertificationMenuItem){
                                        .draw_cell_fn = prv_draw_rt_cell,
                                        .arg1 = &cd->t_mark,
                                        .arg2 = prv_get_japan_telec_t_id()
                                      });
  }

  // Create the menu
  MenuLayer *menu_layer = &data->menu_layer;
  GRect bounds = data->window.layer.bounds;
  const GEdgeInsets menu_layer_insets = (GEdgeInsets){
    .top = STATUS_BAR_LAYER_HEIGHT,
    .bottom = PBL_IF_RECT_ELSE(0, STATUS_BAR_LAYER_HEIGHT)
  };
  bounds = grect_inset(bounds, menu_layer_insets);
  menu_layer_init(menu_layer, &bounds);
  menu_layer_set_callbacks(menu_layer, data,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_certification_get_num_rows_callback,
                             .get_cell_height = prv_certification_get_cell_height_callback,
                             .draw_row = prv_certification_draw_row_callback,
                             .select_click = prv_certification_select_callback,
                           });
  menu_layer_set_click_config_onto_window(menu_layer, &data->window);
  menu_layer_set_scroll_wrap_around(menu_layer, shell_prefs_get_menu_scroll_wrap_around_enable());
  menu_layer_set_scroll_vibe_on_wrap(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnWrapAround);
  menu_layer_set_scroll_vibe_on_blocked(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnLocked);

  layer_add_child(&data->window.layer, menu_layer_get_layer(menu_layer));
}

static void prv_certification_window_unload(Window *window) {
  SettingsSystemData *data = (SettingsSystemData *)window_get_user_data(window);

  menu_layer_deinit(&data->menu_layer);

  gbitmap_deinit(&data->certification_data.fcc_mark);
  gbitmap_deinit(&data->certification_data.kcc_mark);
  gbitmap_deinit(&data->certification_data.ce_mark);
  gbitmap_deinit(&data->certification_data.weee_mark);
  gbitmap_deinit(&data->certification_data.ukca_mark);
  gbitmap_deinit(&data->certification_data.r_mark);
  gbitmap_deinit(&data->certification_data.t_mark);
  gbitmap_deinit(&data->certification_data.aus_rcm_mark);
  gbitmap_deinit(&data->certification_data.nom_nyce_mark);

  app_free(data->certification_data.regulatory_marks);
  app_free(data->certification_data.menu_items);

  prv_deinit_status_bar(&data->status_layer);
}

static void prv_certification_window_push(SettingsSystemData *data) {
  window_init(&data->window, WINDOW_NAME("System Certification"));
  window_set_user_data(&data->window, data);
  window_set_window_handlers(&data->window, &(WindowHandlers){
                                              .load = prv_certification_window_load,
                                              .unload = prv_certification_window_unload,
                                            });
  app_window_stack_push(&data->window, true);
}

static void prv_kcc_window_load(Window *window) {
  SystemCertificationData *data = (SystemCertificationData *)window_get_user_data(window);
  Layer *window_layer = window_get_root_layer(window);

  const char *title = pbl_i18n_get("South Korea KCC", data);
  prv_init_status_bar(&data->status_layer, &data->kcc_window, title);

  GRect window_bounds = window_layer->bounds;

  // Calculate the bounding rect for the certification content and center it in the window
  GBitmap *bmp = &data->kcc_mark;
  const GSize bmp_size = bmp->bounds.size;
  const GFont title_text_font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const GSize title_text_size = GSize(window_bounds.size.w, fonts_get_font_height(title_text_font));
  const GFont info_text_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  const GSize info_text_size = GSize(window_bounds.size.w, fonts_get_font_height(info_text_font));
  const int16_t vertical_spacing = 3;
  GRect certification_rect = (GRect){
    .size = GSize(window_bounds.size.w,
                  bmp_size.h + title_text_size.h + info_text_size.h + vertical_spacing)
  };
  grect_align(&certification_rect, &window_bounds, GAlignCenter, true /* clip */);

  GRect bmp_frame = (GRect){.size = bmp_size};
  grect_align(&bmp_frame, &certification_rect, GAlignTop, true /* clip */);
  bitmap_layer_init(&data->bmp_layer, &bmp_frame);
  bitmap_layer_set_bitmap(&data->bmp_layer, bmp);
  bitmap_layer_set_compositing_mode(&data->bmp_layer, GCompOpAssign);
  layer_add_child(window_layer, bitmap_layer_get_layer(&data->bmp_layer));

  GRect title_text_frame = (GRect){.size = title_text_size};
  const int16_t title_text_internal_padding = 5;
  title_text_frame.origin.y =
      bmp_frame.origin.y + bmp_size.h + vertical_spacing - title_text_internal_padding;
  text_layer_init_with_parameters(&data->title_text, &title_text_frame, title, title_text_font,
                                  GColorBlack, GColorClear, GTextAlignmentCenter,
                                  GTextOverflowModeTrailingEllipsis);
  text_layer_set_text_color_follows_theme(&data->title_text);
  layer_add_child(window_layer, text_layer_get_layer(&data->title_text));

  GRect info_text_frame = (GRect){.size = info_text_size};
  info_text_frame.origin.y = title_text_frame.origin.y + title_text_size.h + vertical_spacing;
  text_layer_init_with_parameters(&data->info_text, &info_text_frame, prv_get_korea_kcc_id(),
                                  info_text_font, GColorBlack, GColorClear, GTextAlignmentCenter,
                                  GTextOverflowModeTrailingEllipsis);
  text_layer_set_text_color_follows_theme(&data->info_text);
  layer_add_child(window_layer, text_layer_get_layer(&data->info_text));
}

static void prv_kcc_window_unload(Window *window) {
  SystemCertificationData *data = (SystemCertificationData *)window_get_user_data(window);
  prv_deinit_status_bar(&data->status_layer);
  bitmap_layer_deinit(&data->bmp_layer);
  text_layer_deinit(&data->title_text);
  text_layer_deinit(&data->info_text);
  pbl_i18n_free_all(data);
}

static void prv_push_kcc_window(SystemCertificationData *data) {
  window_init(&data->kcc_window, WINDOW_NAME("System KCC"));
  window_set_user_data(&data->kcc_window, data);
  window_set_window_handlers(&data->kcc_window, &(WindowHandlers){
                                                  .load = prv_kcc_window_load,
                                                  .unload = prv_kcc_window_unload,
                                                });
  app_window_stack_push(&data->kcc_window, true);
}

// Callbacks for the main settings filter list menu.
////////////////////////////////////////////////////

// Select pressed in the shutdown dialog, so its release confirms.
static bool s_shutdown_pressed;

static void prv_shutdown_press_cb(ClickRecognizerRef recognizer, void *context) {
  s_shutdown_pressed = true;
}

// On release, as a key that wakes the system would wake it again if still held at power-off.
// A release whose press came before the dialog is not a confirmation.
static void prv_shutdown_confirm_cb(ClickRecognizerRef recognizer, void *context) {
  if (!s_shutdown_pressed) {
    return;
  }

  actionable_dialog_pop((ActionableDialog *)context);
  pbl_power_off();
}

static void prv_shutdown_back_cb(ClickRecognizerRef recognizer, void *context) {
  actionable_dialog_pop((ActionableDialog *)context);
}

static void prv_shutdown_click_provider(void *context) {
  window_raw_click_subscribe(BUTTON_ID_SELECT, prv_shutdown_press_cb, prv_shutdown_confirm_cb,
                             nullptr);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_shutdown_back_cb);
}

static void prv_shutdown_cb(void *data) {
  s_shutdown_pressed = false;

  ActionableDialog *a_dialog = actionable_dialog_create("Shutdown");
  Dialog *dialog = actionable_dialog_get_dialog(a_dialog);

  actionable_dialog_set_action_bar_type(a_dialog, DialogActionBarConfirm, nullptr);
  actionable_dialog_set_click_config_provider(a_dialog, prv_shutdown_click_provider);

  dialog_set_text_color(dialog, GColorWhite);
  dialog_set_background_color(dialog, GColorCobaltBlue);
  dialog_set_text(dialog, pbl_i18n_get("Do you want to shut down?", a_dialog));
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_QUESTION_LARGE);

  pbl_i18n_free_all(a_dialog);

  actionable_dialog_push(a_dialog, modal_manager_get_window_stack(ModalPriorityGeneric));
}

static void prv_deinit_cb(SettingsCallbacks *context) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  pbl_i18n_free_all(data);
}

static void prv_draw_row_cb(SettingsCallbacks *context, GContext *ctx, const Layer *cell_layer,
                            uint16_t row, bool selected) {
  SettingsSystemData *data = (SettingsSystemData *)context;
  const char *subtitle = nullptr;
  PBL_ASSERTN(row < SystemMenuItem_Count);
  switch (row) {
    case SystemMenuItemStationaryToggle:
      subtitle = stationary_get_enabled() ? pbl_i18n_get("On", data) : pbl_i18n_get("Off", data);
      break;
    case SystemMenuItemButtonLock:
      subtitle =
          pbl_i18n_get(s_button_lock_hold_labels[prv_button_lock_get_selection_index()], data);
      break;
    case SystemMenuItemShutDown:
    case SystemMenuItemInformation:
    case SystemMenuItemCertification:
    case SystemMenuItemDebugging:
    case SystemMenuItemFactoryReset:
    case SystemMenuItem_Count:
      break;
    default:
      pbl_panic();
  }
  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(s_item_titles[row], data), subtitle, nullptr);
}

void factory_reset_select_callback(int index, void *context) {
  settings_factory_reset_window_push();
}

static void prv_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  SettingsSystemData *data = (SettingsSystemData *)context;

  switch (row) {
    case SystemMenuItemInformation:
      prv_information_window_push(data);
      break;
    case SystemMenuItemCertification:
      prv_certification_window_push(data);
      break;
    case SystemMenuItemStationaryToggle:
      stationary_set_enabled(!stationary_get_enabled());
      break;
    case SystemMenuItemButtonLock:
      prv_button_lock_submenu_push();
      break;
    case SystemMenuItemShutDown:
      launcher_task_add_callback(prv_shutdown_cb, 0);
      break;
    case SystemMenuItemDebugging:
      prv_debugging_interstitial_trigger(data);
      break;
    case SystemMenuItemFactoryReset:
      settings_factory_reset_window_push();
      break;
    default:
      pbl_panic();
  }
  settings_menu_reload_data(SettingsMenuItemSystem);
}

static uint16_t prv_num_rows_cb(SettingsCallbacks *context) {
  return SystemMenuItem_Count;
}

static Window *prv_init(void) {
  SettingsSystemData *data = app_malloc_check(sizeof(SettingsSystemData));
  *data = (SettingsSystemData){};

  data->callbacks = (SettingsCallbacks){
    .deinit = prv_deinit_cb,
    .draw_row = prv_draw_row_cb,
    .select_click = prv_select_click_cb,
    .num_rows = prv_num_rows_cb,
  };

  return settings_window_create(SettingsMenuItemSystem, &data->callbacks);
}

const SettingsModuleMetadata *settings_system_get_info(void) {
  static const SettingsModuleMetadata s_module_info = {
    .name = pbl_i18n_noop("System"),
    .init = prv_init,
  };

  return &s_module_info;
}
