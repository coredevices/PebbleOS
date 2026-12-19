/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
#include "favorites.h"

#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/malloc.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/gdraw_command_image.h>
#include <pebble/shell/system_theme.h>
#ifdef CONFIG_TOUCH
#include <pebble/applib/touch_service.h>
#endif
#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/phone_call.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/ui.h>
#include <resource/resource_ids.auto.h>

#if __has_include(<pebble/services/blob_db/chat_db.h>)
#include <pebble/services/blob_db/chat_db.h>

static bool prv_favorite(const uint8_t *key, int key_len, const uint8_t *val, int val_len,
                         void *context) {
  ChatDbFavorite fav;
  if (key_len && key[0] == CHAT_DB_KIND_FAVORITE && chat_db_parse_favorite(val, val_len, &fav) &&
      (fav.network == ChatDbNetworkSms || fav.network == ChatDbNetworkIMessage)) {
    call_favorites_add(context, fav.name.str, fav.name.len, fav.address.str, fav.address.len,
                       fav.order);
  }
  return true;
}

static void prv_load(CallFavorites *list) {
  chat_db_each(prv_favorite, list);
}
#else
#include <pebble/services/blob_db/watch_app_prefs_db.h>
#include <pebble/services/contacts/contacts.h>
#include <pebble/services/timeline/timeline.h>

// The original Chat app stores the selected address alongside the contact UUID.
static void prv_load(CallFavorites *list) {
  SerializedSendTextPrefs *prefs = watch_app_prefs_get_send_text();
  for (int i = 0; prefs && i < prefs->num_contacts; i++) {
    SerializedSendTextContact *pref = &prefs->contacts[i];
    if (!pref->is_fav) {
      continue;
    }
    Contact *contact = contacts_get_contact_by_uuid(&pref->contact_uuid);
    if (!contact) {
      continue;
    }
    for (int j = 0; j < contact->addr_list.num_addresses; j++) {
      if (uuid_equal(&contact->addr_list.addresses[j].id, &pref->address_uuid)) {
        const char *name = attribute_get_string(&contact->attr_list, AttributeIdTitle, "");
        const char *address = attribute_get_string(&contact->addr_list.addresses[j].attr_list,
                                                   AttributeIdAddress, "");
        call_favorites_add(list, name, strlen(name), address, strlen(address), i);
        break;
      }
    }
    contacts_free_contact(contact);
  }
  pbl_free(prefs);
}
#endif

typedef struct {
  Window home;
  StatusBarLayer status;
  MenuLayer menu;
  CallFavorites favorites;
  GDrawCommandImage *heart;
  GDrawCommandImage *phone;
  GDrawCommandImage *outgoing;
  Window editor;
  CallFavorite target;
  AppTimer *timer;
  unsigned ticks;
  int key;
  bool confirm;
  bool manual;
  bool ready;
  bool enabled;
#ifdef CONFIG_TOUCH
  int pressed;
#endif
} CallApp;

static const char s_keys[] = "123456789+0<";
enum {
  KeyDelete = 11,
  KeyReview,
  KeyCount
};

static void prv_stop(CallApp *app) {
  if (app->timer) {
    app_timer_cancel(app->timer);
    app->timer = nullptr;
  }
  if (app->confirm) {
    phone_call_prepare_dial(false);
    app->confirm = false;
  }
  app->ready = false;
}

static void prv_poll(void *data) {
  CallApp *app = data;
  app->timer = nullptr;
  const bool was_ready = app->ready;
  // A double click on the menu or Review must not confirm a call.
  app->ready = app->ticks >= 2 && phone_call_dial_ready();
  if (++app->ticks < 80) {
    app->timer = app_timer_register(250, prv_poll, app);
  }
  if (!app->timer) {
    app->ready = false;
    phone_call_prepare_dial(false);
  }
  if (was_ready != app->ready || !app->timer) {
    layer_mark_dirty(&app->editor.layer);
  }
}

static void prv_review(CallApp *app) {
  app->confirm = true;
  app->enabled = bt_handsfree_is_enabled();
  app->ticks = 0;
  if (app->enabled) {
    phone_call_prepare_dial(true);
    prv_poll(app);
  }
  layer_mark_dirty(&app->editor.layer);
}

static void prv_close_editor(void *context) {
  CallApp *app = context;
  app->timer = nullptr;
  if (app->confirm && phone_call_is_preparing_dial()) {
    // The phone was busy. Refresh the button, never automatically retry the call.
    prv_poll(app);
    layer_mark_dirty(&app->editor.layer);
    return;
  }
  window_stack_remove(&app->editor, false);
}

static void prv_activate(CallApp *app, int key) {
  if (app->confirm) {
    if (app->ready && phone_call_dial_ready()) {
      PebblePhoneCaller *caller = phone_call_util_create_caller(
          app->target.number, app->target.name[0] ? app->target.name : nullptr);
      if (caller) {
        phone_call_dial(caller);
        // Keep the handset behind the modal until its opening animation covers the app.
        app->ready = false;
        app_timer_cancel(app->timer);
        app->timer = app_timer_register(400, prv_close_editor, app);
        if (!app->timer) {
          prv_close_editor(app);
        }
      }
    }
    return;
  }
  char *number = app->target.number;
  size_t len = strlen(number);
  if (key == KeyReview) {
    if (call_number_valid(number)) {
      prv_review(app);
    }
  } else if (key == KeyDelete) {
    if (len) {
      number[len - 1] = 0;
    }
  } else if (len < sizeof(app->target.number) - 1 && (!len || s_keys[key] != '+') &&
             (len < 15 || number[0] == '+')) {
    number[len] = s_keys[key];
    number[len + 1] = 0;
  }
  layer_mark_dirty(&app->editor.layer);
}

static void prv_click(ClickRecognizerRef recognizer, void *context) {
  CallApp *app = app_state_get_user_data();
  ButtonId button = click_recognizer_get_button_id(recognizer);
  if (button == BUTTON_ID_BACK) {
    if (app->confirm && app->manual) {
      prv_stop(app);
      layer_mark_dirty(&app->editor.layer);
    } else {
      window_stack_remove(&app->editor, true);
    }
  } else if (button == BUTTON_ID_SELECT) {
    prv_activate(app, app->key);
  } else if (!app->confirm) {
    app->key = (app->key + (button == BUTTON_ID_UP ? KeyCount - 1 : 1)) % KeyCount;
    layer_mark_dirty(&app->editor.layer);
  }
}

static void prv_clicks(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 180, prv_click);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 180, prv_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_click);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_click);
}

static GRect prv_cell(GSize size, int key) {
  const int h = (size.h - 32) / 5;
  if (key == KeyReview) {
    return GRect(0, 32 + 4 * h, size.w, size.h - 32 - 4 * h);
  }
  return GRect((key % 3) * size.w / 3, 32 + (key / 3) * h, size.w / 3, h);
}

static void prv_text(GContext *ctx, GRect frame, const char *text, GColor color) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), frame,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
}

static GRect prv_confirm_button(GSize size) {
  return GRect(20, size.h - 84, size.w - 40, 42);
}

static void prv_draw(Layer *layer, GContext *ctx) {
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, &layer->bounds);
  CallApp *app = app_state_get_user_data();
  GSize size = layer->bounds.size;
  if (app->confirm) {
    graphics_context_set_fill_color(ctx, GColorVividCerulean);
    graphics_fill_rect(ctx, &GRect(0, 0, size.w, 86));
    if (app->outgoing) {
      gdraw_command_image_draw(ctx, app->outgoing, GPoint((size.w - 80) / 2, 3));
    }
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx,
                       app->target.name[0] ? app->target.name : pbl_i18n_get("Call number?", app),
                       fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD), GRect(4, 85, size.w - 8, 29),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
    prv_text(ctx, GRect(2, 115, size.w - 4, 27), app->target.number, GColorWhite);
    const char *msg = !app->enabled ? pbl_i18n_get("Enable Hands-free Calls in Debugging", app)
                      : app->ready  ? pbl_i18n_get("Call", app)
                      : app->timer  ? pbl_i18n_get("Connecting...", app)
                                    : pbl_i18n_get("No connection", app);
    GRect footer = prv_confirm_button(size);
    if (app->ready) {
      graphics_context_set_fill_color(ctx, GColorIslamicGreen);
      graphics_fill_round_rect_by_value(ctx, footer, 7, GCornersAll);
      footer.origin.y += 5;
    } else {
      footer = GRect(4, 146, size.w - 8, size.h - 146);
    }
    graphics_draw_text(
        ctx, msg,
        fonts_get_system_font(app->ready ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
        footer, GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
    return;
  }
  prv_text(ctx, GRect(0, 2, size.w, 30),
           app->target.number[0] ? app->target.number : pbl_i18n_get("Dialpad", app), GColorWhite);
  for (int i = 0; i < KeyCount; ++i) {
    GRect cell = grect_inset(prv_cell(size, i), GEdgeInsets(1));
    bool selected = i == app->key;
    graphics_context_set_fill_color(ctx, selected ? GColorVividCerulean : GColorDarkGray);
    graphics_fill_round_rect_by_value(ctx, cell, 5, GCornersAll);
    char label[] = {i == KeyReview ? 0 : s_keys[i], 0};
    const bool digit = label[0] >= '0' && label[0] <= '9';
    cell.origin.y += (cell.size.h - (digit ? 26 : 30)) / 2;
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(
        ctx, i == KeyReview ? pbl_i18n_get("Review", app) : label,
        fonts_get_system_font(digit ? FONT_KEY_LECO_20_BOLD_NUMBERS : FONT_KEY_GOTHIC_24_BOLD),
        cell, GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
  }
}

#ifdef CONFIG_TOUCH
static int prv_hit(CallApp *app, const TouchEvent *event) {
  GPoint point = GPoint(event->x, event->y);
  if (app->confirm) {
    GRect call = prv_confirm_button(app->editor.layer.bounds.size);
    return app->ready && grect_contains_point(&call, &point) ? KeyReview : -1;
  }
  for (int i = 0; i < KeyCount; i++) {
    GRect rect = prv_cell(app->editor.layer.bounds.size, i);
    if (grect_contains_point(&rect, &point)) {
      return i;
    }
  }
  return -1;
}

static void prv_touch(const TouchEvent *event, void *context) {
  CallApp *app = context;
  if (event->type == TouchEvent_Touchdown) {
    app->pressed = event->non_navigational ? -1 : prv_hit(app, event);
  } else if (event->type == TouchEvent_Liftoff) {
    int key = app->pressed;
    app->pressed = -1;
    if (key >= 0 && key == prv_hit(app, event)) {
      app->key = key;
      prv_activate(app, key);
    }
  }
}
#endif

static void prv_appear(Window *window) {
  CallApp *app = window_get_user_data(window);
#ifdef CONFIG_TOUCH
  app->pressed = -1;
  touch_service_subscribe(prv_touch, app);
#endif
  if (!app->manual && !app->confirm) {
    prv_review(app);
  }
}

static void prv_unload(Window *window) {
  prv_stop(window_get_user_data(window));
#ifdef CONFIG_TOUCH
  touch_service_unsubscribe();
#endif
}

static bool prv_has_next(const CallFavorites *list) {
  return list->backwards ? list->cursor != 0 : list->more;
}

static uint16_t prv_rows(MenuLayer *menu, uint16_t section, void *context) {
  CallApp *app = context;
  CallFavorites *list = &app->favorites;
  const bool previous = list->backwards ? list->more : list->cursor != 0;
  return list->count + previous + prv_has_next(list) + 1;
}

static void prv_row(GContext *ctx, const Layer *layer, MenuIndex *index, void *context) {
  CallApp *app = context;
  const bool dialpad = index->row == prv_rows(nullptr, 0, app) - 1;
  CallFavorite *fav =
      index->row < app->favorites.count ? &app->favorites.items[index->row] : nullptr;
  if (!fav && !dialpad) {
    bool next = index->row == app->favorites.count && prv_has_next(&app->favorites);
    menu_cell_basic_draw(
        ctx, layer, next ? pbl_i18n_get("More favourites", app) : pbl_i18n_get("Previous", app),
        nullptr, nullptr);
    return;
  }

  GDrawCommandImage *icon = dialpad ? app->phone : app->heart;
  const GSize size = layer->bounds.size;
  if (icon) {
    gdraw_command_image_draw(ctx, icon, GPoint(6, (size.h - 25) / 2));
  }
  const char *title = fav ? (fav->name[0] ? fav->name : fav->number) : pbl_i18n_get("Dialpad", app);
  const bool subtitle = fav && fav->name[0];
  graphics_context_set_text_color(
      ctx, menu_cell_layer_is_highlighted(layer) ? GColorWhite : system_theme_get_fg_color());
  graphics_draw_text(ctx, title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(37, subtitle ? -4 : (size.h - 30) / 2, size.w - 40, 30),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
  if (subtitle) {
    graphics_draw_text(ctx, fav->number, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                       GRect(37, 22, size.w - 40, 24), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentLeft, nullptr);
  }
}

static void prv_pick(MenuLayer *menu, MenuIndex *index, void *context) {
  CallApp *app = context;
  CallFavorites *list = &app->favorites;
  app->manual = index->row == prv_rows(nullptr, 0, app) - 1;
  if (!app->manual && index->row >= list->count) {
    const bool next = index->row == list->count && prv_has_next(list);
    uint32_t cursor = list->items[next ? list->count - 1 : 0].rank;
    *list = (CallFavorites){.backwards = !next, .cursor = cursor};
    prv_load(list);
    if (!list->count) {
      // The phone may have replaced the list while the menu was open.
      *list = (CallFavorites){};
      prv_load(list);
    }
    menu_layer_reload_data(menu);
    menu_layer_set_selected_index(menu, MenuIndex(0, 0), MenuRowAlignTop, false);
    return;
  }
  app->target = app->manual ? (CallFavorite){} : app->favorites.items[index->row];
  app->key = 0;
  app_window_stack_push(&app->editor, true);
}

static GDrawCommandImage *prv_icon(uint32_t id) {
  GDrawCommandImage *raw = gdraw_command_image_create_with_resource_system(SYSTEM_APP, id);
  GDrawCommandImage *icon = raw ? gdraw_command_image_clone(raw) : nullptr;
  gdraw_command_image_destroy(raw);
  return icon;
}

static void prv_main(void) {
  CallApp *app = app_zalloc_check(sizeof(*app));
  app_state_set_user_data(app);
  prv_load(&app->favorites);
  app->heart = prv_icon(RESOURCE_ID_HEART_TINY);
  app->phone = prv_icon(RESOURCE_ID_DURING_PHONE_CALL_TINY);
  app->outgoing = prv_icon(RESOURCE_ID_OUTGOING_CALL_LARGE);
  window_init(&app->home, WINDOW_NAME("Call"));
  window_init(&app->editor, WINDOW_NAME("Dialpad"));
  window_set_user_data(&app->editor, app);
  window_set_background_color(&app->editor, GColorBlack);
  window_set_click_config_provider(&app->editor, prv_clicks);
  window_set_window_handlers(&app->editor,
                             &(WindowHandlers){.appear = prv_appear, .unload = prv_unload});
#ifdef CONFIG_TOUCH
  window_set_touch_bridge_disabled(&app->editor, true);
#endif
  layer_set_update_proc(&app->editor.layer, prv_draw);
  status_bar_layer_init(&app->status);
  status_bar_layer_set_colors_follow_theme(&app->status, true);
  status_bar_layer_set_title(&app->status, pbl_i18n_get("Call", app), false, false);
  layer_add_child(&app->home.layer, status_bar_layer_get_layer(&app->status));
  GRect frame = grect_inset(app->home.layer.bounds, GEdgeInsets(STATUS_BAR_LAYER_HEIGHT, 0, 0, 0));
  menu_layer_init(&app->menu, &frame);
  menu_layer_set_callbacks(&app->menu, app,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_rows,
                             .draw_row = prv_row,
                             .select_click = prv_pick
                           });
  menu_layer_set_highlight_colors(&app->menu, GColorVividCerulean, GColorWhite);
  menu_layer_set_click_config_onto_window(&app->menu, &app->home);
  menu_layer_set_scroll_wrap_around(&app->menu, true);
  layer_add_child(&app->home.layer, menu_layer_get_layer(&app->menu));
  app_window_stack_push(&app->home, true);
  app_event_loop();
  prv_stop(app);
  menu_layer_deinit(&app->menu);
  gdraw_command_image_destroy(app->heart);
  gdraw_command_image_destroy(app->phone);
  gdraw_command_image_destroy(app->outgoing);
  status_bar_layer_deinit(&app->status);
  pbl_i18n_free_all(app);
  app_free(app);
}

const PebbleProcessMd *call_app_get_info(void) {
  static const PebbleProcessMdSystem info = {
    .common =
        {.main_func = prv_main,
         .uuid =
             {0x82, 0xb1, 0xc9, 0x7e, 0xfa, 0xaa, 0x45, 0xbf, 0xab, 0xf6, 0x1f, 0x52, 0xd5, 0xdb,
              0x90, 0x08}},
    .name = pbl_i18n_noop("Call"),
    .icon_resource_id = RESOURCE_ID_DURING_PHONE_CALL_TINY,
  };
  return (const PebbleProcessMd *)&info;
}
#endif
