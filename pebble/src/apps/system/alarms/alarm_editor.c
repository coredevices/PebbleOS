/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "alarm_editor.h"

#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/assert.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/pbl_std/timelocal.h>
#include <pebble/apps/system/settings/option_menu.h>
#include <pebble/graphics/ui/app_window_stack.h>
#include <pebble/graphics/ui/day_picker.h>
#include <pebble/graphics/ui/time_selection_window.h>
#include <pebble/graphics/ui/ui.h>
#include <pebble/popups/health_tracking_ui.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/shell/prefs.h>

typedef struct {
  OptionMenu *alarm_type_menu;
  AlarmType alarm_type;

  TimeSelectionWindowData time_picker_window;
  bool time_picker_was_completed;

  AlarmEditorCompleteCallback complete_callback;
  void *callback_context;

  AlarmId alarm_id;
  int alarm_hour;
  int alarm_minute;
  AlarmKind alarm_kind;
  bool delete_on_dismiss;
  bool creating_alarm;
} AlarmEditorData;

static void prv_remove_windows(AlarmEditorData *data) {
  if (app_window_stack_contains_window(&data->time_picker_window.window)) {
    app_window_stack_remove(&data->time_picker_window.window, false);
  }
  if (data->alarm_type_menu && app_window_stack_contains_window(&data->alarm_type_menu->window)) {
    app_window_stack_remove(&data->alarm_type_menu->window, false);
  }
}

static void prv_call_complete_cancelled_if_no_alarm(AlarmEditorData *data) {
  if (data->alarm_id == ALARM_INVALID_ID && data->complete_callback) {
    data->complete_callback(CANCELLED, data->alarm_id, data->callback_context);
  }
}

static AlarmKind prv_day_picker_kind_to_alarm_kind(DayPickerKind kind) {
  switch (kind) {
    case DayPickerKindWeekdays:
      return ALARM_KIND_WEEKDAYS;
    case DayPickerKindWeekends:
      return ALARM_KIND_WEEKENDS;
    case DayPickerKindEveryday:
      return ALARM_KIND_EVERYDAY;
    case DayPickerKindCustom:
      return ALARM_KIND_CUSTOM;
    case DayPickerKindJustOnce:
      return ALARM_KIND_JUST_ONCE;
    default:
      return ALARM_KIND_EVERYDAY;
  }
}

static DayPickerKind prv_alarm_kind_to_day_picker_kind(AlarmKind kind) {
  switch (kind) {
    case ALARM_KIND_WEEKDAYS:
      return DayPickerKindWeekdays;
    case ALARM_KIND_WEEKENDS:
      return DayPickerKindWeekends;
    case ALARM_KIND_EVERYDAY:
      return DayPickerKindEveryday;
    case ALARM_KIND_CUSTOM:
      return DayPickerKindCustom;
    case ALARM_KIND_JUST_ONCE:
      return DayPickerKindJustOnce;
    default:
      return DayPickerKindEveryday;
  }
}

static void prv_complete_days(AlarmEditorData *data, DayPickerResult result) {
  if (data->creating_alarm) {
    if (data->alarm_kind == ALARM_KIND_CUSTOM) {
      const AlarmInfo info = {
        .hour = data->alarm_hour,
        .minute = data->alarm_minute,
        .kind = ALARM_KIND_CUSTOM,
        .scheduled_days = &result.custom_days,
        .is_smart = (data->alarm_type == AlarmType_Smart),
        .vibrate_enabled = true,
#ifdef CONFIG_SPEAKER
        .sound_enabled = false,
        .tone = AlarmTone_Reveille,
#endif
      };
      data->alarm_id = alarm_create(&info);
    } else {
      const AlarmInfo info = {
        .hour = data->alarm_hour,
        .minute = data->alarm_minute,
        .kind = data->alarm_kind,
        .is_smart = (data->alarm_type == AlarmType_Smart),
        .vibrate_enabled = true,
        .delete_on_dismiss = data->delete_on_dismiss,
#ifdef CONFIG_SPEAKER
        .sound_enabled = false,
        .tone = AlarmTone_Reveille,
#endif
      };
      data->alarm_id = alarm_create(&info);
    }
    data->complete_callback(CREATED, data->alarm_id, data->callback_context);
    time_selection_window_deinit(&data->time_picker_window);
    prv_remove_windows(data);
    pbl_i18n_free_all(data);
    app_free(data);
  } else {
    if (data->alarm_kind == ALARM_KIND_CUSTOM) {
      alarm_set_custom(data->alarm_id, result.custom_days);
    } else {
      alarm_set_kind(data->alarm_id, data->alarm_kind);
      alarm_set_delete_on_dismiss(data->alarm_id, data->delete_on_dismiss);
    }
    data->complete_callback(EDITED, data->alarm_id, data->callback_context);
    pbl_i18n_free_all(data);
    app_free(data);
  }
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Just Once Picker

static void prv_once_menu_unload(OptionMenu *option_menu, void *context) {
  AlarmEditorData *data = settings_option_menu_get_context(context);
  // No data once an option was selected. When creating, back returns to the time picker.
  if (data && !data->creating_alarm) {
    pbl_i18n_free_all(data);
    app_free(data);
  }
}

static void prv_once_menu_select(OptionMenu *option_menu, int selection, void *context) {
  SettingsOptionMenuData *menu_data = context;
  AlarmEditorData *data = settings_option_menu_get_context(menu_data);
  menu_data->context = nullptr;

  data->delete_on_dismiss = (selection == 1);
  prv_complete_days(data, (DayPickerResult){.kind = DayPickerKindJustOnce});
  app_window_stack_remove(&option_menu->window, true);
}

static void prv_push_once_menu(AlarmEditorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_once_menu_select,
    .unload = prv_once_menu_unload,
  };
  static const char *s_once_labels[] = {
    pbl_i18n_noop("Keep"),
    pbl_i18n_noop("Auto-delete"),
  };
  OptionMenu *option_menu = settings_option_menu_push(
      pbl_i18n_noop("Just Once"), OptionMenuContentType_Default, data->delete_on_dismiss ? 1 : 0,
      &callbacks, PBL_ARRAY_SIZE(s_once_labels), false /* icons_enabled */, s_once_labels, data);
  PBL_ASSERTN(option_menu);
#if PBL_COLOR
  option_menu_set_highlight_colors(option_menu, ALARMS_APP_HIGHLIGHT_COLOR, GColorWhite);
#endif
}

static void prv_day_picker_callback(DayPickerResult result, void *context) {
  AlarmEditorData *data = (AlarmEditorData *)context;

  data->alarm_kind = prv_day_picker_kind_to_alarm_kind(result.kind);

  if (data->alarm_kind == ALARM_KIND_JUST_ONCE) {
    prv_push_once_menu(data);
    return;
  }

  data->delete_on_dismiss = false;
  prv_complete_days(data, result);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Time Picker

static void prv_time_picker_window_unload(Window *window) {
  AlarmEditorData *data = (AlarmEditorData *)window_get_user_data(window);
  if (data->creating_alarm) {
    return;
  }

  time_selection_window_deinit(&data->time_picker_window);

  if (data->time_picker_was_completed) {
    data->complete_callback(EDITED, data->alarm_id, data->callback_context);
  }
  pbl_i18n_free_all(data);
  app_free(data);
}

static void prv_time_picker_window_appear(Window *window) {
  AlarmEditorData *data = (AlarmEditorData *)window_get_user_data(window);
  const bool is_smart = (data->alarm_type == AlarmType_Smart);
  const char *label = (!data->creating_alarm ? pbl_i18n_noop("Change Time")
                       : is_smart            ? pbl_i18n_noop("New Smart Alarm")
                                             : pbl_i18n_noop("New Alarm"));
  const char *range_text =
      PBL_IF_RECT_ELSE(pbl_i18n_noop("Wake up between"), pbl_i18n_noop("Wake up interval"));
  const TimeSelectionWindowConfig config = {
    .label = pbl_i18n_get(label, data),
    .range = {
      .update = true,
      .text = is_smart ? pbl_i18n_get(range_text, data) : nullptr,
      .duration_m = SMART_ALARM_RANGE_S / PBL_SEC_PER_MIN,
      .enabled = is_smart,
    },
  };
  time_selection_window_configure(&data->time_picker_window, &config);
  data->time_picker_window.selection_layer.selected_cell_idx = 0;
}

static void prv_time_picker_complete(TimeSelectionWindowData *time_picker_window, void *cb_data) {
  AlarmEditorData *data = (AlarmEditorData *)cb_data;
  data->time_picker_was_completed = true;
  data->alarm_hour = time_picker_window->time_data.hour;
  data->alarm_minute = time_picker_window->time_data.minute;

  if (data->creating_alarm) {
    DayPickerResult initial = {
      .kind = DayPickerKindJustOnce,
    };
    memset(initial.custom_days, 0, sizeof(initial.custom_days));
    DayPickerConfig config = {
      .initial = initial,
      .highlight_color = ALARMS_APP_HIGHLIGHT_COLOR,
      .allow_once = true,
    };
    day_picker_push(config, prv_day_picker_callback, data);
  } else {
    alarm_set_time(data->alarm_id, data->alarm_hour, data->alarm_minute);
    app_window_stack_remove(&time_picker_window->window, true);
  }
}

static void prv_setup_time_picker_window(AlarmEditorData *data) {
  const TimeSelectionWindowConfig config = {
    .color = ALARMS_APP_HIGHLIGHT_COLOR,
    .callback = {
      .update = true,
      .complete = prv_time_picker_complete,
      .context = data,
    },
  };
  time_selection_window_init(&data->time_picker_window, &config);
  window_set_user_data(&data->time_picker_window.window, data);
  data->time_picker_window.window.window_handlers.unload = prv_time_picker_window_unload;
  data->time_picker_window.window.window_handlers.appear = prv_time_picker_window_appear;

  if (data->creating_alarm) {
    time_selection_window_set_to_current_time(&data->time_picker_window);
  } else {
    int hour, minute;
    alarm_get_hours_minutes(data->alarm_id, &hour, &minute);
    data->time_picker_window.time_data.hour = hour;
    data->time_picker_window.time_data.minute = minute;
  }
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Type Picker

static void prv_type_menu_unload(OptionMenu *option_menu, void *context) {
  AlarmEditorData *data = settings_option_menu_get_context(context);
  prv_call_complete_cancelled_if_no_alarm(data);
  data->alarm_type_menu = nullptr;
}

static void prv_type_menu_select(OptionMenu *option_menu, int selection, void *context) {
  AlarmEditorData *data = settings_option_menu_get_context(context);
  data->alarm_type = selection;

  if (selection == AlarmType_Smart && !activity_prefs_tracking_is_enabled()) {
    health_tracking_ui_feature_show_disabled();
    return;
  }

  if (data->creating_alarm) {
    app_window_stack_push(&data->time_picker_window.window, true);
  } else {
    alarm_set_smart(data->alarm_id, (data->alarm_type == AlarmType_Smart));
    app_window_stack_remove(&option_menu->window, true);
  }
}

static void prv_setup_type_menu_window(AlarmEditorData *data) {
  const OptionMenuCallbacks callbacks = {
    .select = prv_type_menu_select,
    .unload = prv_type_menu_unload,
  };
  static const char *s_type_labels[AlarmTypeCount] = {
    [AlarmType_Basic] = pbl_i18n_noop("Basic Alarm"),
    [AlarmType_Smart] = pbl_i18n_noop("Smart Alarm"),
  };
  const char *title = pbl_i18n_get("New Alarm", data);
  OptionMenu *option_menu = settings_option_menu_create(
      title, OptionMenuContentType_Default, 0, &callbacks, PBL_ARRAY_SIZE(s_type_labels),
      false /* icons_enabled */, s_type_labels, data);
  PBL_ASSERTN(option_menu);
  data->alarm_type_menu = option_menu;
#if PBL_COLOR
  option_menu_set_highlight_colors(option_menu, ALARMS_APP_HIGHLIGHT_COLOR, GColorWhite);
#endif
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Public API

Window *alarm_editor_create_new_alarm(AlarmEditorCompleteCallback complete_callback,
                                      void *callback_context) {
  AlarmEditorData *data = app_malloc_check(sizeof(AlarmEditorData));
  *data = (AlarmEditorData){
    .alarm_id = ALARM_INVALID_ID,
    .complete_callback = complete_callback,
    .callback_context = callback_context,
    .creating_alarm = true,
  };

  prv_setup_time_picker_window(data);
  prv_setup_type_menu_window(data);
  return &data->alarm_type_menu->window;
}

void alarm_editor_update_alarm_time(AlarmId alarm_id, AlarmType alarm_type,
                                    AlarmEditorCompleteCallback complete_callback,
                                    void *callback_context) {
  AlarmEditorData *data = app_malloc_check(sizeof(AlarmEditorData));
  *data = (AlarmEditorData){
    .alarm_id = alarm_id,
    .alarm_type = alarm_type,
    .complete_callback = complete_callback,
    .callback_context = callback_context,
  };

  prv_setup_time_picker_window(data);

  app_window_stack_push(&data->time_picker_window.window, true);
}

void alarm_editor_update_alarm_days(AlarmId alarm_id, AlarmEditorCompleteCallback complete_callback,
                                    void *callback_context) {
  AlarmEditorData *data = app_malloc_check(sizeof(AlarmEditorData));
  *data = (AlarmEditorData){
    .alarm_id = alarm_id,
    .complete_callback = complete_callback,
    .callback_context = callback_context,
  };
  AlarmInfo info;
  if (alarm_get_info(alarm_id, &info)) {
    data->alarm_kind = info.kind;
    data->delete_on_dismiss = (info.kind == ALARM_KIND_JUST_ONCE) && info.delete_on_dismiss;
  }

  DayPickerResult initial;
  initial.kind = prv_alarm_kind_to_day_picker_kind(data->alarm_kind);
  if (data->alarm_kind == ALARM_KIND_CUSTOM) {
    alarm_get_custom_days(alarm_id, initial.custom_days);
  } else {
    memset(initial.custom_days, 0, sizeof(initial.custom_days));
  }

  DayPickerConfig config = {
    .initial = initial,
    .highlight_color = ALARMS_APP_HIGHLIGHT_COLOR,
    .allow_once = true,
  };
  day_picker_push(config, prv_day_picker_callback, data);
}
