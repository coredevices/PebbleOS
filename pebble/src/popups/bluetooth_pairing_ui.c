/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/pairing_confirm.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/ui/action_bar_layer.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/action_bar_layer_private.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/popups/bluetooth_pairing_ui.h>
#include <pebble/services/light.h>
#include <pebble/ui/kino/layer.h>
#include <pebble/ui/kino/reel.h>
#include <pebble/ui/modals/modal_manager.h>
#include <pebble/ui/system_icons.h>
#include <pebble/ui/ui.h>
#include <resource/resource_ids.auto.h>

#ifdef CONFIG_SHELL
#include <pbl/shell/shell.h>
#endif

#define CODE_BUF_SIZE    16
#define MAX_PAIR_STR_LEN 16

typedef enum {
  BTPairingUIStateAwaitingUserConfirmation, // It's possible to go from here straight to Failed
  BTPairingUIStateAwaitingResult,
  BTPairingUIStateSuccess,
  BTPairingUIStateFailed,
} BTPairingUIState;

typedef struct BTPairingUIData {
  Window window;
  KinoLayer kino_layer;
  KinoReel *reel;
  GBitmap *approve_bitmap;
  GBitmap *decline_bitmap;
  ActionBarLayer action_bar_layer;
  Layer info_text_mask_layer;
  PropertyAnimation *info_text_out_animation;
  PropertyAnimation *info_text_in_animation;
  // The info text layers store show the text that prompts the user to pair
  TextLayer info_text_layer;
  char info_text_layer_buffer[MAX_PAIR_STR_LEN];
#ifndef CONFIG_SERVICE_LANGUAGE_PACK
  GRect pair_text_area;
  GRect above_pair_text_area;
  TextLayer info_text_layer2;
  char info_text_layer2_buffer[MAX_PAIR_STR_LEN];
  int num_strings_shown;
  int translated_str_idx;
#endif
  TextLayer device_name_text_layer;
  char device_name_layer_buffer[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  TextLayer code_text_layer;
  char code_text_layer_buffer[CODE_BUF_SIZE];
  struct pbl_delayed_work timeout_timer;
  struct pbl_delayed_work pop_timer;
  BTPairingUIState ui_state;
  uint16_t conn_handle;

} BTPairingUIData;

//! This pointer and the data it points to should only be accessed from Main
static BTPairingUIData *s_data_ptr = nullptr;

static void prv_handle_pairing_complete(bool success);

#ifndef CONFIG_SERVICE_LANGUAGE_PACK // Animate through a few hard-coded translations of "Pair?"

static void prv_animate_info_text(BTPairingUIData *data);

static void prv_info_text_animation_stopped(Animation *anim, bool finished, void *context) {
  if (!s_data_ptr) {
    return;
  }

  // Reset the text box positions
  layer_set_frame(&s_data_ptr->info_text_layer.layer, &s_data_ptr->pair_text_area);
  layer_set_frame(&s_data_ptr->info_text_layer2.layer, &s_data_ptr->above_pair_text_area);

  if (s_data_ptr->ui_state == BTPairingUIStateAwaitingUserConfirmation) {
    // Reschedule animations
    prv_animate_info_text(s_data_ptr);
  }
}

static void prv_cleanup_prf_animations(BTPairingUIData *data) {
  animation_unschedule(property_animation_get_animation(data->info_text_in_animation));
  animation_unschedule(property_animation_get_animation(data->info_text_out_animation));
  layer_set_hidden(&data->info_text_layer2.layer, true);
}

typedef struct {
  const char *string;
  const char *font_key;
} Translation;

static void prv_update_text_layer_with_translation(TextLayer *text_layer,
                                                   const Translation *translation) {
  text_layer_set_text(text_layer, translation->string);
  text_layer_set_font(text_layer, fonts_get_system_font(translation->font_key));
}

static void prv_update_prf_info_text_layers_text(BTPairingUIData *data) {
#if PBL_DISPLAY_HEIGHT >= 200
  const char *font_key_default = FONT_KEY_GOTHIC_28_BOLD;
  const char *font_key_japanese = FONT_KEY_MINCHO_24_PAIR;
#else
  const char *font_key_default = FONT_KEY_GOTHIC_24_BOLD;
  const char *font_key_japanese = FONT_KEY_MINCHO_20_PAIR;
#endif
  const Translation english_translation = {"Pair?", font_key_default};
  const Translation translations[] = {
    {"Koppeln?", font_key_default},    // German
    {"Jumeler?", font_key_default},    // French
    {"¿Enlazar?", font_key_default},   // Spanish
    {"Associare?", font_key_default},  // Italian
    {"Emparelhar?", font_key_default}, // Portuguese
    {"ペアリング", font_key_japanese}, // Japanese
    {"配对", font_key_default},        // Chinese (traditional?)
    {"配對", font_key_default}         // Chinese (simplified?)
  };

  // The strings should be displayed in the following pattern:
  // english, translated, translated, english, translated, translated, ...
  if (data->num_strings_shown % 3 == 0) {
    prv_update_text_layer_with_translation(&data->info_text_layer, &english_translation);
  } else {
    prv_update_text_layer_with_translation(&data->info_text_layer,
                                           &translations[data->translated_str_idx]);
    data->translated_str_idx = (data->translated_str_idx + 1) % PBL_ARRAY_SIZE(translations);
  }

  if ((data->num_strings_shown + 1) % 3 == 0) {
    prv_update_text_layer_with_translation(&data->info_text_layer2, &english_translation);
  } else {
    prv_update_text_layer_with_translation(&data->info_text_layer2,
                                           &translations[data->translated_str_idx]);
  }

  data->num_strings_shown++;
}

static void prv_animate_info_text(BTPairingUIData *data) {
  prv_update_prf_info_text_layers_text(data);

  animation_schedule(property_animation_get_animation(data->info_text_in_animation));
  animation_schedule(property_animation_get_animation(data->info_text_out_animation));
}

static void prv_add_prf_layers(GRect pair_text_area, BTPairingUIData *data) {
  GRect below_pair_text = GRect(0, 38, pair_text_area.size.w, 30);
  GRect above_pair_text = GRect(0, -34, pair_text_area.size.w, 30);

  data->pair_text_area = pair_text_area;
  data->above_pair_text_area = above_pair_text;

  TextLayer *info_text_layer2 = &data->info_text_layer2;
  text_layer_init_with_parameters(info_text_layer2, &above_pair_text, data->info_text_layer2_buffer,
                                  fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD), GColorBlack,
                                  GColorClear, GTextAlignmentCenter,
                                  GTextOverflowModeTrailingEllipsis);
  layer_add_child(&data->info_text_mask_layer, &info_text_layer2->layer);

  // The order in which the languages are shown (see prv_update_prf_info_text_layers_text()) means
  // that in order to see each translated language twice we must show 15 total strings.
  // The Bluetooth SPP popup will timeout in 30 seconds so each animation + delay = 30/15 = 2s
  const int animation_duration_ms = 300;
  const int animation_delay_ms = 1700;

  // This is the text that is currently not visible and animates into view
  data->info_text_in_animation = property_animation_create_layer_frame(
      &data->info_text_layer2.layer, &above_pair_text, &pair_text_area);
  PBL_ASSERTN(data->info_text_in_animation);
  Animation *animation = property_animation_get_animation(data->info_text_in_animation);
  animation_set_auto_destroy(animation, false);
  animation_set_duration(animation, animation_duration_ms);
  animation_set_delay(animation, animation_delay_ms);

  // This is the text that is currently visible and animates out of view
  data->info_text_out_animation = property_animation_create_layer_frame(
      &data->info_text_layer.layer, &pair_text_area, &below_pair_text);
  PBL_ASSERTN(data->info_text_out_animation);
  animation = property_animation_get_animation(data->info_text_out_animation);
  animation_set_auto_destroy(animation, false);
  animation_set_duration(animation, animation_duration_ms);
  animation_set_delay(animation, animation_delay_ms);

  // We only need a stop handler for one of the animations as they should finish at the same time
  AnimationHandlers handlers = {
    .stopped = prv_info_text_animation_stopped,
  };
  animation_set_handlers(animation, handlers, nullptr);
}

static void prv_initialize_info_text(BTPairingUIData *data) {
  prv_animate_info_text(data);
}

static void prv_deinitialize_info_text(BTPairingUIData *data) {
}

#else // Use the i18n text for "Pair?"

static void prv_cleanup_prf_animations(BTPairingUIData *data) {
}

static void prv_add_prf_layers(GRect pair_text_area, BTPairingUIData *data) {
}

static void prv_initialize_info_text(BTPairingUIData *data) {
  strncpy(data->info_text_layer_buffer, (char *)pbl_i18n_get("Pair?", data), MAX_PAIR_STR_LEN);
}
static void prv_deinitialize_info_text(BTPairingUIData *data) {
  pbl_i18n_free_all(data);
}

#endif

static uint32_t prv_resource_id_for_state(BTPairingUIState state) {
  switch (state) {
    case BTPairingUIStateAwaitingUserConfirmation:
      return RESOURCE_ID_BT_PAIR_CONFIRMATION;
    case BTPairingUIStateAwaitingResult:
      return RESOURCE_ID_BT_PAIR_APPROVE_ON_PHONE;
    case BTPairingUIStateSuccess:
      return RESOURCE_ID_BT_PAIR_SUCCESS;
    case BTPairingUIStateFailed:
      return RESOURCE_ID_BT_PAIR_FAILURE;
    default:
      pbl_panic();
  }
}

static void prv_adjust_background_frame_for_state(BTPairingUIData *data) {
  GAlign alignment;
  const int16_t width_of_sidebar = data->action_bar_layer.layer.frame.size.w;
  const int16_t window_width = data->window.layer.bounds.size.w;
  [[maybe_unused]] const int16_t config_width = window_width - width_of_sidebar + 10;
  int16_t x_offset, y_offset, width;

  switch (data->ui_state) {
    case BTPairingUIStateAwaitingUserConfirmation:
#if PBL_DISPLAY_HEIGHT >= 200
      // On large round displays center the icon on the full window width
      alignment = PBL_IF_RECT_ELSE(GAlignTopLeft, GAlignTop);
      x_offset = PBL_IF_RECT_ELSE(action_bar_layer_get_content_origin_x() + 39, 0);
      y_offset = 85;
      width = PBL_IF_RECT_ELSE(config_width, window_width);
#else
      alignment = GAlignTopLeft;
      x_offset = PBL_IF_RECT_ELSE(action_bar_layer_get_content_origin_x() + 10, 31);
      y_offset = PBL_IF_RECT_ELSE(44, 46);
      width = config_width;
#endif
      break;
    case BTPairingUIStateAwaitingResult:
#if PBL_DISPLAY_HEIGHT >= 200
      alignment = PBL_IF_RECT_ELSE(GAlignLeft, GAlignTop);
      x_offset = PBL_IF_RECT_ELSE(76, 0);
      y_offset = PBL_IF_RECT_ELSE(30, 69);
#else
      alignment = GAlignLeft;
      x_offset = PBL_IF_RECT_ELSE(49, 67);
      y_offset = PBL_IF_RECT_ELSE(22, 25);
#endif
      width = window_width;
      break;
    case BTPairingUIStateFailed:
    case BTPairingUIStateSuccess:
      alignment = GAlignTop;
#if PBL_DISPLAY_HEIGHT >= 200
      x_offset = 0;
      y_offset = PBL_IF_RECT_ELSE(59, 80);
#else
      x_offset = 2;
      y_offset = PBL_IF_RECT_ELSE(30, 36);
#endif
      width = window_width;
      break;
    default:
      pbl_panic();
  }

  GRect kino_area;
  kino_area = GRect(x_offset, y_offset, width, data->window.layer.bounds.size.h);
  kino_layer_set_alignment(&data->kino_layer, alignment);
  layer_set_frame(&data->kino_layer.layer, &kino_area);

  kino_layer_set_reel_with_resource(&data->kino_layer, prv_resource_id_for_state(data->ui_state));
}

static void prv_send_response(bool is_confirmed) {
  if (!s_data_ptr) {
    return;
  }

  pbl_bt_pairing_confirm(s_data_ptr->conn_handle, is_confirmed);
}

static bool prv_has_device_name(BTPairingUIData *data) {
  return (strlen(data->device_name_layer_buffer) != 0);
}

static bool prv_has_confirmation_token(BTPairingUIData *data) {
  return (strlen(data->code_text_layer_buffer) != 0);
}

static void prv_exit_awaiting_user_confirmation(BTPairingUIData *data) {
  // Remove UI components that are not needed any more after the user input confirmation screen:
  prv_cleanup_prf_animations(data);
  layer_set_hidden(&data->info_text_layer.layer, true);

  if (prv_has_device_name(data)) {
    layer_remove_from_parent(&data->device_name_text_layer.layer);
  }
  if (prv_has_confirmation_token(data)) {
    layer_remove_from_parent(&data->code_text_layer.layer);
  }

  // Disable all buttons in this screen:
  action_bar_layer_remove_from_window(&data->action_bar_layer);
  action_bar_layer_set_click_config_provider(&data->action_bar_layer, nullptr);
}

static void prv_confirm_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  Window *window = (Window *)ctx;
  BTPairingUIData *data = window_get_user_data(window);
  PBL_ASSERTN(data->ui_state == BTPairingUIStateAwaitingUserConfirmation);
  prv_exit_awaiting_user_confirmation(data);
  data->ui_state = BTPairingUIStateAwaitingResult;
  prv_send_response(true /* is_confirmed */);
  prv_adjust_background_frame_for_state(data);
}

static void prv_decline_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  Window *window = (Window *)ctx;
  BTPairingUIData *data = window_get_user_data(window);
  PBL_ASSERTN(data->ui_state == BTPairingUIStateAwaitingUserConfirmation);
  prv_send_response(false /* is_confirmed */);
  // Not updating ui_state, the handler is capable of dealing with transitioning from
  // BTPairingUIStateAwaitingUserConfirmation directly to BTPairingUIStateFailed
  prv_handle_pairing_complete(false /* success */);
}

static void prv_user_confirmation_click_config_provider(void *unused) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_confirm_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_decline_click_handler);
}

static void prv_window_load(Window *window) {
  BTPairingUIData *data = window_get_user_data(window);
  window_set_background_color(&data->window, PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite));

  const int32_t width_of_action_bar_with_padding = ACTION_BAR_WIDTH + PBL_IF_RECT_ELSE(2, -4);
  const int32_t width = window->layer.bounds.size.w - width_of_action_bar_with_padding;
#if PBL_DISPLAY_HEIGHT >= 200
  // On large round displays center the text layers on the full window width
  const int32_t x_offset = PBL_IF_RECT_ELSE(action_bar_layer_get_content_origin_x(),
                                            (window->layer.bounds.size.w - width) / 2);
  const int32_t info_text_y_offset = 36;
#else
  const int32_t x_offset = PBL_IF_RECT_ELSE(action_bar_layer_get_content_origin_x(), 22);
  const int32_t info_text_y_offset = PBL_IF_RECT_ELSE(10, 12);
#endif

  KinoLayer *kino_layer = &data->kino_layer;
  kino_layer_init(kino_layer, &window->layer.bounds);
  layer_add_child(&window->layer, &kino_layer->layer);

#if PBL_DISPLAY_HEIGHT >= 200
  GRect pair_text_area = GRect(0, -2, width, 44);
#else
  GRect pair_text_area = GRect(0, -2, width, 30);
#endif

#if PBL_DISPLAY_HEIGHT >= 200
  layer_set_frame(&data->info_text_mask_layer, &GRect(x_offset, info_text_y_offset, width, 30));
#else
  layer_set_frame(&data->info_text_mask_layer, &GRect(x_offset, info_text_y_offset, width, 26));
#endif
  layer_set_clips(&data->info_text_mask_layer, true);
  layer_add_child(&window->layer, &data->info_text_mask_layer);

  TextLayer *info_text_layer = &data->info_text_layer;
  text_layer_init_with_parameters(info_text_layer, &pair_text_area, data->info_text_layer_buffer,
#if PBL_DISPLAY_HEIGHT >= 200
                                  fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
#else
                                  fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
#endif
                                  GColorBlack, GColorClear, GTextAlignmentCenter,
                                  GTextOverflowModeTrailingEllipsis);
  layer_add_child(&data->info_text_mask_layer, &info_text_layer->layer);

  ActionBarLayer *action_bar_layer = &data->action_bar_layer;
  action_bar_layer_init(action_bar_layer);
  action_bar_layer_add_to_window(action_bar_layer, window);
  data->approve_bitmap = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_CHECK);
  data->decline_bitmap = gbitmap_create_with_resource(RESOURCE_ID_ACTION_BAR_ICON_X);
  action_bar_layer_set_click_config_provider(action_bar_layer,
                                             prv_user_confirmation_click_config_provider);
  action_bar_layer_set_icon(action_bar_layer, BUTTON_ID_UP, data->approve_bitmap);
  action_bar_layer_set_icon(action_bar_layer, BUTTON_ID_DOWN, data->decline_bitmap);
  action_bar_layer_set_context(action_bar_layer, data);

  prv_add_prf_layers(pair_text_area, data);

#if PBL_DISPLAY_HEIGHT >= 200
  const int16_t y_offset = 55;
#else
  const int16_t y_offset = PBL_IF_RECT_ELSE(0, 2);
#endif
  // Device name:
  if (prv_has_device_name(data)) {
#if PBL_DISPLAY_HEIGHT >= 200
    const int32_t device_name_width = width;
#else
    const int32_t device_name_width = PBL_IF_RECT_ELSE(width, width - x_offset);
#endif
    TextLayer *device_name_layer = &data->device_name_text_layer;
    text_layer_init_with_parameters(
        device_name_layer, &GRect(x_offset, 122 + y_offset, device_name_width, 30),
        data->device_name_layer_buffer, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD), GColorBlack,
        GColorClear, GTextAlignmentCenter, GTextOverflowModeTrailingEllipsis);
    layer_add_child(&window->layer, &device_name_layer->layer);
  }
  // Confirmation token:
  if (prv_has_confirmation_token(data)) {
    TextLayer *code_text_layer = &data->code_text_layer;
    text_layer_init_with_parameters(
        code_text_layer, &GRect(x_offset, 148 + y_offset, width, 30), data->code_text_layer_buffer,
        fonts_get_system_font(FONT_KEY_GOTHIC_14), GColorBlack, GColorClear, GTextAlignmentCenter,
        GTextOverflowModeTrailingEllipsis);
    layer_add_child(&window->layer, &code_text_layer->layer);
  }

  prv_adjust_background_frame_for_state(data);

  prv_initialize_info_text(data);
}

static void prv_window_unload(Window *window) {
  BTPairingUIData *data = window_get_user_data(window);
  if (data) {
    kino_layer_deinit(&data->kino_layer);
    text_layer_deinit(&data->info_text_layer);
    text_layer_deinit(&data->device_name_text_layer);
    text_layer_deinit(&data->code_text_layer);
    gbitmap_destroy(data->approve_bitmap);
    gbitmap_destroy(data->decline_bitmap);
    action_bar_layer_deinit(&data->action_bar_layer);
    // Their functions never touch data. Waiting here could stall a function on the event queue
    // this thread drains.
    pbl_delayed_work_cancel(&data->timeout_timer);
    pbl_delayed_work_cancel(&data->pop_timer);
    if (data->ui_state == BTPairingUIStateAwaitingUserConfirmation) {
      prv_send_response(false /* is_confirmed */);
    }
    prv_deinitialize_info_text(data);
    property_animation_destroy(data->info_text_in_animation);
    property_animation_destroy(data->info_text_out_animation);
    pbl_free(data);
  }

  s_data_ptr = nullptr;
}

static void prv_show_failure_main_cb(void *unused) {
  prv_handle_pairing_complete(false /* success */);
}

static void prv_pairing_timeout_timer_callback(struct pbl_work *work) {
  PBL_LOG_WRN("SSP timeout fired!");
  launcher_task_add_callback(prv_show_failure_main_cb, nullptr);
}

static void prv_pop_window(void) {
  if (s_data_ptr) {
    window_stack_remove(&s_data_ptr->window, true /* animated */);
  }
}

static void prv_pop_window_main_cb(void *unused) {
  prv_pop_window();
}

static void prv_pop_window_timer_callback(struct pbl_work *work) {
  launcher_task_add_callback(prv_pop_window_main_cb, nullptr);
}

static void prv_push_pairing_window(void) {
  BTPairingUIData *data = s_data_ptr;
  Window *window = &data->window;
  window_init(window, WINDOW_NAME("Bluetooth SSP"));
  window_set_window_handlers(window, &(WindowHandlers){
                                       .load = prv_window_load,
                                       .unload = prv_window_unload,
                                     });
  window_set_user_data(window, data);
  window_set_overrides_back_button(window, true);

  modal_window_push(window, ModalPriorityCritical, true /* animated */);

  vibes_double_pulse();
  light_enable_interaction();

  // This timeout is 0.5s longer than the BT Spec's timeout, to decrease the chances of getting
  // a success confirmation right at the max allowed time of 30 secs:
  const uint32_t timeout_ms = (30 * 1000) + 500;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &data->timeout_timer, PBL_MSEC(timeout_ms));
}

static void prv_pop_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  prv_pop_window();
}

static void prv_success_or_failure_click_config_provider(void *unused) {
  window_single_click_subscribe(BUTTON_ID_BACK, prv_pop_click_handler);
  window_single_click_subscribe(BUTTON_ID_UP, prv_pop_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_pop_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_pop_click_handler);
}

static void prv_create_new_pairing_data(void) {
  // If we already have a window up, remove that before we push another
  if (s_data_ptr) {
    window_stack_remove(&s_data_ptr->window, true /* animated */);
  }

  BTPairingUIData *data = pbl_malloc_check(sizeof(BTPairingUIData));
  *data = (BTPairingUIData){};
  data->ui_state = BTPairingUIStateAwaitingUserConfirmation;
  pbl_delayed_work_init(&data->timeout_timer, prv_pairing_timeout_timer_callback);
  pbl_delayed_work_init(&data->pop_timer, prv_pop_window_timer_callback);
  s_data_ptr = data;
}

static void prv_handle_confirmation_request(uint16_t conn_handle,
                                            PebbleBluetoothPairingConfirmationInfo *info) {
  prv_create_new_pairing_data();

  s_data_ptr->conn_handle = conn_handle;

  strncpy(s_data_ptr->device_name_layer_buffer, info->device_name ?: "",
          sizeof(s_data_ptr->device_name_layer_buffer));
  strncpy(s_data_ptr->code_text_layer_buffer, info->confirmation_token ?: "",
          sizeof(s_data_ptr->code_text_layer_buffer));

  prv_push_pairing_window();
}

static void prv_handle_pairing_complete(bool success) {
  if (!s_data_ptr) {
    PBL_LOG_WRN("Dialog was not present, but got complete (%u) event", success);
    return;
  }

  BTPairingUIData *data = s_data_ptr;
  if (data->ui_state == BTPairingUIStateAwaitingUserConfirmation) {
    prv_exit_awaiting_user_confirmation(data);
  } else if (data->ui_state != BTPairingUIStateAwaitingResult) {
    PBL_LOG_WRN("Got completion (%u) but not right state", success);
    return;
  }

  PBL_LOG_DBG("Got Completion! %u", success);
  data->ui_state = success ? BTPairingUIStateSuccess : BTPairingUIStateFailed;
  prv_adjust_background_frame_for_state(data);

  if (pbl_work_is_running(&data->timeout_timer.work)) {
    // Timer was already executing...
    if (success) {
      PBL_LOG_WRN("Timeout cb executing while received successful completion event");
    }
  }
  pbl_delayed_work_cancel(&data->timeout_timer);

  // On failure, leave the message on screen for 60 seconds, on success, only for 5 seconds:
  const uint32_t timeout_ms = (success ? 5 : 60) * 1000;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &data->pop_timer, PBL_MSEC(timeout_ms));

  window_set_click_config_provider(&data->window, prv_success_or_failure_click_config_provider);

  vibes_short_pulse();
  light_enable_interaction();
}

void bluetooth_pairing_ui_handle_event(PebbleBluetoothPairEvent *event) {
  PBL_ASSERT_TASK(PebbleTask_Main);
  switch (event->type) {
    case PebbleBluetoothPairEventTypePairingUserConfirmation:
      prv_handle_confirmation_request(event->conn_handle, event->confirmation_info);
      break;

    case PebbleBluetoothPairEventTypePairingComplete:
      if (s_data_ptr && s_data_ptr->conn_handle == event->conn_handle) {
        prv_handle_pairing_complete(event->success);
      } else {
        PBL_LOG_ERR("Pairing of connection %u completed, not the one shown", event->conn_handle);
      }
      break;

    default:
      pbl_panic();
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// BT Driver callback implementations:

static void prv_put_pairing_event(const PebbleBluetoothPairEvent *pair_event) {
  PebbleEvent event = {
    .type = PEBBLE_BT_PAIRING_EVENT,
    .bluetooth.pair = *pair_event,
  };
  event_put(&event);
}

static void prv_copy_string_and_move_cursor(const char *in_str, char **out_str, uint8_t **cursor) {
  if (!in_str) {
    return;
  }
  size_t str_size_bytes = strlen(in_str) + 1;
  strncpy((char *)*cursor, in_str, str_size_bytes);
  *out_str = (char *)*cursor;
  *cursor += str_size_bytes;
}

static void prv_handle_request(uint16_t conn_handle, const char *device_name,
                               const char *confirmation_token) {
  // events.c clean-up (see event_deinit) can only clean up one associated heap allocation,
  // so put everything in a single buffer:
  size_t device_name_len = device_name ? (strlen(device_name) + 1) : 0;
  size_t token_len = confirmation_token ? (strlen(confirmation_token) + 1) : 0;
  size_t info_len = (sizeof(PebbleBluetoothPairingConfirmationInfo) + device_name_len + token_len);
  uint8_t *cursor = (uint8_t *)pbl_zalloc_check(info_len);

  PebbleBluetoothPairingConfirmationInfo *confirmation_info =
      (PebbleBluetoothPairingConfirmationInfo *)cursor;
  cursor += sizeof(PebbleBluetoothPairingConfirmationInfo);

  char *device_name_copy = nullptr;
  prv_copy_string_and_move_cursor(device_name, &device_name_copy, &cursor);

  char *confirmation_token_copy = nullptr;
  prv_copy_string_and_move_cursor(confirmation_token, &confirmation_token_copy, &cursor);

  *confirmation_info = (PebbleBluetoothPairingConfirmationInfo){
    .device_name = device_name_copy,
    .confirmation_token = confirmation_token_copy,
  };
  PebbleBluetoothPairEvent pair_event = {
    .type = PebbleBluetoothPairEventTypePairingUserConfirmation,
    .conn_handle = conn_handle,
    .confirmation_info = confirmation_info,
  };
  prv_put_pairing_event(&pair_event);
}

static void prv_handle_completed(uint16_t conn_handle, bool success) {
  PebbleBluetoothPairEvent pair_event = {
    .type = PebbleBluetoothPairEventTypePairingComplete,
    .conn_handle = conn_handle,
    .success = success,
  };
  prv_put_pairing_event(&pair_event);
}

PBL_BT_PAIRING_LISTENER_DEFINE(pairing_ui, .request = prv_handle_request,
                               .completed = prv_handle_completed);

#ifdef CONFIG_SHELL
typedef struct {
  struct pbl_sem done;
  bool shown;
  BTPairingUIState ui_state;
  char device_name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  char code[CODE_BUF_SIZE];
} PairingUIInfo;

static void prv_get_info_cb(void *ctx) {
  PairingUIInfo *info = ctx;
  if (s_data_ptr) {
    info->shown = true;
    info->ui_state = s_data_ptr->ui_state;
    strncpy(info->device_name, s_data_ptr->device_name_layer_buffer, sizeof(info->device_name));
    strncpy(info->code, s_data_ptr->code_text_layer_buffer, sizeof(info->code));
  }
  pbl_sem_give(&info->done);
}

static const char *const s_ui_state_names[] = {
  [BTPairingUIStateAwaitingUserConfirmation] = "confirm",
  [BTPairingUIStateAwaitingResult] = "waiting",
  [BTPairingUIStateSuccess] = "success",
  [BTPairingUIStateFailed] = "failed",
};

static int prv_cmd_pairing(const struct pbl_shell *sh, size_t argc, char **argv) {
  PairingUIInfo info = {};
  pbl_sem_init(&info.done, 0, 1);
  launcher_task_add_callback(prv_get_info_cb, &info);
  pbl_sem_take(&info.done, PBL_FOREVER);
  pbl_sem_deinit(&info.done);

  if (!info.shown) {
    pbl_shell_print(sh, "State: none");
    return 0;
  }

  pbl_shell_print(sh, "State: %s", s_ui_state_names[info.ui_state]);
  // The name and the code are only on screen until the user answers.
  if (info.ui_state == BTPairingUIStateAwaitingUserConfirmation) {
    pbl_shell_print(sh, "Device: %s", info.device_name);
    pbl_shell_print(sh, "Code: %s", info.code);
  }
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_pebble_bt, pairing, nullptr, "Show the pairing prompt", prv_cmd_pairing, 0,
                     0);
#endif
