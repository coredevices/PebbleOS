/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "phone_audio.h"

#ifdef PHONE_AUDIO_PICKER

#include <string.h>

#include <pbl/i18n/i18n.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/ui/action_bar_layer_private.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_pp.h>
#include <pebble/ui/modals/modal_manager.h>
#include <pebble/ui/option_menu_window.h>
#ifdef CONFIG_TOUCH
#include <pebble/graphics/ui/recognizer/touch_nav.h>
#include <pebble/services/touch/touch_nav_service.h>
#endif

typedef enum {
  RouteWatch,
  RoutePhone,
  RouteHeadset,
} Route;

// The call popup owns one controller on Main.
static struct {
  bool attached;
  bool watch;
  OptionMenu *menu;
  Route route;
  char headset[sizeof(((PhoneAudioRoutes *)0)->headset)];
#ifdef CONFIG_TOUCH
  Layer button;
  TouchNavWidgetNode node;
#endif
} s_audio;

static const char *prv_label(Route route) {
  switch (route) {
    case RouteWatch:
      return pbl_i18n_get("Watch", &s_audio);
    case RouteHeadset:
      return s_audio.headset;
    default:
      return pbl_i18n_get("Phone", &s_audio);
  }
}

// A watch without HFP can still control Android's earpiece and headset.
static int prv_first_route(void) {
  return s_audio.watch ? RouteWatch : RoutePhone;
}

static uint16_t prv_rows(OptionMenu *menu, void *context) {
  return (s_audio.headset[0] ? 3 : 2) - prv_first_route();
}

static uint16_t prv_height(OptionMenu *menu, uint16_t row, bool selected, void *context) {
  return option_menu_system_cell_height(menu, prv_label(row + prv_first_route()), selected);
}

static void prv_draw_row(OptionMenu *menu, GContext *ctx, const Layer *cell, const GRect *frame,
                         uint32_t row, bool selected, void *context) {
  option_menu_system_draw_row(menu, ctx, cell, frame, prv_label(row + prv_first_route()), selected,
                              context);
}

static void prv_unload(OptionMenu *menu, void *context) {
  if (s_audio.menu == menu) {
    s_audio.menu = nullptr;
  }
  option_menu_destroy(menu);
}

static void prv_select(OptionMenu *menu, int selection, void *context) {
  if (menu != s_audio.menu || !s_audio.attached) {
    return;
  }
  if (s_audio.watch != phone_call_has_audio_control()) {
    // The rows have shifted since the user highlighted this choice.
    phone_audio_update();
    return;
  }
  const Route route = selection + prv_first_route();
  if (route != RouteWatch) {
    const bool sent = pp_select_audio(route == RouteHeadset);
    if (!sent && route == RouteHeadset) {
      phone_audio_update();
      option_menu_set_choice(menu, s_audio.route - prv_first_route());
      return;
    }
  }
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  if (s_audio.watch) {
    bt_handsfree_set_audio(route == RouteWatch);
  }
#endif
  window_stack_remove(&menu->window, false);
}

void phone_audio_update(void) {
  if (!s_audio.attached) {
    return;
  }
  const PhoneAudioRoutes *routes = pp_audio_routes();
  const char *name = routes ? routes->headset : "";
  const bool watch = phone_call_has_audio_control();
  Route route = routes && routes->on_headset ? RouteHeadset : RoutePhone;
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  if (watch && bt_handsfree_has_audio()) {
    route = RouteWatch;
  }
#endif
  const bool changed = watch != s_audio.watch || strcmp(name, s_audio.headset) != 0;
  if (!changed && route == s_audio.route) {
    return;
  }
  s_audio.watch = watch;
  s_audio.route = route;
  strncpy(s_audio.headset, name, sizeof(s_audio.headset) - 1);
  if (s_audio.menu) {
    option_menu_set_choice(s_audio.menu, route - prv_first_route());
    if (changed) {
      option_menu_reload_data(s_audio.menu);
      menu_layer_set_selected_index(&s_audio.menu->menu_layer,
                                    MenuIndex(0, route - prv_first_route()), MenuRowAlignCenter,
                                    false);
    }
  }
#ifdef CONFIG_TOUCH
  layer_mark_dirty(&s_audio.button);
#endif
}

void phone_audio_open(ClickRecognizerRef recognizer, void *context) {
  if (!s_audio.attached || s_audio.menu) {
    return;
  }
  phone_audio_update();
  OptionMenu *menu = option_menu_create();
  if (!menu) {
    return;
  }
  s_audio.menu = menu;
  option_menu_set_title(menu, pbl_i18n_get("Call audio", &s_audio));
  option_menu_set_choice(menu, s_audio.route - prv_first_route());
  option_menu_set_colors_follow_theme(menu);
  option_menu_set_callbacks(menu,
                            &(OptionMenuCallbacks){
                              .get_num_rows = prv_rows,
                              .get_cell_height = prv_height,
                              .draw_row = prv_draw_row,
                              .select = prv_select,
                              .unload = prv_unload,
                            },
                            nullptr);
  modal_window_push(&menu->window, ModalPriorityPhone, false);
}

#ifdef CONFIG_TOUCH
static void prv_block(GContext *ctx, GRect rect, GColor color, int radius) {
  graphics_context_set_fill_color(ctx, color);
  graphics_fill_round_rect(ctx, &rect, radius, GCornersAll);
}
static void prv_route_icon(GContext *ctx, Route n, int x, int y, GColor fg, GColor bg) {
  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 3);
  if (n == RouteWatch) {
    prv_block(ctx, GRect(x - 6, y - 14, 12, 29), fg, 2);
    prv_block(ctx, GRect(x - 10, y - 10, 21, 21), fg, 4);
    prv_block(ctx, GRect(x - 7, y - 7, 15, 15), bg, 2);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(x, y - 4), GPoint(x, y));
    graphics_draw_line(ctx, GPoint(x, y), GPoint(x + 4, y + 2));
  } else if (n == RoutePhone) {
    prv_block(ctx, GRect(x - 8, y - 14, 17, 29), fg, 3);
    prv_block(ctx, GRect(x - 6, y - 11, 13, 20), bg, 1);
    prv_block(ctx, GRect(x - 2, y + 11, 5, 2), bg, 1);
  } else {
    graphics_draw_circle(ctx, GPoint(x, y - 1), 11);
    prv_block(ctx, GRect(x - 14, y, 29, 15), bg, 0);
    for (int sign = -1; sign <= 1; sign += 2) {
      prv_block(ctx, GRect(x + sign * 9 - 3, y - 2, 7, 13), fg, 3);
    }
  }
}

static void prv_button_draw(Layer *layer, GContext *ctx) {
  prv_block(ctx, layer->bounds, GColorWhite, 19);
  prv_route_icon(ctx, s_audio.route, 20, 19, GColorBlack, GColorWhite);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, prv_label(s_audio.route), fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(37, 6, 86, 26), GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter,
                     nullptr);
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_line(ctx, GPoint(128, 16), GPoint(133, 21));
  graphics_draw_line(ctx, GPoint(133, 21), GPoint(138, 16));
}

static void prv_tap(void *widget, GPoint point) {
  phone_audio_open(nullptr, nullptr);
}

static bool prv_no_pan(void *widget) {
  return false;
}

static const TouchNavWidgetOps s_button_ops = {.tap = prv_tap, .can_start = prv_no_pan};
#endif

bool phone_audio_available(void) {
  const PhoneAudioRoutes *routes = pp_audio_routes();
  return phone_call_has_audio_control() || (routes && routes->headset[0]);
}

bool phone_audio_attach(Window *window) {
  if (s_audio.attached || !phone_audio_available()) {
    return s_audio.attached;
  }
  s_audio.attached = true;
#ifdef CONFIG_TOUCH
  const GRect content = action_bar_layer_centered_content_bounds(window->layer.bounds);
  const int x = content.origin.x + (content.size.w - 147) / 2;
  const GRect frame = GRect(x, PBL_IF_RECT_ELSE(148, 151), 147, 38);
  layer_init(&s_audio.button, &frame);
  layer_set_update_proc(&s_audio.button, prv_button_draw);
  layer_add_child(&window->layer, &s_audio.button);
  TouchNavState *state = touch_nav_get_current_state();
  if (state) {
    touch_nav_registry_add(state, TouchNavWidgetType_Swap, &s_audio.node, &s_audio.button,
                           &s_button_ops, &s_audio);
  }
#endif
  phone_audio_update();
  return true;
}

void phone_audio_detach(void) {
  if (!s_audio.attached) {
    return;
  }
  s_audio.attached = false;
  if (s_audio.menu) {
    window_stack_remove(&s_audio.menu->window, false);
  }
#ifdef CONFIG_TOUCH
  TouchNavState *state = touch_nav_get_current_state();
  if (state) {
    touch_nav_registry_remove(state, TouchNavWidgetType_Swap, &s_audio.node);
  }
  layer_deinit(&s_audio.button);
#endif
  pbl_i18n_free_all(&s_audio);
  memset(&s_audio, 0, sizeof(s_audio));
}
#endif
