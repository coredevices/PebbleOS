/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "content_size.h"
#include "window.h"

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/apps/system/settings/menu.h>
#include <pebble/apps/system/settings/option_menu.h>
#include <pebble/graphics/ui/action_menu_window_private.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/notifications/alerts_private.h>
#include <pebble/services/timeline/notification_layout.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/option_menu_window.h>
#include <pebble/ui/ui.h>

// Offset between vibe intensity menu item index and vibe intensity enum values
#define INTENSITY_ROW_OFFSET 1

typedef struct {
  SettingsCallbacks callbacks;
  struct pbl_wire_subscriber battery_connection_subscriber;
} SettingsNotificationsData;

enum NotificationsItem {
  NotificationsItemFilter,
  NotificationsItemTextSize,
  NotificationsItemWindowTimeout,
#if PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE
  NotificationsItemDesignStyle,
#endif
  NotificationsItemVibeDelay,
  NotificationsItemBacklight,
  NotificationsItemCallBacklight,
  NotificationsItemGroupBySender,
  NotificationsItemStatusBarStyle,
  NotificationsItem_Count,
};

// Filter Alerts
//////////////////////////

#define NUM_ALERT_MODES_IN_LIST 3

// These aren't all of the values of AlertMask, so to add extra ones you have to update both of
// these arrays

static const AlertMask s_alert_mode_values[NUM_ALERT_MODES_IN_LIST] = {
  AlertMaskAllOn,
  AlertMaskPhoneCalls,
  AlertMaskAllOff,
};

static const char *s_alert_mode_labels[NUM_ALERT_MODES_IN_LIST] = {
  pbl_i18n_noop("Allow All Notifications"),
  pbl_i18n_noop("Allow Phone Calls Only"),
  pbl_i18n_noop("Mute All Notifications"),
};

static const char *prv_alert_mask_to_label(AlertMask mask) {
  for (uint32_t i = 0; i < NUM_ALERT_MODES_IN_LIST; i++) {
    if (s_alert_mode_values[i] == mask) {
      return s_alert_mode_labels[i];
    }
  }
  return "???";
}

static void prv_filter_menu_select(OptionMenu *option_menu, int selection, void *context) {
  alerts_set_mask(s_alert_mode_values[selection]);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_filter_menu_push(SettingsNotificationsData *data) {
  AlertMask mask = alerts_get_mask();
  size_t cycle_len = PBL_ARRAY_SIZE(s_alert_mode_values);
  size_t index = 0;
  for (size_t i = 0; i < cycle_len; i++) {
    if (s_alert_mode_values[i] == mask) {
      index = i;
      break;
    }
  }
  const OptionMenuCallbacks callbacks = {
    .select = prv_filter_menu_select,
  };
  /// The option in the Settings app for filtering notifications by type.
  const char *title = pbl_i18n_noop("Filter");
  settings_option_menu_push(title, OptionMenuContentType_DoubleLine, index, &callbacks, cycle_len,
                            true /* icons_enabled */, s_alert_mode_labels, data);
}

// Text Size
////////////////////////

enum {
  NotificationsTextSizeSystem = SettingsContentSizeCount,
  NotificationsTextSizeCount,
};

static const char *s_text_size_names[NotificationsTextSizeCount] = {
  [SettingsContentSize_Small] = pbl_i18n_noop("Smaller"),
  [SettingsContentSize_Default] = pbl_i18n_ctx_noop("TextSize", "Default"),
  [SettingsContentSize_Large] = pbl_i18n_noop("Larger"),
  /// Notification text size option that follows the system Text Size setting
  [NotificationsTextSizeSystem] = pbl_i18n_noop("Same as System"),
};

static int prv_text_size_get_selection_index(void) {
  const PreferredContentSize size = alerts_preferences_get_notification_content_size();
  return (size == NotificationContentSizeSystem) ? NotificationsTextSizeSystem
                                                 : settings_content_size_from_preferred_size(size);
}

static void prv_text_size_menu_select(OptionMenu *option_menu, int selection, void *context) {
  alerts_preferences_set_notification_content_size(
      (selection == NotificationsTextSizeSystem)
          ? NotificationContentSizeSystem
          : settings_content_size_to_preferred_size(selection));
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_text_size_menu_push(SettingsNotificationsData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_text_size_menu_select,
  };
  /// The option in the Settings app for choosing the text size of notifications.
  const char *title = pbl_i18n_noop("Text Size");
  settings_option_menu_push(
      title, OptionMenuContentType_SingleLine, prv_text_size_get_selection_index(), &callbacks,
      NotificationsTextSizeCount, true /* icons_enabled */, s_text_size_names, data);
}

// Window Timeout
////////////////////////

// NOTE: Keep the following two arrays in sync and with the same size.
static const uint32_t s_window_timeouts_ms[] = {
  NOTIF_WINDOW_TIMEOUT_MIN,     30 * PBL_MSEC_PER_SEC, 1 * PBL_MSEC_PER_MIN,
  NOTIF_WINDOW_TIMEOUT_DEFAULT, 10 * PBL_MSEC_PER_MIN, NOTIF_WINDOW_TIMEOUT_INFINITE
};

static const char *s_window_timeouts_labels[] = {
  /// 15 Second Notification Window Timeout
  pbl_i18n_noop("15 Seconds"),
  /// 30 Second Notification Window Timeout
  pbl_i18n_noop("30 Seconds"),
  /// 1 Minute Notification Window Timeout
  pbl_i18n_noop("1 Minute"),
  /// 3 Minute Notification Window Timeout
  pbl_i18n_noop("3 Minutes"),
  /// 10 Minute Notification Window Timeout
  pbl_i18n_noop("10 Minutes"),
  /// No Notification Window Timeout
  pbl_i18n_noop("None"),
};

static_assert(PBL_ARRAY_SIZE(s_window_timeouts_ms) == PBL_ARRAY_SIZE(s_window_timeouts_labels), "");

static int prv_window_timeout_get_selection_index(void) {
  const int DEFAULT_IDX = 3;
  // Double check no one has fudged with the order and the fallback/default
  PBL_ASSERTN(s_window_timeouts_ms[DEFAULT_IDX] == NOTIF_WINDOW_TIMEOUT_DEFAULT);

  const uint32_t timeout_ms = alerts_preferences_get_notification_window_timeout_ms();
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_window_timeouts_ms); i++) {
    if (s_window_timeouts_ms[i] == timeout_ms) {
      return i;
    }
  }
  // Should never happen (only should happen if we remove a timeout and don't migrate the user
  // to a new setting automatically
  return DEFAULT_IDX;
}

static void prv_window_timeout_menu_select(OptionMenu *option_menu, int selection, void *context) {
  alerts_preferences_set_notification_window_timeout_ms(s_window_timeouts_ms[selection]);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_window_timeout_menu_push(SettingsNotificationsData *data) {
  const int index = prv_window_timeout_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_window_timeout_menu_select,
  };
  /// Status bar title for the Notification Window Timeout settings screen
  const char *title = pbl_i18n_noop("Timeout");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_window_timeouts_labels), true /* icons_enabled */,
                            s_window_timeouts_labels, data);
}

// Design Style
////////////////////////

#if PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE
static const char *s_design_style_labels[] = {
  /// Standard notification design option (default)
  pbl_i18n_noop("Classic"),
  /// Alternative notification design option
  pbl_i18n_noop("Flat Black"),
};

static int prv_design_style_get_selection_index(void) {
  return alerts_preferences_get_notification_alternative_design() ? 1 : 0;
}

static void prv_design_style_menu_select(OptionMenu *option_menu, int selection, void *context) {
  alerts_preferences_set_notification_alternative_design(selection == 1);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_design_style_menu_push(SettingsNotificationsData *data) {
  const int index = prv_design_style_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_design_style_menu_select,
  };
  /// Status bar title for the Notification Design Style settings screen
  const char *title = pbl_i18n_noop("Banner Style");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_design_style_labels), true /* icons_enabled */,
                            s_design_style_labels, data);
}
#endif /* PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE */

// Vibe Delay
////////////////////////

static const char *s_vibe_delay_labels[] = {
  /// Vibrate at the beginning of notification animation (immediate)
  pbl_i18n_noop("Beginning"),
  /// Vibrate at the end of notification animation (delayed)
  pbl_i18n_noop("End"),
};

static int prv_vibe_delay_get_selection_index(void) {
  return alerts_preferences_get_notification_vibe_delay() ? 1 : 0;
}

static void prv_vibe_delay_menu_select(OptionMenu *option_menu, int selection, void *context) {
  alerts_preferences_set_notification_vibe_delay(selection == 1);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_vibe_delay_menu_push(SettingsNotificationsData *data) {
  const int index = prv_vibe_delay_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_vibe_delay_menu_select,
  };
  /// Status bar title for the Notification Vibe Timing settings screen
  const char *title = pbl_i18n_noop("Vibe Timing");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_vibe_delay_labels), true /* icons_enabled */,
                            s_vibe_delay_labels, data);
}

// Status Bar Style
////////////////////////

static const char *s_status_bar_style_labels[] = {
  [NotificationStatusBarStyle_Default] = pbl_i18n_ctx_noop("StatusBar", "Default"),
  [NotificationStatusBarStyle_Bold] = pbl_i18n_noop("Bold"),
  [NotificationStatusBarStyle_LargeBold] = pbl_i18n_noop("Big & Bold"),
  [NotificationStatusBarStyle_ExtraLargeBold] = pbl_i18n_noop("Bigger & Bolder"),
  [NotificationStatusBarStyle_Huge] = pbl_i18n_noop("Huge"),
};

static_assert(PBL_ARRAY_SIZE(s_status_bar_style_labels) == NotificationStatusBarStyleCount, "");

static int prv_status_bar_style_get_selection_index(void) {
  const NotificationStatusBarStyle style = alerts_preferences_get_notification_status_bar_style();
  return (style < NotificationStatusBarStyleCount) ? (int)style : 0;
}

static void prv_status_bar_style_menu_select(OptionMenu *option_menu, int selection,
                                             void *context) {
  alerts_preferences_set_notification_status_bar_style((NotificationStatusBarStyle)selection);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_status_bar_style_menu_push(SettingsNotificationsData *data) {
  const int index = prv_status_bar_style_get_selection_index();
  const OptionMenuCallbacks callbacks = {
    .select = prv_status_bar_style_menu_select,
  };
  /// Status bar title for the Notification Status Bar Style settings screen
  const char *title = pbl_i18n_noop("Clock Style");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine, index, &callbacks,
                            PBL_ARRAY_SIZE(s_status_bar_style_labels), true /* icons_enabled */,
                            s_status_bar_style_labels, data);
}

// Group by Sender
////////////////////////

static const char *s_notification_grouping_range_labels[] = {
  /// Disable notification grouping
  [NotificationGroupingRange_Never] = pbl_i18n_noop("Never"),
  /// Group notifications received within one day
  [NotificationGroupingRange_OneDay] = pbl_i18n_noop("1 Day"),
  /// Group notifications received within one week
  [NotificationGroupingRange_OneWeek] = pbl_i18n_noop("1 Week"),
  /// Group all notifications
  [NotificationGroupingRange_All] = pbl_i18n_noop("All"),
};

static_assert(PBL_ARRAY_SIZE(s_notification_grouping_range_labels) ==
                  NotificationGroupingRangeCount,
              "");

static void prv_notification_grouping_range_menu_select(OptionMenu *option_menu, int selection,
                                                        void *context) {
  alerts_preferences_set_notification_grouping_range((NotificationGroupingRange)selection);
  app_window_stack_remove(&option_menu->window, true /* animated */);
}

static void prv_notification_grouping_range_menu_push(SettingsNotificationsData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_notification_grouping_range_menu_select,
  };
  /// Title for the notification sender grouping settings screen
  const char *title = pbl_i18n_noop("Group by Sender");
  settings_option_menu_push(title, OptionMenuContentType_SingleLine,
                            alerts_preferences_get_notification_grouping_range(), &callbacks,
                            PBL_ARRAY_SIZE(s_notification_grouping_range_labels),
                            true /* icons_enabled */, s_notification_grouping_range_labels, data);
}

// Menu Layer Callbacks
////////////////////////

static uint16_t prv_num_rows_cb(SettingsCallbacks *context) {
  return NotificationsItem_Count;
}

static void prv_draw_row_cb(SettingsCallbacks *context, GContext *ctx, const Layer *cell_layer,
                            uint16_t row, bool selected) {
  SettingsNotificationsData *data = ((SettingsOptionMenuData *)context)->context;
  const char *subtitle = nullptr;
  const char *title = nullptr;

  switch (row) {
    case NotificationsItemFilter:
      title = pbl_i18n_noop("Filter");
      subtitle = prv_alert_mask_to_label(alerts_get_mask());
      break;
    case NotificationsItemTextSize:
      /// String within Settings->Notifications that describes the text font size
      title = pbl_i18n_noop("Text Size");
      subtitle = s_text_size_names[prv_text_size_get_selection_index()];
      break;
    case NotificationsItemWindowTimeout: {
      /// String within Settings->Notifications that describes the window timeout setting
      title = pbl_i18n_noop("Timeout");
      subtitle = s_window_timeouts_labels[prv_window_timeout_get_selection_index()];
      break;
    }
#if PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE
    case NotificationsItemDesignStyle: {
      /// String within Settings->Notifications that describes the notification design style
      title = pbl_i18n_noop("Banner Style");
      subtitle = s_design_style_labels[prv_design_style_get_selection_index()];
      break;
    }
#endif /* PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE */
    case NotificationsItemVibeDelay: {
      /// String within Settings->Notifications that describes when vibration happens
      title = pbl_i18n_noop("Vibe Timing");
      subtitle = s_vibe_delay_labels[prv_vibe_delay_get_selection_index()];
      break;
    }
    case NotificationsItemBacklight: {
      /// String within Settings->Notifications that describes backlight setting
      title = pbl_i18n_noop("Backlight");
      subtitle = alerts_preferences_get_notification_backlight() ? pbl_i18n_noop("On")
                                                                 : pbl_i18n_noop("Off");
      break;
    }
    case NotificationsItemCallBacklight: {
      title = pbl_i18n_noop("Call Backlight");
      subtitle =
          alerts_preferences_get_call_backlight() ? pbl_i18n_noop("On") : pbl_i18n_noop("Off");
      break;
    }
    case NotificationsItemGroupBySender: {
      /// Notification settings item for grouping notifications by sender
      title = pbl_i18n_noop("Group by Sender");
      subtitle = s_notification_grouping_range_labels
          [alerts_preferences_get_notification_grouping_range()];
      break;
    }
    case NotificationsItemStatusBarStyle: {
      /// String within Settings->Notifications that selects the notification status bar style
      title = pbl_i18n_noop("Status Bar");
      subtitle = s_status_bar_style_labels[prv_status_bar_style_get_selection_index()];
      break;
    }
    default:
      pbl_panic();
  }

  menu_cell_basic_draw(ctx, cell_layer, pbl_i18n_get(title, data), pbl_i18n_get(subtitle, data),
                       nullptr);
}

static void prv_deinit_cb(SettingsCallbacks *context) {
  SettingsNotificationsData *data = (SettingsNotificationsData *)context;
  pbl_i18n_free_all(data);
  app_free(data);
}

static void prv_select_click_cb(SettingsCallbacks *context, uint16_t row) {
  SettingsNotificationsData *data = (SettingsNotificationsData *)context;

  switch (row) {
    case NotificationsItemFilter:
      prv_filter_menu_push(data);
      break;
    case NotificationsItemTextSize:
      prv_text_size_menu_push(data);
      break;
    case NotificationsItemWindowTimeout:
      prv_window_timeout_menu_push(data);
      break;
#if PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE
    case NotificationsItemDesignStyle:
      prv_design_style_menu_push(data);
      break;
#endif /* PBL_BW && !NOTIFICATION_LAYOUT_BANNER_TITLE */
    case NotificationsItemVibeDelay:
      prv_vibe_delay_menu_push(data);
      break;
    case NotificationsItemBacklight:
      // Toggle backlight directly without submenu
      alerts_preferences_set_notification_backlight(
          !alerts_preferences_get_notification_backlight());
      break;
    case NotificationsItemCallBacklight:
      alerts_preferences_set_call_backlight(!alerts_preferences_get_call_backlight());
      break;
    case NotificationsItemGroupBySender:
      prv_notification_grouping_range_menu_push(data);
      break;
    case NotificationsItemStatusBarStyle:
      prv_status_bar_style_menu_push(data);
      break;
    default:
      pbl_panic();
  }
  settings_menu_reload_data(SettingsMenuItemNotifications);
}

static void prv_battery_connection_changed(void *data, void *context) {
  // Redraw the menu so that the Vibration status will be re-rendered.
  settings_menu_mark_dirty(SettingsMenuItemNotifications);
}

static void prv_expand_cb(SettingsCallbacks *context) {
  SettingsNotificationsData *data = (SettingsNotificationsData *)context;

  data->battery_connection_subscriber = (struct pbl_wire_subscriber){
    .chan = &battery_connection_chan,
    .fn = prv_battery_connection_changed,
  };
  pbl_wire_subscribe(&data->battery_connection_subscriber);
}

static void prv_hide_cb(SettingsCallbacks *context) {
  SettingsNotificationsData *data = (SettingsNotificationsData *)context;

  pbl_wire_unsubscribe(&data->battery_connection_subscriber);
}

static Window *prv_init(void) {
  SettingsNotificationsData *data = app_malloc_check(sizeof(*data));
  *data = (SettingsNotificationsData){};

  data->callbacks = (SettingsCallbacks){
    .deinit = prv_deinit_cb,
    .draw_row = prv_draw_row_cb,
    .select_click = prv_select_click_cb,
    .num_rows = prv_num_rows_cb,
    .expand = prv_expand_cb,
    .hide = prv_hide_cb,
  };

  return settings_window_create(SettingsMenuItemNotifications, &data->callbacks);
}

const SettingsModuleMetadata *settings_notifications_get_info(void) {
  static const SettingsModuleMetadata s_module_info = {
    .name = pbl_i18n_noop("Notifications"),
    .init = prv_init,
  };

  return &s_module_info;
}
