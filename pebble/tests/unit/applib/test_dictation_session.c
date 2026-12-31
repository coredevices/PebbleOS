/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/connection_service.h>
#include <pebble/applib/voice/dictation_session.h>
#include <pebble/applib/voice/loading_layer.h>
#include <pebble/applib/voice/transcription_dialog.h>
#include <pebble/graphics/animation/property_animation_private.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/voice/voice.h>
#include <pebble/syscalls.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/dialogs/bt_conn_dialog.h>
#include <pebble/ui/dialogs/private.h>
#include <pebble/ui/kino/layer.h>
#include <pebble/ui/kino/reel/transform.h>
#include <pebble/ui/kino/reel/unfold.h>
#include <stubs_logging.h>

struct pbl_wire_channel voice_chan;
static struct pbl_wire_subscriber *s_focus;
static struct pbl_wire_subscriber *s_voice;
static Window *s_mic;
static Dialog *s_dialog;
static bool s_connected;
static DictationSessionStatus s_expected_status;
static DictationSession *s_session;
static int s_starts;
static int s_cancels;
static int s_results;
static int s_light_resets;
static int s_light_enables;
static bool s_stop_in_callback;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert(subscriber->chan == &voice_chan || subscriber->chan == &app_did_focus_chan);
  struct pbl_wire_subscriber **slot = subscriber->chan == &voice_chan ? &s_voice : &s_focus;
  pbl_test_assert_ptr_eq(*slot, nullptr);
  *slot = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  struct pbl_wire_subscriber **slot = subscriber->chan == &voice_chan ? &s_voice : &s_focus;
  pbl_test_assert_ptr_eq(*slot, subscriber);
  *slot = nullptr;
}

PebbleTask pebble_task_get_current(void) {
  return PebbleTask_App;
}

bool sys_system_pp_has_capability(enum pbl_pp_capability capability) {
  return true;
}

bool connection_service_peek_pebble_app_connection(void) {
  return s_connected;
}

void sys_light_enable_respect_settings(bool enable) {
  if (enable) {
    s_light_enables++;
  }
}

void sys_light_reset_to_timed_mode(void) {
  s_light_resets++;
}

void sys_get_time_ms(time_t *seconds, uint16_t *ms) {
  *seconds = 1;
  *ms = 0;
}

VoiceSessionId sys_voice_start_dictation(VoiceEndpointSessionType type) {
  return ++s_starts;
}

void sys_voice_cancel_dictation(VoiceSessionId id) {
  s_cancels++;
}

void sys_voice_stop_dictation(VoiceSessionId id) {
  pbl_test_assert_eq(id, s_starts);
}

size_t sys_voice_get_transcription(char *buffer, size_t size) {
  if (buffer) {
    pbl_test_assert(size >= sizeof("hello"));
    memcpy(buffer, "hello", sizeof("hello"));
  }
  return strlen("hello");
}

uint32_t sys_voice_get_timestamp(void) {
  return 0;
}

static struct AppTimer {
  AppTimerCallback callback;
  void *context;
} s_timeout, s_delivery;

AppTimer *app_timer_register(uint32_t ms, AppTimerCallback callback, void *context) {
  AppTimer *timer = ms ? &s_timeout : &s_delivery;
  pbl_test_assert(!timer->callback);
  *timer = (AppTimer){callback, context};
  return timer;
}

void app_timer_cancel(AppTimer *timer) {
  if (timer) {
    timer->callback = nullptr;
  }
}

// Use the weak animation stubs for scheduling and property storage. Keep allocations
// local to each test because the stub scheduler does not auto-destroy animations.
static PropertyAnimationPrivate s_animations[32];
static size_t s_animation_count;
static Animation *s_animation;
static AnimationStoppedHandler s_stopped;
static void *s_animation_context;
static KinoLayer *s_icon;
static KinoLayerCallbacks s_icon_callbacks;
static void *s_icon_context;
static bool s_folding;

PropertyAnimation *property_animation_create(const PropertyAnimationImplementation *impl,
                                             void *subject, void *from, void *to) {
  pbl_test_assert(s_animation_count < sizeof(s_animations) / sizeof(s_animations[0]));
  PropertyAnimation *anim = (PropertyAnimation *)&s_animations[s_animation_count++];
  property_animation_init(anim, impl, subject, from, to);
  return anim;
}

Animation *animation_sequence_create(Animation *first, Animation *second, Animation *third, ...) {
  return first;
}

bool animation_set_handlers(Animation *anim, AnimationHandlers handlers, void *context) {
  s_animation = anim;
  s_stopped = handlers.stopped;
  s_animation_context = context;
  return true;
}

static void prv_finish_animation(void) {
  pbl_test_assert(s_stopped && animation_is_scheduled(s_animation));
  AnimationStoppedHandler stopped = s_stopped;
  s_stopped = nullptr;
  animation_unschedule(s_animation);
  stopped(s_animation, true, s_animation_context);
}

void loading_layer_shrink(LoadingLayer *layer, uint32_t delay, uint32_t duration,
                          AnimationStoppedHandler stopped, void *context) {
  stopped(nullptr, true, context);
}

void loading_layer_init(LoadingLayer *layer, const GRect *frame) {
}

void loading_layer_deinit(LoadingLayer *layer) {
}

void loading_layer_grow(LoadingLayer *layer, uint32_t duration, uint32_t delay) {
}

void loading_layer_pause(LoadingLayer *layer) {
}

void progress_layer_set_progress(ProgressLayer *layer, unsigned int percent) {
  layer->progress_percent = percent;
}

void progress_layer_set_foreground_color(ProgressLayer *layer, GColor color) {
}

void progress_layer_set_background_color(ProgressLayer *layer, GColor color) {
}

KinoReel *kino_reel_create_with_resource_system(ResAppNum app, uint32_t resource) {
  return (KinoReel *)&s_icon;
}

KinoReel *kino_reel_unfold_create(KinoReel *image, bool own, GRect frame, int32_t angle, int groups,
                                  Fixed_S32_16 delay) {
  return image;
}

KinoReel *kino_layer_get_reel(KinoLayer *layer) {
  return (KinoReel *)&s_icon;
}

void kino_layer_set_callbacks(KinoLayer *layer, KinoLayerCallbacks callbacks, void *context) {
  s_icon = layer;
  s_icon_callbacks = callbacks;
  s_icon_context = context;
}

void kino_layer_play_section(KinoLayer *layer, uint32_t from, uint32_t to) {
  pbl_test_assert_ptr_eq(layer, s_icon);
  s_folding = true;
}

void kino_layer_pause(KinoLayer *layer) {
  s_folding = false;
}

static void prv_finish_fold(void) {
  pbl_test_assert(s_folding && s_icon_callbacks.did_stop);
  s_folding = false;
  s_icon_callbacks.did_stop(s_icon, true, s_icon_context);
}

GRect kino_reel_transform_get_from_frame(KinoReel *reel) {
  return (GRect){0};
}

GRect kino_reel_transform_get_to_frame(KinoReel *reel) {
  return (GRect){0};
}

void kino_reel_transform_set_from_frame(KinoReel *reel, GRect frame) {
}

void kino_reel_transform_set_to_frame(KinoReel *reel, GRect frame) {
}

void kino_reel_transform_set_transform_duration(KinoReel *reel, uint32_t duration) {
}

void kino_reel_unfold_set_start_as_dot(KinoReel *reel, int16_t radius) {
}

void kino_reel_scale_segmented_set_end_as_dot(KinoReel *reel, int16_t radius) {
}

void kino_reel_scale_segmented_set_from_stroke_width(KinoReel *reel, Fixed_S16_3 width,
                                                     GStrokeWidthOp op) {
}

void kino_reel_scale_segmented_set_to_stroke_width(KinoReel *reel, Fixed_S16_3 width,
                                                   GStrokeWidthOp op) {
}

void kino_reel_scale_segmented_set_deflate_effect(KinoReel *reel, int16_t expand) {
}

void kino_reel_scale_segmented_set_bounce_effect(KinoReel *reel, int16_t bounce) {
}

void text_layer_init_with_parameters(TextLayer *layer, const GRect *frame, const char *text,
                                     GFont font, GColor fg, GColor bg, GTextAlignment alignment,
                                     GTextOverflowMode overflow) {
}

void text_layer_deinit(TextLayer *layer) {
}

void text_layer_set_text(TextLayer *layer, const char *text) {
}

void layer_set_frame(Layer *layer, const GRect *frame) {
  layer->frame = *frame;
}

void layer_set_clips(Layer *layer, bool clips) {
  layer->clips = clips;
}

void layer_set_hidden(Layer *layer, bool hidden) {
  layer->hidden = hidden;
}

bool layer_get_hidden(const Layer *layer) {
  return layer->hidden;
}

Window *layer_get_window(const Layer *layer) {
  return s_mic;
}

Layer *window_get_root_layer(const Window *window) {
  pbl_test_assert_ptr_eq(window, s_mic);
  return &s_mic->layer;
}

void window_set_background_color(Window *window, GColor color) {
}

void window_set_click_config_provider_with_context(Window *window, ClickConfigProvider provider,
                                                   void *context) {
}

void window_set_click_context(ButtonId button, void *context) {
}

void window_single_click_subscribe(ButtonId button, ClickHandler handler) {
}

void window_init(Window *window, const char *name) {
  window->layer.frame = GRect(0, 0, 144, 168);
}

void window_deinit(Window *window) {
}

void window_set_user_data(Window *window, void *data) {
  window->user_data = data;
}

void *window_get_user_data(const Window *window) {
  return window->user_data;
}

void window_set_window_handlers(Window *window, const WindowHandlers *handlers) {
  window->window_handlers = *handlers;
}

bool window_is_loaded(Window *window) {
  return window == s_mic || (s_dialog && window == &s_dialog->window);
}

Window *app_window_stack_get_top_window(void) {
  return s_dialog ? &s_dialog->window : s_mic;
}

void window_stack_push(WindowStack *stack, Window *window, bool animated) {
  pbl_test_assert(!s_mic);
  s_mic = window;
  window->window_handlers.load(window);
  window->window_handlers.appear(window);
}

bool window_stack_remove(Window *window, bool animated) {
  pbl_test_assert_ptr_eq(window, s_mic);
  if (!s_dialog) {
    window->window_handlers.disappear(window);
  }
  window->window_handlers.unload(window);
  s_mic = nullptr;
  return true;
}

void bt_conn_dialog_init(BtConnDialog *dialog, char *buffer, size_t size) {
}

void bt_conn_dialog_push(BtConnDialog *dialog, BtConnDialogResultHandler handler, void *context) {
  dialog->connected_handler = handler;
  dialog->context = context;
  simple_dialog_push(&dialog->dialog, nullptr);
}

void dialog_set_callbacks(Dialog *dialog, const DialogCallbacks *callbacks, void *context) {
  dialog->callbacks = *callbacks;
  dialog->callback_context = context;
}

void dialog_set_timeout(Dialog *dialog, uint32_t timeout) {
  dialog->timeout = timeout;
}

void simple_dialog_push(SimpleDialog *dialog, WindowStack *stack) {
  if (s_mic) {
    s_mic->window_handlers.disappear(s_mic);
  }
  s_dialog = &dialog->dialog;
}

void expandable_dialog_init(ExpandableDialog *dialog, const char *name) {
}

void expandable_dialog_set_header(ExpandableDialog *dialog, const char *header) {
}

void transcription_dialog_init(TranscriptionDialog *dialog) {
}

void transcription_dialog_update_text(TranscriptionDialog *dialog, char *text, uint16_t length) {
  pbl_test_assert_str_eq(text, "hello");
}

void transcription_dialog_keep_alive_on_select(TranscriptionDialog *dialog, bool enabled) {
}

void transcription_dialog_set_callback(TranscriptionDialog *dialog,
                                       TranscriptionConfirmationCallback callback, void *context) {
  dialog->callback = callback;
  dialog->callback_context = context;
}

void transcription_dialog_push(TranscriptionDialog *dialog, WindowStack *stack) {
  s_mic->window_handlers.disappear(s_mic);
  s_dialog = &dialog->e_dialog.dialog;
}

void dialog_pop(Dialog *dialog) {
  pbl_test_assert_ptr_eq(dialog, s_dialog);
  s_dialog = nullptr;
  if (dialog->callbacks.unload) {
    dialog->callbacks.unload(dialog->callback_context);
  }
  if (s_mic) {
    s_mic->window_handlers.appear(s_mic);
  }
}

static void prv_result(DictationSession *session, DictationSessionStatus status, char *text,
                       void *context) {
  pbl_test_assert_ptr_eq(session, s_session);
  pbl_test_assert_eq(status, s_expected_status);
  if (status == DictationSessionStatusSuccess) {
    pbl_test_assert_str_eq(text, "hello");
  } else {
    pbl_test_assert_ptr_eq(text, nullptr);
  }
  s_results++;
  if (s_stop_in_callback) {
    pbl_test_assert_eq(dictation_session_stop(session), DictationSessionStatusSuccess);
    dictation_session_destroy(session);
    s_session = nullptr;
  }
}

static void prv_focus(bool focused) {
  if (s_focus) {
    s_focus->fn((void *)(uintptr_t)focused, s_focus->context);
  }
}

static void prv_send(VoiceSessionId id, VoiceEventType type, VoiceStatus status) {
  pbl_test_assert(s_voice);
  s_voice->fn(voice_event_datum(id, type, status, VoiceEndpointServiceOnline), s_voice->context);
}

static void prv_event(VoiceEventType type) {
  prv_send(s_starts, type, VoiceStatusSuccess);
}

static void prv_start(bool confirmation) {
  dictation_session_enable_confirmation(s_session, confirmation);
  pbl_test_assert_eq(dictation_session_start(s_session), DictationSessionStatusSuccess);
  prv_event(VoiceEventTypeSessionSetup);
  prv_event(VoiceEventTypeSilenceDetected);
  prv_finish_fold();
}

static void prv_receive(void) {
  prv_event(VoiceEventTypeSessionResult);
  prv_finish_animation();
  prv_finish_animation();
}

static void prv_deliver(void) {
  AppTimer timer = s_delivery;
  s_delivery = (AppTimer){0};
  pbl_test_assert(timer.callback);
  timer.callback(timer.context);
  pbl_test_assert_eq(s_results, 1);
}

PBL_TEST_SETUP(dictation_session) {
  s_focus = s_voice = nullptr;
  s_mic = nullptr;
  s_dialog = nullptr;
  s_timeout = s_delivery = (AppTimer){0};
  s_connected = true;
  s_animation_count = 0;
  s_stopped = nullptr;
  s_folding = false;
  s_light_enables = 0;
  s_expected_status = DictationSessionStatusSuccess;
  s_starts = s_cancels = s_results = s_light_resets = 0;
  s_stop_in_callback = false;
  s_session = dictation_session_create(0, prv_result, nullptr);
  pbl_test_assert(s_session);
}

PBL_TEST_TEARDOWN(dictation_session) {
  pbl_test_assert(!s_focus && !s_voice && !s_mic && !s_dialog);
  pbl_test_assert(!s_timeout.callback && !s_delivery.callback);
  dictation_session_destroy(s_session);
}

PBL_TEST(dictation_session, result_while_covered) {
  prv_start(false);
  prv_focus(false);
  pbl_test_assert_eq(s_light_resets, 1);
  prv_receive();
  prv_deliver();
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_cancels, 0);
}

PBL_TEST(dictation_session, result_during_fold_animation) {
  dictation_session_enable_confirmation(s_session, false);
  pbl_test_assert_eq(dictation_session_start(s_session), DictationSessionStatusSuccess);
  prv_event(VoiceEventTypeSessionSetup);
  prv_event(VoiceEventTypeSilenceDetected);
  prv_focus(false);
  prv_event(VoiceEventTypeSessionResult);
  prv_focus(true);
  prv_finish_fold();
  prv_focus(false);
  prv_finish_animation();
  prv_focus(true);
  prv_deliver();
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_cancels, 0);
}

PBL_TEST(dictation_session, confirmation_after_overlay) {
  prv_start(true);
  prv_focus(false);
  prv_focus(true);
  prv_event(VoiceEventTypeSessionResult);
  prv_focus(false);
  prv_finish_animation();
  prv_finish_animation();
  prv_focus(true);
  pbl_test_assert(s_dialog && !s_delivery.callback);
  TranscriptionDialog *confirmation = (TranscriptionDialog *)s_dialog;
  confirmation->callback(confirmation->callback_context);
  dialog_pop(s_dialog);
  prv_focus(false);
  prv_deliver();
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_cancels, 0);
}

PBL_TEST(dictation_session, stop_during_confirmation) {
  prv_start(true);
  prv_receive();
  pbl_test_assert(s_dialog);
  pbl_test_assert_eq(dictation_session_stop(s_session), DictationSessionStatusSuccess);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_results, 0);
}

PBL_TEST(dictation_session, stop_queued_result_then_restart) {
  prv_start(false);
  prv_receive();
  pbl_test_assert(s_delivery.callback);
  prv_focus(false);
  pbl_test_assert_eq(dictation_session_stop(s_session), DictationSessionStatusSuccess);
  prv_start(false);
  prv_send(1, VoiceEventTypeSessionResult, VoiceStatusSystemAborted);
  pbl_test_assert(!s_delivery.callback);
  pbl_test_assert_eq(s_results, 0);
  prv_receive();
  prv_deliver();
  pbl_test_assert_eq(s_starts, 2);
}

PBL_TEST(dictation_session, stop_while_covered) {
  prv_start(false);
  prv_focus(false);
  pbl_test_assert_eq(dictation_session_stop(s_session), DictationSessionStatusSuccess);
  prv_focus(true);
  pbl_test_assert_eq(s_cancels, 1);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_results, 0);
}

PBL_TEST(dictation_session, stop_and_destroy_in_callback) {
  prv_start(false);
  prv_receive();
  s_stop_in_callback = true;
  prv_deliver();
}

PBL_TEST(dictation_session, recording_still_interrupted) {
  pbl_test_assert_eq(dictation_session_start(s_session), DictationSessionStatusSuccess);
  prv_event(VoiceEventTypeSessionSetup);
  prv_focus(false);
  pbl_test_assert_eq(s_cancels, 1);
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 2);
  pbl_test_assert_eq(dictation_session_stop(s_session), DictationSessionStatusSuccess);
}

static void prv_fail(VoiceStatus status) {
  prv_send(s_starts, VoiceEventTypeSessionResult, status);
  pbl_test_assert(s_dialog);
}

static void prv_dialog_timeout(void) {
  pbl_test_assert_eq(s_dialog->timeout, 5000);
  pbl_test_assert(s_dialog->callbacks.unload);
  dialog_pop(s_dialog);
}

PBL_TEST(dictation_session, terminal_error_timeout_while_covered) {
  prv_start(false);
  prv_fail(VoiceStatusErrorConnectivity);
  prv_focus(false);
  prv_dialog_timeout();
  s_expected_status = DictationSessionStatusFailureConnectivityError;
  prv_deliver();
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 1);
}

static void prv_defer_retry(void) {
  prv_start(false);
  prv_focus(false);
  prv_fail(VoiceStatusRecognizerResponseError);
  prv_dialog_timeout();
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert(!s_delivery.callback);
}

static void prv_resume_retry(void) {
  prv_focus(true);
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 2);
  prv_event(VoiceEventTypeSessionSetup);
  prv_event(VoiceEventTypeSilenceDetected);
  prv_finish_fold();
  prv_receive();
  prv_deliver();
  pbl_test_assert_eq(s_cancels, 0);
}

PBL_TEST(dictation_session, retry_after_focus_returns) {
  prv_defer_retry();
  prv_resume_retry();
}

PBL_TEST(dictation_session, reconnect_while_covered) {
  prv_start(false);
  s_connected = false;
  prv_fail(VoiceStatusTimeout);
  prv_focus(false);
  s_connected = true;
  BtConnDialog *bt = (BtConnDialog *)s_dialog;
  bt->connected_handler(true, bt->context);
  bt->connected_handler = nullptr;
  dialog_pop(s_dialog);
  pbl_test_assert_eq(s_starts, 1);
  prv_resume_retry();
}

PBL_TEST(dictation_session, stop_deferred_retry_then_reuse) {
  prv_defer_retry();
  pbl_test_assert_eq(dictation_session_stop(s_session), DictationSessionStatusSuccess);
  prv_focus(true);
  pbl_test_assert(!s_focus && !s_voice && !s_mic && !s_delivery.callback);
  pbl_test_assert_eq(s_starts, 1);
  prv_start(false);
  prv_focus(false);
  prv_focus(true);
  prv_receive();
  prv_deliver();
  pbl_test_assert_eq(s_starts, 2);
}

PBL_TEST(dictation_session, repeated_overlays_before_delivery) {
  prv_start(false);
  for (int i = 0; i < 3; i++) {
    prv_focus(false);
    prv_focus(true);
  }
  prv_receive();
  prv_focus(false);
  prv_focus(true);
  prv_focus(false);
  prv_deliver();
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_cancels, 0);
}

PBL_TEST(dictation_session, first_reconnect_waits_for_focus) {
  s_connected = false;
  dictation_session_enable_confirmation(s_session, false);
  pbl_test_assert_eq(dictation_session_start(s_session), DictationSessionStatusSuccess);
  prv_focus(false);
  s_connected = true;
  BtConnDialog *bt = (BtConnDialog *)s_dialog;
  pbl_test_assert(bt && bt->connected_handler);
  bt->connected_handler(true, bt->context);
  dialog_pop(s_dialog);
  prv_send(42, VoiceEventTypeSessionSetup, VoiceStatusSuccess);
  prv_send(42, VoiceEventTypeSessionResult, VoiceStatusSuccess);
  pbl_test_assert_eq(s_starts, 0);
  pbl_test_assert_eq(s_light_enables, 0);
  pbl_test_assert(!s_timeout.callback && !s_delivery.callback);
  prv_focus(true);
  prv_focus(true);
  pbl_test_assert_eq(s_light_enables, 1);
  pbl_test_assert_eq(s_starts, 1);
  prv_send(42, VoiceEventTypeSessionSetup, VoiceStatusSuccess);
  pbl_test_assert(!s_timeout.callback);
  prv_event(VoiceEventTypeSessionSetup);
  prv_event(VoiceEventTypeSilenceDetected);
  prv_finish_fold();
  prv_receive();
  prv_deliver();
}

PBL_TEST(dictation_session, only_preempted_session_receives_abort) {
  prv_start(false);
  prv_focus(false);
  prv_send(0x101, VoiceEventTypeSessionResult, VoiceStatusSystemAborted);
  prv_send(0x101, VoiceEventTypeSessionResult, VoiceStatusSuccess);
  pbl_test_assert(!s_delivery.callback && s_voice);
  s_expected_status = DictationSessionStatusFailureSystemAborted;
  prv_send(s_starts, VoiceEventTypeSessionResult, VoiceStatusSystemAborted);
  pbl_test_assert(!s_dialog && !s_voice);
  prv_deliver();
  prv_focus(true);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_cancels, 0);
}
