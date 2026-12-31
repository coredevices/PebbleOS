/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/ancs.h>
#include <pbl/pp/session.h>
#include <pbl/util/size.h>
#include <pbl/util/string_list.h>

#include <fake_rtc.h>
#include <fake_sys_work.h>
#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/voice/voice_window.h>
#include <pebble/applib/voice/voice_window_private.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/action_menu_hierarchy.h>
#include <pebble/graphics/ui/action_menu_window_private.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/notifications/action_chaining_window.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/services/timeline/timeline_actions.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/ui/dialogs/dialog.h>
#include <pebble/ui/dialogs/expandable_dialog.h>
#include <pebble/ui/dialogs/simple_dialog.h>
#include <pebble/ui/progress_window.h>

typedef struct ActionResultData ActionResultData;
extern ActionResultData *prv_invoke_action(ActionMenu *action_menu,
                                           const TimelineItemAction *action,
                                           const TimelineItem *pin, const char *label);

// Notifications and timers
///////////////////////////////////////////////////////////

#define MAX_SUBS 4
static struct pbl_wire_subscriber *s_subs[MAX_SUBS];
static int s_num_subscribes;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  s_num_subscribes++;
  for (int i = 0; i < MAX_SUBS; i++) {
    if (!s_subs[i]) {
      s_subs[i] = subscriber;
      return;
    }
  }
  pbl_test_fail("too many subscriptions");
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  for (int i = 0; i < MAX_SUBS; i++) {
    if (s_subs[i] == subscriber) {
      s_subs[i] = NULL;
    }
  }
}

static int prv_num_subs(void) {
  int n = 0;
  for (int i = 0; i < MAX_SUBS; i++) {
    n += (s_subs[i] && s_subs[i]->chan == &notification_chan);
  }
  return n;
}

// The change notified, identified by its address and kind
static PebbleSysNotificationEvent s_notification;

static bool prv_notifications_get_event(void *data, PebbleSysNotificationEvent *event) {
  pbl_test_assert_eq((uintptr_t)data & ~(uintptr_t)0x3, (uintptr_t)&s_notification);
  *event = s_notification;
  return true;
}

static void prv_notify(const PebbleSysNotificationEvent *event) {
  s_notification = *event;
  void *data = (void *)((uintptr_t)&s_notification | event->type);
  for (int i = 0; i < MAX_SUBS; i++) {
    struct pbl_wire_subscriber *subscriber = s_subs[i];
    if (subscriber && subscriber->chan == &notification_chan) {
      subscriber->fn(data, subscriber->context);
      return;
    }
  }
  pbl_test_fail("no subscriber");
}

FAKE_VALUE_FUNC(bool, notifications_get_event, void *, PebbleSysNotificationEvent *);
FAKE_VOID_FUNC(notifications_put_event, PebbleSysNotificationEvent *);

#define MAX_TIMERS 8
static struct {
  EventedTimerCallback cb;
  void *data;
  uint32_t timeout_ms;
  bool pending;
} s_timers[MAX_TIMERS + 1];
static int s_num_timers;

static EventedTimerID prv_timer_register(uint32_t timeout_ms, bool repeating,
                                         EventedTimerCallback cb, void *data) {
  pbl_test_assert(s_num_timers < MAX_TIMERS);
  const int id = ++s_num_timers;
  s_timers[id].cb = cb;
  s_timers[id].data = data;
  s_timers[id].timeout_ms = timeout_ms;
  s_timers[id].pending = true;
  return id;
}

static bool prv_timer_exists(EventedTimerID id) {
  return id > 0 && id <= (EventedTimerID)s_num_timers && s_timers[id].pending;
}

static void prv_timer_cancel(EventedTimerID id) {
  s_timers[id].pending = false;
}

static uint32_t prv_fire_last_timer(void) {
  const int id = s_num_timers;
  pbl_test_assert(s_timers[id].pending);
  s_timers[id].pending = false;
  s_timers[id].cb(s_timers[id].data);
  return s_timers[id].timeout_ms;
}

FAKE_VALUE_FUNC(EventedTimerID, evented_timer_register, uint32_t, bool, EventedTimerCallback,
                void *);
FAKE_VALUE_FUNC(bool, evented_timer_exists, EventedTimerID);
FAKE_VOID_FUNC(evented_timer_cancel, EventedTimerID);

// Timeline
///////////////////////////////////////////////////////////

static Attribute s_invoked_attrs[8];
static int s_invoked_num_attrs;

static void prv_timeline_invoke_action(const TimelineItem *item, const TimelineItemAction *action,
                                       const AttributeList *attributes) {
  s_invoked_num_attrs = attributes ? attributes->num_attributes : -1;
  for (int i = 0; attributes && i < attributes->num_attributes && i < 8; i++) {
    s_invoked_attrs[i] = attributes->attributes[i];
  }
}

FAKE_VOID_FUNC(timeline_invoke_action, const TimelineItem *, const TimelineItemAction *,
               const AttributeList *);
FAKE_VALUE_FUNC(bool, timeline_get_originator_id, const TimelineItem *, Uuid *);
FAKE_VOID_FUNC(timeline_enable_ancs_bulk_action_mode, bool);
FAKE_VOID_FUNC(timeline_enable_async_remote_action_mode, bool);
FAKE_VALUE_FUNC(int, reminder_db_read_item, TimelineItem *, TimelineItemId *);
FAKE_VALUE_FUNC(bool, notification_storage_get, const Uuid *, TimelineItem *);
FAKE_VOID_FUNC(ancs_perform_action, uint32_t, uint8_t);
FAKE_VALUE_FUNC(bool, notification_window_is_modal);
FAKE_VALUE_FUNC(bool, alerts_preferences_check_and_set_first_use_complete, int);
FAKE_VALUE_FUNC(PreferredContentSize, alerts_preferences_get_notification_menu_content_size);
FAKE_VOID_FUNC(pbl_pp_session_set_responsiveness, struct pbl_pp_session *,
               struct pbl_bt_responsiveness_req *, enum pbl_bt_response_time_state, uint16_t);
FAKE_VOID_FUNC(main_work_call, pbl_work_call_fn_t, void *);

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return (struct pbl_pp_session *)1;
}

static TimelineItemActionSource s_action_source;

TimelineItemActionSource system_ui_get_current_timeline_item_action_source(void) {
  return s_action_source;
}

void system_ui_set_current_timeline_item_action_source(TimelineItemActionSource source) {
  s_action_source = source;
}

void timeline_resources_get_id(const TimelineResourceInfo *timeline_res, TimelineResourceSize size,
                               AppResourceInfo *res_info) {
  res_info->res_id = timeline_res->res_id;
}

// Action menu
///////////////////////////////////////////////////////////

static ActionMenu s_action_menu;
static ActionMenuConfig s_menu_config;

static ActionMenu *prv_action_menu_open(WindowStack *window_stack, ActionMenuConfig *config) {
  s_menu_config = *config;
  return &s_action_menu;
}

static void *prv_action_menu_get_context(ActionMenu *menu) {
  return s_menu_config.context;
}

static ActionMenuLevel *prv_action_menu_get_root_level(ActionMenu *menu) {
  return (ActionMenuLevel *)s_menu_config.root_level;
}

FAKE_VALUE_FUNC(ActionMenu *, action_menu_open, WindowStack *, ActionMenuConfig *);
FAKE_VALUE_FUNC(void *, action_menu_get_context, ActionMenu *);
FAKE_VALUE_FUNC(ActionMenuLevel *, action_menu_get_root_level, ActionMenu *);
FAKE_VOID_FUNC(action_menu_close, ActionMenu *, bool);
FAKE_VOID_FUNC(action_menu_freeze, ActionMenu *);
FAKE_VOID_FUNC(action_menu_unfreeze, ActionMenu *);
FAKE_VOID_FUNC(action_menu_set_result_window, ActionMenu *, Window *);
FAKE_VOID_FUNC(action_menu_set_content_size, ActionMenu *, PreferredContentSize);
FAKE_VOID_FUNC(action_chaining_window_push, WindowStack *, const char *, TimelineItemActionGroup *,
               ActionChainingMenuSelectCb, void *, ActionChainingMenuClosedCb, void *);
FAKE_VALUE_FUNC(bool, window_stack_remove, Window *, bool);

// Dialogs and progress window
///////////////////////////////////////////////////////////

static SimpleDialog s_simple_dialog;
static ExpandableDialog s_expandable_dialog;
static char s_dialog_text[64];

static void prv_dialog_set_text(Dialog *dialog, const char *text) {
  strncpy(s_dialog_text, text, sizeof(s_dialog_text) - 1);
}

static Dialog *prv_simple_dialog_get_dialog(SimpleDialog *dialog) {
  return &dialog->dialog;
}

static Dialog *prv_expandable_dialog_get_dialog(ExpandableDialog *dialog) {
  return &dialog->dialog;
}

FAKE_VALUE_FUNC(bool, simple_dialog_does_text_fit, const char *, GSize, GSize, bool);
FAKE_VALUE_FUNC(SimpleDialog *, simple_dialog_create, const char *);
FAKE_VALUE_FUNC(Dialog *, simple_dialog_get_dialog, SimpleDialog *);
FAKE_VALUE_FUNC(ExpandableDialog *, expandable_dialog_create, const char *);
FAKE_VALUE_FUNC(ExpandableDialog *, expandable_dialog_create_with_params, const char *, ResourceId,
                const char *, GColor, GColor, DialogCallbacks *, ResourceId, ClickHandler);
FAKE_VALUE_FUNC(Dialog *, expandable_dialog_get_dialog, ExpandableDialog *);
FAKE_VOID_FUNC(expandable_dialog_show_action_bar, ExpandableDialog *, bool);
FAKE_VOID_FUNC(expandable_dialog_push, ExpandableDialog *, WindowStack *);
FAKE_VOID_FUNC(dialog_set_text, Dialog *, const char *);
FAKE_VOID_FUNC(dialog_set_icon, Dialog *, uint32_t);
FAKE_VOID_FUNC(dialog_set_timeout, Dialog *, uint32_t);
FAKE_VOID_FUNC(dialog_push, Dialog *, WindowStack *);

static ProgressWindowCallbacks s_progress_callbacks;
static void *s_progress_context;

static void prv_progress_window_set_callbacks(ProgressWindow *window,
                                              ProgressWindowCallbacks callbacks, void *context) {
  s_progress_callbacks = callbacks;
  s_progress_context = context;
}

static void prv_progress_window_destroy(ProgressWindow *window) {
  free(window);
}

FAKE_VOID_FUNC(progress_window_init, ProgressWindow *);
FAKE_VOID_FUNC(progress_window_set_max_fake_progress, ProgressWindow *, int16_t);
FAKE_VOID_FUNC(progress_window_set_callbacks, ProgressWindow *, ProgressWindowCallbacks, void *);
FAKE_VOID_FUNC(progress_window_set_back_disabled, ProgressWindow *, bool);
FAKE_VOID_FUNC(progress_window_push, ProgressWindow *, WindowStack *);
FAKE_VOID_FUNC(progress_window_set_result_success, ProgressWindow *);
FAKE_VOID_FUNC(progress_window_set_result_failure, ProgressWindow *, uint32_t, const char *,
               uint32_t);
FAKE_VOID_FUNC(progress_window_destroy, ProgressWindow *);

// Voice
///////////////////////////////////////////////////////////

static int s_voice_window;

FAKE_VALUE_FUNC(VoiceWindow *, voice_window_create, char *, size_t, VoiceEndpointSessionType);
FAKE_VOID_FUNC(voice_window_destroy, VoiceWindow *);
FAKE_VALUE_FUNC(DictationSessionStatus, voice_window_push, VoiceWindow *);
FAKE_VOID_FUNC(voice_window_transcription_dialog_keep_alive_on_select, VoiceWindow *, bool);
FAKE_VOID_FUNC(voice_window_set_result_handler, VoiceWindow *, VoiceWindowResultHandler, void *);

#define FAKES(FAKE)                                           \
  FAKE(notifications_get_event)                               \
  FAKE(notifications_put_event)                               \
  FAKE(evented_timer_register)                                \
  FAKE(evented_timer_exists)                                  \
  FAKE(evented_timer_cancel)                                  \
  FAKE(timeline_invoke_action)                                \
  FAKE(timeline_get_originator_id)                            \
  FAKE(timeline_enable_ancs_bulk_action_mode)                 \
  FAKE(timeline_enable_async_remote_action_mode)              \
  FAKE(reminder_db_read_item)                                 \
  FAKE(notification_storage_get)                              \
  FAKE(ancs_perform_action)                                   \
  FAKE(notification_window_is_modal)                          \
  FAKE(alerts_preferences_check_and_set_first_use_complete)   \
  FAKE(alerts_preferences_get_notification_menu_content_size) \
  FAKE(pbl_pp_session_set_responsiveness)                     \
  FAKE(main_work_call)                                        \
  FAKE(action_menu_open)                                      \
  FAKE(action_menu_get_context)                               \
  FAKE(action_menu_get_root_level)                            \
  FAKE(action_menu_close)                                     \
  FAKE(action_menu_freeze)                                    \
  FAKE(action_menu_unfreeze)                                  \
  FAKE(action_menu_set_result_window)                         \
  FAKE(action_menu_set_content_size)                          \
  FAKE(action_chaining_window_push)                           \
  FAKE(window_stack_remove)                                   \
  FAKE(simple_dialog_does_text_fit)                           \
  FAKE(simple_dialog_create)                                  \
  FAKE(simple_dialog_get_dialog)                              \
  FAKE(expandable_dialog_create)                              \
  FAKE(expandable_dialog_create_with_params)                  \
  FAKE(expandable_dialog_get_dialog)                          \
  FAKE(expandable_dialog_show_action_bar)                     \
  FAKE(expandable_dialog_push)                                \
  FAKE(dialog_set_text)                                       \
  FAKE(dialog_set_icon)                                       \
  FAKE(dialog_set_timeout)                                    \
  FAKE(dialog_push)                                           \
  FAKE(progress_window_init)                                  \
  FAKE(progress_window_set_max_fake_progress)                 \
  FAKE(progress_window_set_callbacks)                         \
  FAKE(progress_window_set_back_disabled)                     \
  FAKE(progress_window_push)                                  \
  FAKE(progress_window_set_result_success)                    \
  FAKE(progress_window_set_result_failure)                    \
  FAKE(progress_window_destroy)                               \
  FAKE(voice_window_create)                                   \
  FAKE(voice_window_destroy)                                  \
  FAKE(voice_window_push)                                     \
  FAKE(voice_window_set_result_handler)                       \
  FAKE(voice_window_transcription_dialog_keep_alive_on_select)

// Test data and helpers
///////////////////////////////////////////////////////////

static bool s_complete_called;
static bool s_complete_success;
static void *s_complete_data;

static void prv_complete_cb(bool success, void *data) {
  s_complete_called = true;
  s_complete_success = success;
  s_complete_data = data;
}

static TimelineItemAction s_generic_action = {
  .id = 1,
  .type = TimelineItemActionTypeGeneric,
  .attr_list = {
    .num_attributes = 1, .attributes = (Attribute[1]){{.id = AttributeIdTitle, .cstring = "Go"}}
  },
};

static TimelineItemAction s_dismiss_action = {
  .id = 2,
  .type = TimelineItemActionTypeDismiss,
};

static TimelineItemAction s_ancs_response_action = {
  .id = 3,
  .type = TimelineItemActionTypeAncsResponse,
};

static TimelineItemAction s_pin_actions[2];

static TimelineItem s_pin;
static Attribute s_pin_attrs[2];

static void prv_init_pin(void) {
  s_pin_attrs[0] = (Attribute){.id = AttributeIdTitle, .cstring = "Alice"};
  s_pin_attrs[1] = (Attribute){.id = AttributeIdSender, .cstring = "555-0100"};
  s_pin_actions[0] = s_dismiss_action;
  s_pin_actions[1] = s_ancs_response_action;
  s_pin = (TimelineItem){
    .header =
        {
          .id = {0x11},
          .type = TimelineItemTypeNotification,
          .timestamp = 1000,
          .ancs_uid = 42,
        },
    .attr_list =
        {
          .num_attributes = 2,
          .attributes = s_pin_attrs,
        },
    .action_group = {.num_actions = 2, .actions = s_pin_actions},
  };
}

static PebbleSysNotificationActionResult s_result;

static void prv_put_result_event(PebbleSysNotificationActionResult *result) {
  prv_notify(&(PebbleSysNotificationEvent){
    .type = NotificationActionResult,
    .action_result = result,
  });
}

static void prv_send_result(ActionResultType type, AttributeList attrs) {
  s_result = (PebbleSysNotificationActionResult){
    .id = s_pin.header.id,
    .type = type,
    .attr_list = attrs,
  };
  prv_put_result_event(&s_result);
}

static const AttributeList s_no_attrs;

PBL_TEST_SETUP(timeline_actions_flow) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  memset(s_subs, 0, sizeof(s_subs));
  s_num_subscribes = 0;
  memset(s_timers, 0, sizeof(s_timers));
  s_num_timers = 0;
  memset(&s_menu_config, 0, sizeof(s_menu_config));
  memset(s_dialog_text, 0, sizeof(s_dialog_text));
  s_invoked_num_attrs = 0;
  s_complete_called = false;
  s_complete_success = false;
  s_complete_data = NULL;
  s_action_source = TimelineItemActionSourceTimeline;
  s_progress_callbacks = (ProgressWindowCallbacks){};
  s_progress_context = NULL;

  notifications_get_event_fake.custom_fake = prv_notifications_get_event;
  evented_timer_register_fake.custom_fake = prv_timer_register;
  evented_timer_exists_fake.custom_fake = prv_timer_exists;
  evented_timer_cancel_fake.custom_fake = prv_timer_cancel;
  timeline_invoke_action_fake.custom_fake = prv_timeline_invoke_action;
  action_menu_open_fake.custom_fake = prv_action_menu_open;
  action_menu_get_context_fake.custom_fake = prv_action_menu_get_context;
  action_menu_get_root_level_fake.custom_fake = prv_action_menu_get_root_level;
  simple_dialog_create_fake.return_val = &s_simple_dialog;
  simple_dialog_get_dialog_fake.custom_fake = prv_simple_dialog_get_dialog;
  expandable_dialog_create_fake.return_val = &s_expandable_dialog;
  expandable_dialog_create_with_params_fake.return_val = &s_expandable_dialog;
  expandable_dialog_get_dialog_fake.custom_fake = prv_expandable_dialog_get_dialog;
  dialog_set_text_fake.custom_fake = prv_dialog_set_text;
  simple_dialog_does_text_fit_fake.return_val = true;
  progress_window_set_callbacks_fake.custom_fake = prv_progress_window_set_callbacks;
  progress_window_destroy_fake.custom_fake = prv_progress_window_destroy;
  alerts_preferences_check_and_set_first_use_complete_fake.return_val = true;
  voice_window_create_fake.return_val = (VoiceWindow *)&s_voice_window;

  prv_init_pin();
  // Thursday 2015-01-01 09:30:00 UTC
  fake_rtc_init(0, 1420104600);
  time_util_update_timezone(&(TimezoneInfo){.tm_zone = "UTC"}, 0, 0);
}

PBL_TEST_TEARDOWN(timeline_actions_flow) {
  fake_sys_work_callbacks_cleanup();
}

static void prv_assert_finished(void) {
  pbl_test_assert_eq(prv_num_subs(), 0);
  for (int i = 1; i <= s_num_timers; i++) {
    pbl_test_assert(!s_timers[i].pending);
  }
}

static const ActionMenuLevel *prv_child(const ActionMenuLevel *level, int index) {
  pbl_test_assert(level->items[index].is_leaf == 0);
  pbl_test_assert(level->items[index].next_level);
  return level->items[index].next_level;
}

static void prv_perform(ActionMenu *menu, const ActionMenuItem *item) {
  item->perform_action(menu, item, s_menu_config.context);
}

// Invoking actions
///////////////////////////////////////////////////////////

PBL_TEST(timeline_actions_flow, local_action_completes_at_once) {
  TimelineItemAction open = {.type = TimelineItemActionTypeOpenWatchApp};
  timeline_actions_invoke_action(&open, &s_pin, prv_complete_cb, &s_pin);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 1);
  pbl_test_assert_eq(s_invoked_num_attrs, -1);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  pbl_test_assert_ptr_eq(s_complete_data, &s_pin);
  pbl_test_assert_eq(s_num_subscribes, 0);

  TimelineItemAction open_pin = {.type = TimelineItemActionTypeOpenPin};
  timeline_actions_invoke_action(&open_pin, &s_pin, NULL, NULL);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 2);
}

PBL_TEST(timeline_actions_flow, unsupported_action) {
  TimelineItemAction empty = {.type = TimelineItemActionTypeEmpty};
  timeline_actions_invoke_action(&empty, &s_pin, prv_complete_cb, NULL);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 0);

  // with a menu, the menu is closed
  prv_invoke_action(&s_action_menu, &empty, &s_pin, NULL);
  pbl_test_assert_eq(action_menu_close_fake.call_count, 1);
}

PBL_TEST(timeline_actions_flow, remote_success_shows_result) {
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 1);
  pbl_test_assert_eq(s_invoked_num_attrs, -1);
  pbl_test_assert_eq(prv_num_subs(), 1);
  pbl_test_assert(!s_complete_called);

  // another kind of notification change is ignored
  prv_notify(&(PebbleSysNotificationEvent){.type = NotificationAdded});
  pbl_test_assert(!s_complete_called);
  pbl_test_assert_eq(notifications_get_event_fake.call_count, 0);

  Attribute attrs[] = {
    {.id = AttributeIdSubtitle, .cstring = "Done!"},
    {.id = AttributeIdIconLarge, .uint32 = 7}
  };
  prv_send_result(ActionResultTypeSuccess, (AttributeList){2, attrs});
  pbl_test_assert_str_eq(s_dialog_text, "Done!");
  pbl_test_assert_eq(dialog_set_icon_fake.arg1_val, 7);
  pbl_test_assert_eq(simple_dialog_create_fake.call_count, 1);
  pbl_test_assert_eq(dialog_push_fake.call_count, 1);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(s_complete_success);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, remote_failure_long_text) {
  simple_dialog_does_text_fit_fake.return_val = false;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeFailure, s_no_attrs);
  pbl_test_assert_str_eq(s_dialog_text, "Failed");
  pbl_test_assert_eq(dialog_set_icon_fake.arg1_val, TIMELINE_RESOURCE_GENERIC_WARNING);
  pbl_test_assert_eq(expandable_dialog_create_fake.call_count, 1);
  pbl_test_assert_eq(expandable_dialog_show_action_bar_fake.arg1_val, false);
  pbl_test_assert_eq(dialog_set_timeout_fake.arg1_val, DIALOG_TIMEOUT_INFINITE);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, result_dialog_creation_fails) {
  simple_dialog_create_fake.return_val = NULL;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert_eq(dialog_push_fake.call_count, 0);
  pbl_test_assert(s_complete_called);
  prv_assert_finished();

  simple_dialog_does_text_fit_fake.return_val = false;
  expandable_dialog_create_fake.return_val = NULL;
  s_complete_called = false;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert_eq(dialog_push_fake.call_count, 0);
  pbl_test_assert(s_complete_called);
}

PBL_TEST(timeline_actions_flow, missing_or_unknown_result) {
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_put_result_event(NULL);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  prv_assert_finished();

  s_complete_called = false;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result((ActionResultType)0x7f, s_no_attrs);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  pbl_test_assert_eq(dialog_push_fake.call_count, 0);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, progress_then_success) {
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  // no result within a second: a progress window comes up with a 5 s timeout
  pbl_test_assert_eq(prv_fire_last_timer(), 1000);
  pbl_test_assert_eq(progress_window_push_fake.call_count, 1);
  pbl_test_assert_eq(progress_window_set_back_disabled_fake.arg1_val, true);
  pbl_test_assert_eq(s_timers[s_num_timers].timeout_ms, 5000);

  Attribute attrs[] = {{.id = AttributeIdSubtitle, .cstring = "Sent"}};
  prv_send_result(ActionResultTypeSuccess, (AttributeList){1, attrs});
  pbl_test_assert_eq(progress_window_set_result_success_fake.call_count, 1);
  pbl_test_assert(!s_complete_called);

  // the progress window finishes its animation, then the result is shown
  s_progress_callbacks.finished(NULL, true, s_progress_context);
  pbl_test_assert_str_eq(s_dialog_text, "Sent");
  pbl_test_assert_eq(dialog_set_icon_fake.arg1_val, TIMELINE_RESOURCE_RESULT_SENT);
  pbl_test_assert_eq(progress_window_destroy_fake.call_count, 1);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(s_complete_success);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, progress_then_failure) {
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_fire_last_timer();
  prv_send_result(ActionResultTypeFailure, s_no_attrs);
  pbl_test_assert_eq(progress_window_set_result_failure_fake.call_count, 1);
  pbl_test_assert_eq(progress_window_set_result_failure_fake.arg1_val,
                     TIMELINE_RESOURCE_GENERIC_WARNING);
  pbl_test_assert_str_eq(progress_window_set_result_failure_fake.arg2_val, "Failed");

  s_progress_callbacks.finished(NULL, false, s_progress_context);
  pbl_test_assert_eq(dialog_push_fake.call_count, 0);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, progress_times_out) {
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_fire_last_timer();
  pbl_test_assert_eq(prv_fire_last_timer(), 5000);
  pbl_test_assert_eq(progress_window_set_result_failure_fake.call_count, 1);
  pbl_test_assert_str_eq(progress_window_set_result_failure_fake.arg2_val, "Failed");
  s_progress_callbacks.finished(NULL, true, s_progress_context);
  pbl_test_assert_str_eq(s_dialog_text, "Failed");
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
}

PBL_TEST(timeline_actions_flow, response_sends_label_and_sender) {
  TimelineItemAction reply = {.type = TimelineItemActionTypeResponse};
  prv_invoke_action(NULL, &reply, &s_pin, "On my way");
  pbl_test_assert_eq(s_invoked_num_attrs, 2);
  pbl_test_assert_eq(s_invoked_attrs[0].id, AttributeIdTitle);
  pbl_test_assert_str_eq(s_invoked_attrs[0].cstring, "On my way");
  pbl_test_assert_eq(s_invoked_attrs[1].id, AttributeIdSender);
  pbl_test_assert_str_eq(s_invoked_attrs[1].cstring, "555-0100");
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);

  // without a sender only the response goes out
  s_pin.attr_list.num_attributes = 1;
  prv_invoke_action(NULL, &reply, &s_pin, "Ok");
  pbl_test_assert_eq(s_invoked_num_attrs, 1);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, ancs_actions_send_the_notification) {
  prv_invoke_action(NULL, &s_ancs_response_action, &s_pin, NULL);
  // every attribute of the notification and its timestamp
  pbl_test_assert_eq(s_invoked_num_attrs, 3);
  pbl_test_assert_eq(s_invoked_attrs[0].id, AttributeIdTitle);
  pbl_test_assert_eq(s_invoked_attrs[1].id, AttributeIdSender);
  pbl_test_assert_eq(s_invoked_attrs[2].id, AttributeIdTimestamp);
  pbl_test_assert_eq(s_invoked_attrs[2].uint32, 1000);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);

  TimelineItemAction negative = {.type = TimelineItemActionTypeAncsNegative};
  prv_invoke_action(NULL, &negative, &s_pin, NULL);
  pbl_test_assert_eq(s_invoked_num_attrs, -1);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, ancs_dismiss_result) {
  notification_window_is_modal_fake.return_val = true;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeSuccessANCSDismiss, s_no_attrs);
  pbl_test_assert(s_complete_success);
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 1);
  pbl_test_assert_eq(ancs_perform_action_fake.arg0_val, 42);
  pbl_test_assert_eq(ancs_perform_action_fake.arg1_val, PBL_BT_ANCS_ACTION_NEGATIVE);

  // not from the notification popup: the UID may be stale, so nothing is dismissed
  notification_window_is_modal_fake.return_val = false;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeSuccessANCSDismiss, s_no_attrs);
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 1);

  // already dismissed
  notification_window_is_modal_fake.return_val = true;
  s_pin.header.dismissed = true;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeSuccessANCSDismiss, s_no_attrs);
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 1);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, chaining_result) {
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);

  TimelineItemAction chained = {.id = 9, .type = TimelineItemActionTypeGeneric};
  Attribute attrs[] = {{.id = AttributeIdTitle, .cstring = "Pick one"}};
  s_result = (PebbleSysNotificationActionResult){
    .type = ActionResultTypeChaining,
    .attr_list = {1, attrs},
    .action_group = {.num_actions = 1, .actions = &chained},
  };
  prv_put_result_event(&s_result);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(s_complete_success);
  // the result is kept for the chaining window
  pbl_test_assert_eq(notifications_get_event_fake.call_count, 1);
  pbl_test_assert_eq(notifications_put_event_fake.call_count, 0);
  pbl_test_assert_eq(action_chaining_window_push_fake.call_count, 1);
  pbl_test_assert_str_eq(action_chaining_window_push_fake.arg1_val, "Pick one");
  pbl_test_assert_ptr_eq(action_chaining_window_push_fake.arg2_val, &s_result.action_group);
  prv_assert_finished();

  // the user picks the chained action
  Window chaining_window;
  ActionChainingMenuSelectCb select_cb = action_chaining_window_push_fake.arg3_val;
  void *select_ctx = action_chaining_window_push_fake.arg4_val;
  select_cb(&chaining_window, &chained, select_ctx);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 2);
  pbl_test_assert_ptr_eq(timeline_invoke_action_fake.arg1_val, &chained);
  pbl_test_assert_eq(prv_num_subs(), 1);

  // its result closes the chaining window
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert_eq(window_stack_remove_fake.call_count, 1);
  pbl_test_assert_ptr_eq(window_stack_remove_fake.arg0_val, &chaining_window);
  prv_assert_finished();
  pbl_test_assert_eq(notifications_put_event_fake.call_count, 1);

  ActionChainingMenuClosedCb closed_cb = action_chaining_window_push_fake.arg5_val;
  closed_cb(action_chaining_window_push_fake.arg6_val);
  pbl_test_assert_eq(notifications_put_event_fake.call_count, 2);
}

PBL_TEST(timeline_actions_flow, do_response_result) {
  s_action_source = TimelineItemActionSourceModalNotification;
  alerts_preferences_get_notification_menu_content_size_fake.return_val = PreferredContentSizeLarge;
  timeline_actions_invoke_action(&s_generic_action, &s_pin, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeDoResponse, s_no_attrs);
  pbl_test_assert(s_complete_success);
  prv_assert_finished();

  // a reply menu for a copy of the item, with its ANCS reply turned into a response
  pbl_test_assert_eq(action_menu_open_fake.call_count, 1);
  pbl_test_assert_eq(action_menu_set_content_size_fake.arg1_val, PreferredContentSizeLarge);
  pbl_test_assert(gcolor_equal(s_menu_config.colors.background, SMS_REPLY_COLOR));
  const ActionMenuLevel *root = s_menu_config.root_level;
  pbl_test_assert_eq(root->num_items, 3);
  pbl_test_assert_str_eq(root->items[0].label, "Reply with Voice");

  const ActionMenuLevel *canned = prv_child(root, 1);
  prv_perform(&s_action_menu, &canned->items[0]);
  const TimelineItem *copy = timeline_invoke_action_fake.arg0_val;
  pbl_test_assert(copy != &s_pin);
  pbl_test_assert_eq(timeline_invoke_action_fake.arg1_val->type, TimelineItemActionTypeResponse);
  pbl_test_assert_eq(s_pin.action_group.actions[1].type, TimelineItemActionTypeAncsResponse);
  pbl_test_assert_str_eq(s_invoked_attrs[0].cstring, "Ok");
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);

  // closing the menu frees the copy and the hierarchy
  s_menu_config.did_close(&s_action_menu, NULL, s_menu_config.context);
  pbl_test_assert_eq(pbl_pp_session_set_responsiveness_fake.arg2_val, PBL_BT_RESPONSE_TIME_MAX);
}

PBL_TEST(timeline_actions_flow, ignored_failures) {
  NotificationInfo info = {.type = NotificationMobile, .id = {0x11}};
  timeline_actions_dismiss_all(&info, 1, NULL, prv_complete_cb, NULL);
  prv_send_result(ActionResultTypeFailure, s_no_attrs);
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  pbl_test_assert_eq(dialog_push_fake.call_count, 0);
  prv_assert_finished();
}

// Menus
///////////////////////////////////////////////////////////

static ActionMenu *prv_push_menu(ActionMenuLevel *root, ActionMenuDidCloseCb did_close) {
  ActionMenuConfig config = {
    .root_level = root,
    .context = &s_pin,
    .colors.background = GColorBlack,
    .did_close = did_close,
  };
  ActionMenu *menu = timeline_actions_push_action_menu(&config, NULL);
  pbl_test_assert_ptr_eq(menu, &s_action_menu);
  return menu;
}

static bool s_did_close_called;
static void *s_did_close_context;

static void prv_did_close(ActionMenu *menu, const ActionMenuItem *item, void *context) {
  s_did_close_called = true;
  s_did_close_context = context;
}

PBL_TEST(timeline_actions_flow, root_level_and_plain_actions) {
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(2, 1, TimelineItemActionSourceNotificationApp);
  pbl_test_assert_eq(s_action_source, TimelineItemActionSourceNotificationApp);
  pbl_test_assert_eq(root->separator_index, 1);
  pbl_test_assert_eq(pbl_pp_session_set_responsiveness_fake.arg2_val, PBL_BT_RESPONSE_TIME_MIN);

  timeline_actions_add_action_to_root_level(&s_generic_action, root);
  TimelineItemAction untitled = {.type = TimelineItemActionTypeRemove};
  timeline_actions_add_action_to_root_level(&untitled, root);
  pbl_test_assert_eq(root->num_items, 2);
  pbl_test_assert_str_eq(root->items[0].label, "Go");
  pbl_test_assert_str_eq(root->items[1].label, "[Action]");

  s_did_close_called = false;
  ActionMenu *menu = prv_push_menu(root, prv_did_close);
  // a clear foreground is replaced with one legible over the background
  pbl_test_assert(gcolor_equal(s_menu_config.colors.foreground, GColorWhite));

  prv_perform(menu, &root->items[0]);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 1);
  pbl_test_assert_ptr_eq(timeline_invoke_action_fake.arg1_val, &s_generic_action);
  pbl_test_assert_eq(action_menu_freeze_fake.call_count, 1);
  pbl_test_assert_eq(timeline_get_originator_id_fake.call_count, 1);

  // the menu closes while the action is pending
  s_menu_config.did_close(menu, &root->items[0], s_menu_config.context);
  pbl_test_assert(s_did_close_called);
  pbl_test_assert_ptr_eq(s_did_close_context, &s_pin);

  // the result is then pushed on its own instead of into the menu
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert_eq(action_menu_set_result_window_fake.call_count, 0);
  pbl_test_assert_eq(dialog_push_fake.call_count, 1);
  pbl_test_assert_eq(action_menu_close_fake.call_count, 0);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, result_shown_in_menu) {
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  timeline_actions_add_action_to_root_level(&s_generic_action, root);
  ActionMenu *menu = prv_push_menu(root, NULL);
  prv_perform(menu, &root->items[0]);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert_eq(action_menu_set_result_window_fake.call_count, 1);
  pbl_test_assert_ptr_eq(action_menu_set_result_window_fake.arg1_val,
                         &s_simple_dialog.dialog.window);
  pbl_test_assert_eq(action_menu_close_fake.call_count, 1);
  s_menu_config.did_close(menu, &root->items[0], s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, action_on_invalid_item) {
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  timeline_actions_add_action_to_root_level(&s_generic_action, root);
  ActionMenu *menu = prv_push_menu(root, NULL);
  s_pin.header.type = TimelineItemTypeUnknown;
  prv_perform(menu, &root->items[0]);
  pbl_test_assert_eq(action_menu_close_fake.call_count, 1);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 0);
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, dismiss_shows_first_use_tutorial) {
  alerts_preferences_check_and_set_first_use_complete_fake.return_val = false;
  ActionMenuLevel *root = timeline_actions_create_action_menu_root_level(
      1, 0, TimelineItemActionSourceModalNotification);
  timeline_actions_add_action_to_root_level(&s_dismiss_action, root);
  ActionMenu *menu = prv_push_menu(root, NULL);
  prv_perform(menu, &root->items[0]);
  pbl_test_assert_eq(expandable_dialog_create_with_params_fake.call_count, 1);
  pbl_test_assert_eq(expandable_dialog_push_fake.call_count, 1);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 1);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, response_levels) {
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  TimelineItemAction reply = {
    .type = TimelineItemActionTypeResponse,
    .attr_list = {1, (Attribute[1]){{.id = AttributeIdTitle, .cstring = "Reply"}}},
  };
  timeline_actions_add_action_to_root_level(&reply, root);
  pbl_test_assert_str_eq(root->items[0].label, "Reply");
  const ActionMenuLevel *responses = prv_child(root, 0);
  pbl_test_assert_eq(responses->num_items, 3);
  pbl_test_assert_str_eq(responses->items[0].label, "Voice");
  pbl_test_assert_str_eq(responses->items[1].label, "Canned messages");
  pbl_test_assert_str_eq(responses->items[2].label, "Emoji");

  // default canned responses
  const ActionMenuLevel *canned = prv_child(responses, 1);
  pbl_test_assert_eq(canned->num_items, 5);
  pbl_test_assert_str_eq(canned->items[0].label, "Ok");
  pbl_test_assert_str_eq(canned->items[4].label, "Call you later");

  const ActionMenuLevel *emoji = prv_child(responses, 2);
  pbl_test_assert_eq(emoji->num_items, 21);
  pbl_test_assert_eq(emoji->display_mode, ActionMenuLevelDisplayModeGlyphGrid);
  // U+2764 needs U+FE0F, or phones show the heart as a black text glyph
  pbl_test_assert_str_eq(emoji->items[5].label, "\xe2\x9d\xa4\xef\xb8\x8f");

  // picking a canned response sends it
  ActionMenu *menu = prv_push_menu(root, NULL);
  prv_perform(menu, &canned->items[2]);
  pbl_test_assert_str_eq(s_invoked_attrs[0].cstring, "No");
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, response_levels_from_the_phone) {
  static struct {
    uint16_t len;
    char data[12];
  } PBL_PACKED list = {10, "Sure\0Later"};
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  TimelineItemAction reply = {
    .type = TimelineItemActionTypeResponse,
    .attr_list = {
      2, (Attribute[2]){
           {.id = AttributeIdCannedResponses, .string_list = (struct pbl_string_list *)&list},
           {.id = AttributeIdEmojiSupported, .uint8 = 0},
         }
    },
  };
  timeline_actions_add_action_to_root_level(&reply, root);
  const ActionMenuLevel *responses = prv_child(root, 0);
  // no emoji
  pbl_test_assert_eq(responses->num_items, 2);
  const ActionMenuLevel *canned = prv_child(responses, 1);
  pbl_test_assert_eq(canned->num_items, 2);
  pbl_test_assert_str_eq(canned->items[0].label, "Sure");
  pbl_test_assert_str_eq(canned->items[1].label, "Later");
  ActionMenu *menu = prv_push_menu(root, NULL);
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, standalone_response_menu) {
  TimelineItemAction reply = {.type = TimelineItemActionTypeResponse};
  ActionMenu *menu = timeline_actions_push_response_menu(&s_pin, &reply, GColorRed, NULL, NULL,
                                                         TimelineItemActionSourceSendTextApp, true);
  pbl_test_assert_ptr_eq(menu, &s_action_menu);
  pbl_test_assert_eq(s_action_source, TimelineItemActionSourceSendTextApp);
  const ActionMenuLevel *root = s_menu_config.root_level;
  pbl_test_assert_str_eq(root->items[0].label, "Reply with Voice");
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

static const ActionMenuLevel *prv_postpone_menu(void) {
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  static TimelineItemAction postpone = {.type = TimelineItemActionTypePostpone};
  timeline_actions_add_action_to_root_level(&postpone, root);
  prv_push_menu(root, NULL);
  return prv_child(root, 0);
}

static void prv_check_postpone(int index, time_t expected) {
  const ActionMenuLevel *postpone = prv_postpone_menu();
  prv_perform(&s_action_menu, &postpone->items[index]);
  pbl_test_assert_eq(s_invoked_num_attrs, 1);
  pbl_test_assert_eq(s_invoked_attrs[0].id, AttributeIdTimestamp);
  pbl_test_assert_eq(s_invoked_attrs[0].uint32, (uint32_t)expected);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  s_menu_config.did_close(&s_action_menu, NULL, s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, postpone_morning) {
  // 09:30
  const ActionMenuLevel *postpone = prv_postpone_menu();
  pbl_test_assert_eq(postpone->num_items, 3);
  pbl_test_assert_str_eq(postpone->items[0].label, "In 15 minutes");
  pbl_test_assert_str_eq(postpone->items[1].label, "Later today");
  pbl_test_assert_str_eq(postpone->items[2].label, "Tomorrow");
  s_menu_config.did_close(&s_action_menu, NULL, s_menu_config.context);

  prv_check_postpone(0, 1420104600 + 15 * 60);
  // later today is noon
  prv_check_postpone(1, 1420113600);
  // 09:00 tomorrow
  prv_check_postpone(2, 1420189200);
}

PBL_TEST(timeline_actions_flow, postpone_afternoon_and_evening) {
  // 14:00: later today is 18:00
  fake_rtc_init(0, 1420120800);
  prv_check_postpone(1, 1420135200);

  // 17:20: later today is two hours on
  fake_rtc_init(0, 1420132800);
  prv_check_postpone(1, 1420132800 + 7200);

  // 21:00: no later today
  fake_rtc_init(0, 1420146000);
  const ActionMenuLevel *postpone = prv_postpone_menu();
  pbl_test_assert_eq(postpone->num_items, 2);
  pbl_test_assert_str_eq(postpone->items[1].label, "Tomorrow");
  s_menu_config.did_close(&s_action_menu, NULL, s_menu_config.context);
}

// Voice replies
///////////////////////////////////////////////////////////

static void prv_put_dictation(DictationSessionStatus status, char *text) {
  voice_window_set_result_handler_fake.arg1_val(status, text, 0,
                                                voice_window_set_result_handler_fake.arg2_val);
}

static ActionMenu *prv_start_voice(ActionMenuLevel **root_out) {
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  static TimelineItemAction reply = {.type = TimelineItemActionTypeResponse};
  timeline_actions_add_action_to_root_level(&reply, root);
  ActionMenu *menu = prv_push_menu(root, NULL);
  const ActionMenuLevel *responses = prv_child(root, 0);
  prv_perform(menu, &responses->items[0]);
  pbl_test_assert_eq(action_menu_freeze_fake.call_count, 1);
  pbl_test_assert_eq(voice_window_create_fake.arg2_val, VoiceEndpointSessionTypeDictation);
  pbl_test_assert_eq(voice_window_push_fake.call_count, 1);
  pbl_test_assert_eq(voice_window_set_result_handler_fake.call_count, 1);
  pbl_test_assert_ptr_eq(voice_window_set_result_handler_fake.arg0_val, &s_voice_window);
  *root_out = root;
  return menu;
}

PBL_TEST(timeline_actions_flow, voice_reply) {
  ActionMenuLevel *root;
  ActionMenu *menu = prv_start_voice(&root);
  char text[] = "Running late";
  prv_put_dictation(DictationSessionStatusSuccess, text);
  pbl_test_assert_eq(s_invoked_num_attrs, 2);
  pbl_test_assert_str_eq(s_invoked_attrs[0].cstring, "Running late");

  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert_eq(voice_window_destroy_fake.call_count, 1);
  prv_assert_finished();
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

PBL_TEST(timeline_actions_flow, voice_reply_cancelled) {
  ActionMenuLevel *root;
  ActionMenu *menu = prv_start_voice(&root);
  prv_put_dictation(DictationSessionStatusFailureTranscriptionRejected, NULL);
  pbl_test_assert_eq(action_menu_unfreeze_fake.call_count, 1);
  pbl_test_assert_eq(voice_window_destroy_fake.call_count, 1);
  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 0);
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}

// Dismiss all
///////////////////////////////////////////////////////////

static TimelineItemAction s_stored_dismiss;

static bool prv_notification_storage_get(const Uuid *id, TimelineItem *item) {
  if (id->byte0 == 0xEE) {
    return false;
  }
  *item = (TimelineItem){
    .header = {.id = *id, .type = TimelineItemTypeNotification},
    .action_group = {.num_actions = id->byte0 == 0xDD ? 0 : 1, .actions = &s_stored_dismiss},
  };
  return true;
}

static int prv_reminder_db_read_item(TimelineItem *item, TimelineItemId *id) {
  if (id->byte0 == 0xEE) {
    return -1;
  }
  return prv_notification_storage_get(id, item) ? 0 : -1;
}

static void prv_run_dismiss_all(void) {
  // each step queues a send on the work queue, which queues the next step on Main
  while (list_count(s_sys_work_callback_head) > 0) {
    fake_sys_work_callbacks_invoke(1);
    while (main_work_call_fake.call_count > 0) {
      pbl_work_call_fn_t cb = main_work_call_fake.arg0_val;
      void *data = main_work_call_fake.arg1_val;
      RESET_FAKE(main_work_call);
      cb(data);
    }
  }
}

PBL_TEST(timeline_actions_flow, dismiss_all_ancs_bulk_mode) {
  s_stored_dismiss = (TimelineItemAction){.type = TimelineItemActionTypeAncsNegative};
  notification_storage_get_fake.custom_fake = prv_notification_storage_get;
  reminder_db_read_item_fake.custom_fake = prv_reminder_db_read_item;
  NotificationInfo infos[] = {
    {.type = NotificationMobile, .id = {0x01}},
    {.type = NotificationMobile, .id = {0xEE}}, // missing
    {.type = NotificationReminder, .id = {0x02}},
    {.type = NotificationReminder, .id = {0xEE}}, // missing
    {.type = NotificationMobile, .id = {0xDD}},   // no dismiss action
    {.type = NotificationMobile, .id = {0x03}},
  };
  timeline_actions_dismiss_all(infos, PBL_ARRAY_SIZE(infos), NULL, prv_complete_cb, NULL);
  prv_run_dismiss_all();

  pbl_test_assert_eq(timeline_invoke_action_fake.call_count, 3);
  // bulk mode only after the first ANCS dismiss
  pbl_test_assert_eq(timeline_enable_ancs_bulk_action_mode_fake.call_count, 6);
  pbl_test_assert_eq(timeline_enable_ancs_bulk_action_mode_fake.arg0_history[0], false);
  pbl_test_assert_eq(timeline_enable_ancs_bulk_action_mode_fake.arg0_history[2], true);
  pbl_test_assert_eq(timeline_enable_ancs_bulk_action_mode_fake.arg0_history[4], true);
  pbl_test_assert_eq(timeline_enable_async_remote_action_mode_fake.arg0_history[0], true);
  pbl_test_assert_eq(timeline_enable_async_remote_action_mode_fake.arg0_history[1], false);

  // still waiting for the results
  pbl_test_assert(!s_complete_called);
  prv_send_result(ActionResultTypeSuccess, s_no_attrs);
  pbl_test_assert(s_complete_success);
  prv_assert_finished();
}

PBL_TEST(timeline_actions_flow, dismiss_all_nothing_to_do) {
  notification_storage_get_fake.custom_fake = prv_notification_storage_get;
  alerts_preferences_check_and_set_first_use_complete_fake.return_val = false;
  ActionMenuLevel *root =
      timeline_actions_create_action_menu_root_level(1, 0, TimelineItemActionSourceTimeline);
  timeline_actions_add_action_to_root_level(&s_generic_action, root);
  ActionMenu *menu = prv_push_menu(root, NULL);

  NotificationInfo infos[] = {{.type = NotificationMobile, .id = {0xEE}}};
  timeline_actions_dismiss_all(infos, 1, menu, prv_complete_cb, NULL);
  pbl_test_assert_eq(action_menu_freeze_fake.call_count, 1);
  pbl_test_assert_eq(expandable_dialog_push_fake.call_count, 1);
  prv_run_dismiss_all();
  pbl_test_assert(s_complete_called);
  pbl_test_assert(!s_complete_success);
  pbl_test_assert_eq(action_menu_close_fake.call_count, 1);
  prv_assert_finished();
  s_menu_config.did_close(menu, NULL, s_menu_config.context);
}
