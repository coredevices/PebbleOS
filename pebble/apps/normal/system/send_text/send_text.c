/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "send_text.h"

#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_exit_reason.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/apps/system/send_text/prefs.h>
#include <pebble/apps/system/timeline/peek_layer.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/blob_db/watch_app_prefs_db.h>
#include <pebble/services/contacts/contacts.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/send_text_service.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/services/timeline/timeline_actions.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/ui.h>
#include <resource/resource_ids.auto.h>

#ifdef CONFIG_PLATFORM_TOUCH
#include "../chat/chat_app.h"
#endif

#define SEND_TEXT_APP_HIGHLIGHT_COLOR PBL_IF_COLOR_ELSE(SMS_REPLY_COLOR, GColorBlack)

typedef int ContactId;

typedef struct {
  ListNode node;
  ContactId id;
  char *name;
  char *display_number;
  char *number; // Points to a substring within display_number (the part without the ❤)
} ContactNode;

typedef struct SendTextAppData {
  Window window;
  MenuLayer menu_layer;
  PeekLayer no_contacts_layer;
  StatusBarLayer status_layer;

  ContactNode *contact_list_head;

  struct pbl_wire_subscriber notification_subscriber;
  //! The app itself, not the chat UI's picker: a sent message exits to the watchface
  bool standalone;
} SendTextAppData;

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Action menu functions

static void prv_action_menu_did_close(ActionMenu *action_menu, const ActionMenuItem *item,
                                      void *context) {
  TimelineItem *timeline_item = context;
  timeline_item_destroy(timeline_item);
}

static void prv_action_handle_response(void *notification, void *context) {
  SendTextAppData *data = context;

  if (notifications_get_event_type(notification) != NotificationActionResult) {
    // Not what we want
    return;
  }

  PebbleSysNotificationEvent event;
  if (!notifications_get_event(notification, &event)) {
    return;
  }
  const PebbleSysNotificationActionResult *action_result = event.action_result;
  const bool success = action_result && (action_result->type == ActionResultTypeSuccess);
  notifications_put_event(&event);
  if (action_result == nullptr) {
    return;
  }

  // Each action result can only service one response event
  pbl_wire_unsubscribe(&data->notification_subscriber);

  if (success) {
    // Set the exit reason as "action performed successfully" so we return to the watchface
    // when we remove the window from the stack to exit the app
    if (data->standalone) {
      app_exit_reason_set(APP_EXIT_ACTION_PERFORMED_SUCCESSFULLY);
    }
    app_window_stack_remove(&data->window, false);
  }
}

static TimelineItem *prv_create_timeline_item(const char *number) {
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs((uint8_t *)SEND_TEXT_NOTIF_PREF_KEY,
                                                           strlen(SEND_TEXT_NOTIF_PREF_KEY));
  if (!notif_prefs) {
    return nullptr;
  }

  AttributeList attr_list = {};
  attribute_list_add_cstring(&attr_list, AttributeIdSender, number);

  TimelineItem *item =
      timeline_item_create_with_attributes(0, 0, TimelineItemTypeNotification, LayoutIdNotification,
                                           &attr_list, &notif_prefs->action_group);
  if (item) {
    item->header.id = (Uuid)UUID_SEND_SMS;
    item->header.parent_id = (Uuid)UUID_SEND_TEXT_DATA_SOURCE;
  }

  attribute_list_destroy_list(&attr_list);
  ios_notif_pref_db_free_prefs(notif_prefs);

  return item;
}

static void prv_open_action_menu(SendTextAppData *data, const char *number) {
  TimelineItem *item = prv_create_timeline_item(number);

  // This handles the case where item is NULL, so no need to check for that
  TimelineItemAction *reply_action =
      timeline_item_find_action_by_type(item, TimelineItemActionTypeResponse);

  if (!reply_action) {
    PBL_LOG_ERR("Not opening response menu - unable to load reply action");
    timeline_item_destroy(item);
    return;
  }

  timeline_actions_push_response_menu(item, reply_action, SEND_TEXT_APP_HIGHLIGHT_COLOR,
                                      prv_action_menu_did_close, data->window.parent_window_stack,
                                      TimelineItemActionSourceSendTextApp,
                                      false /* standalone_reply */);

  // Still subscribed if the previous menu went away without a response
  pbl_wire_unsubscribe(&data->notification_subscriber);
  data->notification_subscriber = (struct pbl_wire_subscriber){
    .chan = &notification_chan,
    .fn = prv_action_handle_response,
    .context = data,
  };
  pbl_wire_subscribe(&data->notification_subscriber);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Contact list functions

static void prv_clear_contact_list(SendTextAppData *data) {
  while (data->contact_list_head) {
    ContactNode *old_head = data->contact_list_head;
    data->contact_list_head = (ContactNode *)list_pop_head((ListNode *)old_head);

    // Only need to free display_number since number shares the same buffer
    app_free(old_head->display_number);
    app_free(old_head->name);
    app_free(old_head);
  }
}

static void prv_add_contact_to_list(ContactId id, const char *name, const char *number, bool is_fav,
                                    void *callback_context) {
  SendTextAppData *data = callback_context;

  ContactNode *new_node = app_zalloc_check(sizeof(ContactNode));
  list_init((ListNode *)new_node);
  new_node->id = id;

  const size_t name_size = strlen(name) + 1;
  new_node->name = app_zalloc_check(name_size);
  strcpy(new_node->name, name);

  const char *fav_str = (is_fav ? "❤ " : "");
  const size_t display_number_size = strlen(fav_str) + strlen(number) + 1;
  new_node->display_number = app_zalloc_check(display_number_size);
  strcpy(new_node->display_number, fav_str);
  strcat(new_node->display_number, number);

  // Store the number string (the part after "fav_str") to forward to the phone
  new_node->number = (new_node->display_number + strlen(fav_str));

  list_append((ListNode *)data->contact_list_head, (ListNode *)new_node);

  if (!data->contact_list_head) {
    data->contact_list_head = new_node;
  }
}

static void prv_read_contacts_from_prefs(SendTextAppData *data) {
  SerializedSendTextPrefs *prefs = watch_app_prefs_get_send_text();
  if (prefs) {
    int num_contacts = 0;

    for (int i = 0; i < prefs->num_contacts; i++) {
      SerializedSendTextContact *pref = &prefs->contacts[i];

      Contact *contact = contacts_get_contact_by_uuid(&pref->contact_uuid);
      if (!contact) {
        continue;
      }

      for (int j = 0; j < contact->addr_list.num_addresses; j++) {
        if (uuid_equal(&contact->addr_list.addresses[j].id, &pref->address_uuid)) {
          const char *name = attribute_get_string(&contact->attr_list, AttributeIdTitle,
                                                  (char *)pbl_i18n_get("Unknown", data));
          const char *number = attribute_get_string(&contact->addr_list.addresses[j].attr_list,
                                                    AttributeIdAddress, "");
          prv_add_contact_to_list(num_contacts++, name, number, pref->is_fav, data);
        }
      }

      contacts_free_contact(contact);
    }
  }

  pbl_free(prefs);
}

static void prv_update_contact_list(SendTextAppData *data) {
  prv_clear_contact_list(data);
  prv_read_contacts_from_prefs(data);
}

static bool prv_has_contacts(SendTextAppData *data) {
  return (list_count((ListNode *)data->contact_list_head) > 0);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! Menu Layer Callbacks

static uint16_t prv_contact_list_get_num_rows_callback(MenuLayer *menu_layer,
                                                       uint16_t section_index,
                                                       void *callback_context) {
  SendTextAppData *data = callback_context;
  return (uint16_t)list_count((ListNode *)data->contact_list_head);
}

#if PBL_ROUND
static int16_t prv_contact_list_get_header_height_callback(MenuLayer *menu_layer,
                                                           uint16_t section_index,
                                                           void *callback_context) {
  return MENU_CELL_ROUND_UNFOCUSED_SHORT_CELL_HEIGHT;
}
#endif

static int16_t prv_contact_list_get_cell_height_callback(MenuLayer *menu_layer,
                                                         MenuIndex *cell_index,
                                                         void *callback_context) {
  return PBL_IF_RECT_ELSE(menu_cell_basic_cell_height(),
                          (menu_layer_is_index_selected(menu_layer, cell_index)
                               ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                               : MENU_CELL_ROUND_UNFOCUSED_TALL_CELL_HEIGHT));
}

#if PBL_ROUND
static void prv_contact_list_draw_header_callback(GContext *ctx, const Layer *cell_layer,
                                                  uint16_t section_index, void *callback_context) {
  SendTextAppData *data = callback_context;
  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  GRect box = cell_layer->bounds;
  box.origin.y -= 2;
  graphics_context_set_text_color(ctx,
                                  system_theme_is_dark_mode() ? GColorLightGray : GColorDarkGray);
  graphics_draw_text(ctx, pbl_i18n_get("Select Contact", data), font, box, GTextOverflowModeFill,
                     GTextAlignmentCenter, nullptr);
}
#endif

static void prv_contact_list_draw_row_callback(GContext *ctx, const Layer *cell_layer,
                                               MenuIndex *cell_index, void *callback_context) {
  SendTextAppData *data = (SendTextAppData *)callback_context;

  ContactNode *node =
      (ContactNode *)list_get_at((ListNode *)data->contact_list_head, cell_index->row);
  if (!node) {
    return;
  }

  menu_cell_basic_draw(ctx, cell_layer, node->name, node->display_number, nullptr);
}

static void prv_contact_list_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                             void *callback_context) {
  SendTextAppData *data = (SendTextAppData *)callback_context;

  ContactNode *node =
      (ContactNode *)list_get_at((ListNode *)data->contact_list_head, cell_index->row);
  if (!node) {
    return;
  }

  prv_open_action_menu(data, node->number);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
//! App boilerplate

static void prv_init(void) {
  SendTextAppData *data = app_zalloc_check(sizeof(SendTextAppData));
  app_state_set_user_data(data);

  Window *window = &data->window;
  window_init(window, WINDOW_NAME("Chat"));
  window_set_user_data(window, data);

  Layer *window_root_layer = &window->layer;

  prv_update_contact_list(data);

  if (prv_has_contacts(data)) {
    const GRect menu_layer_frame = grect_inset(
        window_root_layer->bounds,
        GEdgeInsets(STATUS_BAR_LAYER_HEIGHT, 0, PBL_IF_ROUND_ELSE(STATUS_BAR_LAYER_HEIGHT, 0), 0));
    menu_layer_init(&data->menu_layer, &menu_layer_frame);
    menu_layer_set_callbacks(&data->menu_layer, data,
                             &(MenuLayerCallbacks){
                               .get_num_rows = prv_contact_list_get_num_rows_callback,
                               .get_cell_height = prv_contact_list_get_cell_height_callback,
    // On round we show the "Select Contact" text in a menu cell header, but on rect we show it
    // in the status bar (see below)
#if PBL_ROUND
                               .draw_header = prv_contact_list_draw_header_callback,
                               .get_header_height = prv_contact_list_get_header_height_callback,
#endif
                               .draw_row = prv_contact_list_draw_row_callback,
                               .select_click = prv_contact_list_select_callback,
                             });

#if PBL_COLOR
    menu_layer_set_highlight_colors(&data->menu_layer, SEND_TEXT_APP_HIGHLIGHT_COLOR, GColorWhite);
#endif
    menu_layer_set_click_config_onto_window(&data->menu_layer, &data->window);
    menu_layer_set_scroll_wrap_around(&data->menu_layer,
                                      shell_prefs_get_menu_scroll_wrap_around_enable());
    menu_layer_set_scroll_vibe_on_wrap(
        &data->menu_layer,
        shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnWrapAround);
    menu_layer_set_scroll_vibe_on_blocked(
        &data->menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnLocked);
    layer_add_child(&data->window.layer, menu_layer_get_layer(&data->menu_layer));

    StatusBarLayer *status_layer = &data->status_layer;
    status_bar_layer_init(status_layer);
    status_bar_layer_set_colors_follow_theme(status_layer, true /* transparent_background */);
    // On rect we show the "Select Contact" text in the status bar, but on round the status bar
    // shows the clock time and we use a menu cell header to display "Select Contact" (see above)
#if PBL_RECT
    status_bar_layer_set_title(status_layer, pbl_i18n_get("Select Contact", data),
                               false /* revert */, false /* animate */);
    status_bar_layer_set_separator_mode(status_layer, StatusBarLayerSeparatorModeDotted);
#endif
    layer_add_child(window_root_layer, status_bar_layer_get_layer(&data->status_layer));
  } else {
    PeekLayer *peek_layer = &data->no_contacts_layer;
    peek_layer_init(peek_layer, &data->window.layer.bounds);
    const GFont title_font = system_theme_get_font_for_default_size(TextStyleFont_Title);
    peek_layer_set_title_font(peek_layer, title_font);
    TimelineResourceInfo timeline_res = {
      .res_id = TIMELINE_RESOURCE_GENERIC_WARNING,
    };
    peek_layer_set_icon(peek_layer, &timeline_res);
    peek_layer_set_title(peek_layer, pbl_i18n_get("Add contacts in\nmobile app", data));
    peek_layer_set_background_color(peek_layer, GColorLightGray);
    peek_layer_play(peek_layer);
    layer_add_child(window_root_layer, &peek_layer->layer);
  }

  const bool animated = true;
  app_window_stack_push(&data->window, animated);
}

static void prv_deinit(void) {
  SendTextAppData *data = app_state_get_user_data();
  pbl_wire_unsubscribe(&data->notification_subscriber);
  status_bar_layer_deinit(&data->status_layer);
  peek_layer_deinit(&data->no_contacts_layer);
  menu_layer_deinit(&data->menu_layer);
  pbl_i18n_free_all(data);
  prv_clear_contact_list(data);
  app_free(data);
}

void send_text_push_contact_picker(void) {
  SendTextAppData *data = app_state_get_user_data();
  if (data) {
    app_window_stack_push(&data->window, true /* animated */);
  } else {
    prv_init();
  }
}

static void prv_main(void) {
#ifdef CONFIG_PLATFORM_TOUCH
  // A phone that syncs chats gets the chat UI; others keep this contact list
  if (chat_app_is_supported()) {
    chat_app_main();
    if (app_state_get_user_data()) {
      prv_deinit();
    }
    return;
  }
#endif
  prv_init();
  ((SendTextAppData *)app_state_get_user_data())->standalone = true;
  app_event_loop();
  prv_deinit();
#ifdef CONFIG_PLATFORM_TOUCH
  // An Open chat that came while this ran can't reach the chat UI any more
  chat_app_drop_launch_hint();
#endif
}

const PebbleProcessMd *send_text_app_get_info(void) {
  static const PebbleProcessMdSystem s_send_text_app_info = {
    .common =
        {
          .main_func = prv_main,
          .uuid = UUID_SEND_TEXT_DATA_SOURCE,
        },
    .name = pbl_i18n_noop("Chat"),
    .icon_resource_id = RESOURCE_ID_SEND_TEXT_APP_GLANCE,
  };

  // If the phone doesn't support this app, we will act as if it's not installed by returning NULL
  bool app_supported = send_text_service_is_send_text_supported();
#ifdef CONFIG_PLATFORM_TOUCH
  app_supported = app_supported || chat_app_is_supported();
#endif
  return app_supported ? (const PebbleProcessMd *)&s_send_text_app_info : nullptr;
}
