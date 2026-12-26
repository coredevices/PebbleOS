/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pbl_test.h>
#include <pebble/applib/connection_service.h>
#include <pebble/applib/voice/voice_window_private.h>
#include <pebble/services/compositor/compositor.h>
#include <stubs_logging.h>

// Drive animation completions directly, without rendering the microphone layers.
static void prv_do_transition(VoiceUiData *data, VoiceUiState state) {
}

static void prv_disable_select_click(VoiceUiData *data) {
}

static void prv_show_retry_text(VoiceUiData *data, const VoiceEvent *event) {
}

#define VOICE_WINDOW_STUB_RENDERING
#include <applib/voice/voice_window.c>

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

void window_init(Window *window, const char *name) {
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

static void prv_event(VoiceEventType type) {
  pbl_test_assert(s_voice);
  s_voice->fn(voice_event_datum(type, VoiceStatusSuccess, VoiceEndpointServiceOnline),
              s_voice->context);
}

static void prv_finish_animation(VoiceUiState state) {
  VoiceUiData *data = window_get_user_data(s_mic);
  pbl_test_assert_eq(data->state, state);
  prv_handle_stop_transition(data);
}

static void prv_start(bool confirmation) {
  dictation_session_enable_confirmation(s_session, confirmation);
  pbl_test_assert_eq(dictation_session_start(s_session), DictationSessionStatusSuccess);
  prv_event(VoiceEventTypeSessionSetup);
  prv_event(VoiceEventTypeSilenceDetected);
  prv_finish_animation(StateStopRecording);
}

static void prv_receive(void) {
  prv_event(VoiceEventTypeSessionResult);
  prv_finish_animation(StateStopWaitForResponse);
  prv_finish_animation(StateTransitionToText);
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
  prv_finish_animation(StateStopWaitForResponse);
  prv_focus(false);
  prv_finish_animation(StateTransitionToText);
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
  prv_finish_animation(StateStopWaitForResponse);
  prv_finish_animation(StateTransitionToText);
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
  pbl_test_assert(s_voice);
  s_voice->fn(voice_event_datum(VoiceEventTypeSessionResult, status, VoiceEndpointServiceOnline),
              s_voice->context);
  pbl_test_assert(s_dialog);
}

static void prv_dialog_timeout(void) {
  pbl_test_assert_eq(s_dialog->timeout, ERROR_DIALOG_TIMEOUT);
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
  prv_finish_animation(StateStopRecording);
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
