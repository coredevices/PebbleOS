/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/memory_segment.h>
#include <pbl/util/size.h>

#include <applib/graphics/framebuffer.h>
#include <applib/graphics/gcontext.h>
#include <applib/platform.h>
#include <applib/touch_service_private.h>
#include <applib/ui/recognizer/touch_nav.h>
#include <applib/ui/window.h>
#include <fff.h>
#include <pbl_test.h>
#include <process_management/pebble_process_md.h>
#include <process_state/app_state/app_state.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(AppInstallId, app_manager_get_current_app_id);
FAKE_VOID_FUNC(framebuffer_init, FrameBuffer *, const GSize *);
FAKE_VOID_FUNC(framebuffer_clear, FrameBuffer *);
FAKE_VOID_FUNC(graphics_context_init, GContext *, FrameBuffer *, GContextInitializationMode);
FAKE_VOID_FUNC(click_manager_init, ClickManager *);
FAKE_VOID_FUNC(recognizer_manager_init, RecognizerManager *);
FAKE_VOID_FUNC(touch_nav_state_init, TouchNavState *, RecognizerManager *, const TouchNavOps *);
FAKE_VOID_FUNC(touch_nav_app_twin_subscribe, const TouchNavTwinOps *, bool, bool);
FAKE_VOID_FUNC(touch_nav_app_twin_resync, const TouchNavTwinOps *, bool, bool);
FAKE_VOID_FUNC(touch_nav_app_twin_reconcile, const TouchNavTwinOps *, bool *, bool *, bool);
FAKE_VOID_FUNC(unobstructed_area_service_init, UnobstructedAreaState *, int16_t);
FAKE_VOID_FUNC(unobstructed_area_service_deinit, UnobstructedAreaState *);
FAKE_VOID_FUNC(health_service_state_init, HealthServiceState *);
FAKE_VOID_FUNC(health_service_state_deinit, HealthServiceState *);
FAKE_VOID_FUNC(animation_private_state_init, AnimationState *);
FAKE_VOID_FUNC(animation_private_state_deinit, AnimationState *);
FAKE_VOID_FUNC(app_glance_service_init_glance, AppGlance *);
FAKE_VALUE_FUNC(bool, window_stack_is_animating, WindowStack *);
FAKE_VALUE_FUNC(Window *, app_window_stack_get_top_window);
FAKE_VALUE_FUNC(bool, touch_nav_app_bridge_disabled, bool, bool);
FAKE_VALUE_FUNC(Window *, window_stack_pop_with_transition, WindowStack *,
                const WindowTransitionImplementation *);
FAKE_VOID_FUNC(click_recognizer_handle_button_down, ClickRecognizer *);
FAKE_VOID_FUNC(click_recognizer_handle_button_up, ClickRecognizer *);
FAKE_VALUE_FUNC(bool, sys_touch_nav_enabled);
FAKE_VALUE_FUNC(bool, sys_touch_service_is_enabled);
FAKE_VOID_FUNC(touch_service_set_system_handler, TouchServiceHandler, void *);
FAKE_VOID_FUNC(sys_touch_set_app_nav_active, bool);
FAKE_VOID_FUNC(recognizer_manager_cancel_and_reset, RecognizerManager *);
FAKE_VOID_FUNC(touch_nav_dispatch, const TouchEvent *, void *);
FAKE_VOID_FUNC(app_message_init);
FAKE_VOID_FUNC(app_outbox_init);
FAKE_VOID_FUNC(backlight_service_state_init, BacklightServiceState *);
FAKE_VOID_FUNC(battery_state_service_state_init, BatteryStateServiceState *);
FAKE_VOID_FUNC(connection_service_state_init, ConnectionServiceState *);
FAKE_VOID_FUNC(dark_mode_service_state_init, DarkModeServiceState *);
FAKE_VOID_FUNC(locale_init_app_locale, LocaleInfo *);
FAKE_VOID_FUNC(mic_capture_state_init, MicCaptureState *);
FAKE_VOID_FUNC(mic_stream_state_init, MicStreamState *);
FAKE_VOID_FUNC(notification_service_state_init, NotificationServiceState *);
FAKE_VOID_FUNC(tick_timer_service_state_init, TickTimerServiceState *);
FAKE_VOID_FUNC(touch_service_state_init, TouchServiceState *);

#define FAKES(FAKE)                         \
  FAKE(app_manager_get_current_app_id)      \
  FAKE(framebuffer_init)                    \
  FAKE(framebuffer_clear)                   \
  FAKE(graphics_context_init)               \
  FAKE(click_manager_init)                  \
  FAKE(recognizer_manager_init)             \
  FAKE(touch_nav_state_init)                \
  FAKE(touch_nav_app_twin_subscribe)        \
  FAKE(touch_nav_app_twin_resync)           \
  FAKE(touch_nav_app_twin_reconcile)        \
  FAKE(unobstructed_area_service_init)      \
  FAKE(unobstructed_area_service_deinit)    \
  FAKE(health_service_state_init)           \
  FAKE(health_service_state_deinit)         \
  FAKE(animation_private_state_init)        \
  FAKE(animation_private_state_deinit)      \
  FAKE(app_glance_service_init_glance)      \
  FAKE(window_stack_is_animating)           \
  FAKE(app_window_stack_get_top_window)     \
  FAKE(touch_nav_app_bridge_disabled)       \
  FAKE(window_stack_pop_with_transition)    \
  FAKE(click_recognizer_handle_button_down) \
  FAKE(click_recognizer_handle_button_up)   \
  FAKE(sys_touch_nav_enabled)               \
  FAKE(sys_touch_service_is_enabled)        \
  FAKE(touch_service_set_system_handler)    \
  FAKE(sys_touch_set_app_nav_active)        \
  FAKE(recognizer_manager_cancel_and_reset) \
  FAKE(app_message_init)                    \
  FAKE(app_outbox_init)                     \
  FAKE(backlight_service_state_init)        \
  FAKE(battery_state_service_state_init)    \
  FAKE(connection_service_state_init)       \
  FAKE(dark_mode_service_state_init)        \
  FAKE(locale_init_app_locale)              \
  FAKE(mic_capture_state_init)              \
  FAKE(mic_stream_state_init)               \
  FAKE(notification_service_state_init)     \
  FAKE(tick_timer_service_state_init)       \
  FAKE(touch_service_state_init)

static GSize s_framebuffer_size;

void app_manager_get_framebuffer_size(GSize *size) {
  *size = s_framebuffer_size;
}

// 1-bit rows are padded to whole words.
uint16_t gbitmap_format_get_row_size_bytes(int16_t width, GBitmapFormat format) {
  pbl_test_assert_eq(format, GBitmapFormat1Bit);
  return ((width + 31) / 32) * 4;
}

bool app_install_id_from_system(AppInstallId id) {
  return id < 0;
}

static uint8_t s_ram[256 * 1024] PBL_ALIGNED(8);

static struct pbl_memory_segment prv_segment(size_t size) {
  return (struct pbl_memory_segment){.start = s_ram, .end = s_ram + size};
}

static bool prv_in_ram(const void *ptr) {
  return (const uint8_t *)ptr >= s_ram && (const uint8_t *)ptr < s_ram + sizeof(s_ram);
}

static void prv_configure(ProcessAppSDKType sdk_type) {
  struct pbl_memory_segment ram = prv_segment(sizeof(s_ram));
  pbl_test_assert(app_state_configure(&ram, sdk_type, 42));
}

PBL_TEST_SETUP(app_state) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  memset(s_ram, 0, sizeof(s_ram));
  s_framebuffer_size = GSize(144, 168);
}

PBL_TEST(app_state, configure_too_small) {
  struct pbl_memory_segment ram = prv_segment(16);
  pbl_test_assert(!app_state_configure(&ram, ProcessAppSDKType_4x, 0));
}

PBL_TEST(app_state, configure_legacy2_framebuffer) {
  // Room for the state, but not for the legacy framebuffer.
  struct pbl_memory_segment ram = prv_segment(sizeof(s_ram));
  pbl_test_assert(app_state_configure(&ram, ProcessAppSDKType_4x, 0));
  const size_t state_size = (uint8_t *)ram.start - s_ram;

  ram = prv_segment(state_size + 8);
  pbl_test_assert(!app_state_configure(&ram, ProcessAppSDKType_Legacy2x, 0));
  ram = prv_segment(state_size + sizeof(GBitmap) + 8);
  pbl_test_assert(!app_state_configure(&ram, ProcessAppSDKType_Legacy2x, 0));

  ram = prv_segment(sizeof(s_ram));
  pbl_test_assert(app_state_configure(&ram, ProcessAppSDKType_Legacy2x, 0));
  GBitmap *fb = app_state_legacy2_get_2bit_framebuffer();
  pbl_test_assert(prv_in_ram(fb));
  pbl_test_assert(prv_in_ram(fb->addr));
  pbl_test_assert_eq(fb->info.format, GBitmapFormat1Bit);
  pbl_test_assert_eq(fb->bounds.size.w, LEGACY_2X_DISP_COLS);
  pbl_test_assert_eq(fb->bounds.size.h, LEGACY_2X_DISP_ROWS);
  pbl_test_assert_eq(fb->row_size_bytes, ((LEGACY_2X_DISP_COLS + 31) / 32) * 4);

  // Only legacy apps have one. The app manager zeroes the RAM first.
  memset(s_ram, 0, sizeof(s_ram));
  prv_configure(ProcessAppSDKType_4x);
  pbl_test_assert_panic(app_state_legacy2_get_2bit_framebuffer());
}

PBL_TEST(app_state, init_sets_up_services) {
  prv_configure(ProcessAppSDKType_4x);
  app_state_init();

  pbl_test_assert_ptr_eq(click_manager_init_fake.arg0_val, app_state_get_click_manager());
  pbl_test_assert_ptr_eq(framebuffer_init_fake.arg0_val, app_state_get_framebuffer());
  pbl_test_assert_ptr_eq(framebuffer_clear_fake.arg0_val, app_state_get_framebuffer());
  pbl_test_assert_ptr_eq(graphics_context_init_fake.arg0_val, app_state_get_graphics_context());
  pbl_test_assert_eq(graphics_context_init_fake.arg2_val, GContextInitializationMode_App);
  pbl_test_assert_ptr_eq(animation_private_state_init_fake.arg0_val,
                         app_state_get_animation_state());
  pbl_test_assert_ptr_eq(health_service_state_init_fake.arg0_val,
                         app_state_get_health_service_state());
  pbl_test_assert_ptr_eq(unobstructed_area_service_init_fake.arg0_val,
                         app_state_get_unobstructed_area_state());
  pbl_test_assert_eq(unobstructed_area_service_init_fake.arg1_val, 42);
  pbl_test_assert_ptr_eq(app_glance_service_init_glance_fake.arg0_val, app_state_get_glance());
  pbl_test_assert_ptr_eq(touch_service_state_init_fake.arg0_val,
                         app_state_get_touch_service_state());
  pbl_test_assert_ptr_eq(locale_init_app_locale_fake.arg0_val, app_state_get_locale_info());
  pbl_test_assert_eq(app_message_init_fake.call_count, 1);
  pbl_test_assert_eq(app_outbox_init_fake.call_count, 1);
  pbl_test_assert_eq(app_state_get_current_timeline_item_action_source(),
                     TimelineItemActionSourceModalNotification);

  // A third-party app does not navigate by touch unless it opts in.
  pbl_test_assert_eq(touch_nav_app_twin_subscribe_fake.call_count, 1);
  pbl_test_assert(!touch_nav_app_twin_subscribe_fake.arg1_val);
  pbl_test_assert(!touch_nav_app_twin_subscribe_fake.arg2_val);

  app_state_deinit();
  pbl_test_assert_ptr_eq(animation_private_state_deinit_fake.arg0_val,
                         app_state_get_animation_state());
  pbl_test_assert_ptr_eq(health_service_state_deinit_fake.arg0_val,
                         app_state_get_health_service_state());
  pbl_test_assert_ptr_eq(unobstructed_area_service_deinit_fake.arg0_val,
                         app_state_get_unobstructed_area_state());
}

PBL_TEST(app_state, system_app) {
  app_manager_get_current_app_id_fake.return_val = -5;
  prv_configure(ProcessAppSDKType_System);
  app_state_init();
  pbl_test_assert_eq(graphics_context_init_fake.arg2_val, GContextInitializationMode_System);
  pbl_test_assert(touch_nav_app_twin_subscribe_fake.arg1_val);
}

PBL_TEST(app_state, getters_point_into_the_state) {
  prv_configure(ProcessAppSDKType_4x);
  void *const ptrs[] = {
    app_state_get_heap(),
    app_state_get_gmtime_tm(),
    app_state_get_localtime_tm(),
    app_state_get_localtime_zone(),
    app_state_get_rand_ptr(),
    app_state_get_app_message_inbox(),
    app_state_get_app_outbox_subscription_info(),
    app_state_get_animation_state(),
    app_state_get_app_message_ctx(),
    app_state_get_click_manager(),
    app_state_get_window_stack(),
    app_state_get_framebuffer(),
    app_state_get_graphics_context(),
    app_state_get_event_service_state(),
    app_state_get_accel_state(),
    app_state_get_compass_config(),
    app_state_get_plugin_service(),
    app_state_get_log_state(),
    app_state_get_battery_state_service_state(),
    app_state_get_dark_mode_service_state(),
    app_state_get_notification_service_state(),
    app_state_get_backlight_service_state(),
    app_state_get_tick_timer_service_state(),
    app_state_get_touch_service_state(),
    app_state_get_connection_service_state(),
    app_state_get_mic_capture_state(),
    app_state_get_mic_stream_state(),
    app_state_get_health_service_state(),
    app_state_get_content_indicators_buffer(),
    app_state_get_locale_info(),
    app_state_get_framebuffer_render_pending(),
    app_state_get_layer_tree_stack(),
    app_state_get_app_focus_state(),
    app_state_get_unobstructed_area_state(),
    app_state_get_glance(),
    app_state_get_wakeup_event_info(),
    app_state_get_speaker_finish_event_info(),
    app_state_get_recognizer_list(),
    app_state_get_recognizer_manager(),
    app_state_get_touch_nav_state(),
    app_state_get_applib_internal_events_info(),
    app_state_get_text_render_state(),
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(ptrs); i++) {
    pbl_test_assert_msg(prv_in_ram(ptrs[i]), "getter %zu", i);
    for (size_t j = 0; j < i; j++) {
      pbl_test_assert_msg(ptrs[i] != ptrs[j], "getters %zu and %zu", j, i);
    }
  }
}

static void prv_wakeup(WakeupId id, int32_t cookie) {
}

static void prv_speaker_finished(SpeakerFinishReason reason, void *ctx) {
}

PBL_TEST(app_state, setters) {
  prv_configure(ProcessAppSDKType_4x);
  int data;

  app_state_set_user_data(&data);
  pbl_test_assert_ptr_eq(app_state_get_user_data(), &data);
  app_state_set_wakeup_handler(prv_wakeup);
  pbl_test_assert_ptr_eq(app_state_get_wakeup_handler(), prv_wakeup);
  app_state_set_speaker_finish_handler(prv_speaker_finished);
  pbl_test_assert_ptr_eq(app_state_get_speaker_finish_handler(), prv_speaker_finished);
  app_state_set_speaker_finish_ctx(&data);
  pbl_test_assert_ptr_eq(app_state_get_speaker_finish_ctx(), &data);

  uint8_t buffer[4];
  app_state_set_js_runtime_context(buffer, (JsRuntimeContext *)&data);
  pbl_test_assert_ptr_eq(app_state_get_js_runtime_context_buffer(), buffer);
  pbl_test_assert_ptr_eq(app_state_get_js_runtime_context(), &data);
  app_state_set_js_memory_api_context((JsMemoryAPIContext *)buffer);
  pbl_test_assert_ptr_eq(app_state_get_js_memory_api_context(), buffer);

  pbl_test_assert(!app_state_get_text_perimeter_debugging_enabled());
  app_state_set_text_perimeter_debugging_enabled(true);
  pbl_test_assert(app_state_get_text_perimeter_debugging_enabled());

  app_state_set_current_timeline_item_action_source(TimelineItemActionSourceTimeline);
  pbl_test_assert_eq(app_state_get_current_timeline_item_action_source(),
                     TimelineItemActionSourceTimeline);
}

PBL_TEST(app_state, touch_nav_ops) {
  prv_configure(ProcessAppSDKType_4x);
  app_state_init();
  const TouchNavOps *ops = touch_nav_state_init_fake.arg2_val;
  pbl_test_assert_ptr_eq(touch_nav_state_init_fake.arg0_val, app_state_get_touch_nav_state());
  pbl_test_assert_ptr_eq(touch_nav_state_init_fake.arg1_val, app_state_get_recognizer_manager());
  pbl_test_assert_ptr_eq(ops->idle_refresh, nullptr);

  window_stack_is_animating_fake.return_val = true;
  pbl_test_assert(ops->is_animating(nullptr));
  pbl_test_assert_ptr_eq(window_stack_is_animating_fake.arg0_val, app_state_get_window_stack());

  // Without a window.
  pbl_test_assert(!ops->top_overrides_back(nullptr));
  pbl_test_assert(!ops->top_tap_requires_action_bar(nullptr));
  ops->top_bridge_disabled(nullptr);
  pbl_test_assert(!touch_nav_app_bridge_disabled_fake.arg0_val);
  pbl_test_assert(!touch_nav_app_bridge_disabled_fake.arg1_val);

  Window window = {
    .overrides_back_button = true,
    .touch_tap_requires_action_bar = true,
    .touch_bridge_disabled = true,
  };
  app_window_stack_get_top_window_fake.return_val = &window;
  pbl_test_assert(ops->top_overrides_back(nullptr));
  pbl_test_assert(ops->top_tap_requires_action_bar(nullptr));
  app_state_get_touch_service_state()->raw_handler = (TouchServiceHandler)prv_wakeup;
  touch_nav_app_bridge_disabled_fake.return_val = true;
  pbl_test_assert(ops->top_bridge_disabled(nullptr));
  pbl_test_assert(touch_nav_app_bridge_disabled_fake.arg0_val);
  pbl_test_assert(touch_nav_app_bridge_disabled_fake.arg1_val);

  ops->pop_top(nullptr);
  pbl_test_assert_ptr_eq(window_stack_pop_with_transition_fake.arg0_val,
                         app_state_get_window_stack());
  pbl_test_assert_ptr_eq(window_stack_pop_with_transition_fake.arg1_val, nullptr);

  // A synthesized button is a down and an up on its click recognizer.
  ops->emit_button(nullptr, BUTTON_ID_SELECT);
  ClickRecognizer *recognizer = &app_state_get_click_manager()->recognizers[BUTTON_ID_SELECT];
  pbl_test_assert_ptr_eq(click_recognizer_handle_button_down_fake.arg0_val, recognizer);
  pbl_test_assert_ptr_eq(click_recognizer_handle_button_up_fake.arg0_val, recognizer);
}

PBL_TEST(app_state, touch_nav_twin_ops) {
  prv_configure(ProcessAppSDKType_4x);
  app_state_init();
  const TouchNavTwinOps *ops = touch_nav_app_twin_subscribe_fake.arg0_val;

  sys_touch_nav_enabled_fake.return_val = true;
  pbl_test_assert(ops->pref_enabled(nullptr));
  pbl_test_assert(!ops->master_enabled(nullptr));
  sys_touch_service_is_enabled_fake.return_val = true;
  pbl_test_assert(ops->master_enabled(nullptr));

  ops->install_handler(nullptr);
  pbl_test_assert_ptr_eq(touch_service_set_system_handler_fake.arg0_val, touch_nav_dispatch);
  pbl_test_assert_ptr_eq(touch_service_set_system_handler_fake.arg1_val,
                         app_state_get_touch_nav_state());
  pbl_test_assert(sys_touch_set_app_nav_active_fake.arg0_val);

  ops->remove_handler(nullptr);
  pbl_test_assert(!sys_touch_set_app_nav_active_fake.arg0_val);
  pbl_test_assert_ptr_eq(recognizer_manager_cancel_and_reset_fake.arg0_val,
                         app_state_get_recognizer_manager());
  pbl_test_assert_ptr_eq(touch_service_set_system_handler_fake.arg0_val, nullptr);
}

PBL_TEST(app_state, touch_nav_subscription) {
  prv_configure(ProcessAppSDKType_4x);
  app_state_init();

  app_touch_nav_unsubscribe();
  pbl_test_assert_eq(sys_touch_set_app_nav_active_fake.call_count, 1);
  pbl_test_assert(!sys_touch_set_app_nav_active_fake.arg0_val);

  app_touch_nav_resync();
  pbl_test_assert_eq(touch_nav_app_twin_resync_fake.call_count, 1);

  app_touch_nav_set_participating(true);
  pbl_test_assert_eq(touch_nav_app_twin_reconcile_fake.call_count, 1);
  pbl_test_assert(touch_nav_app_twin_reconcile_fake.arg3_val);
  pbl_test_assert(prv_in_ram(touch_nav_app_twin_reconcile_fake.arg1_val));
  pbl_test_assert(prv_in_ram(touch_nav_app_twin_reconcile_fake.arg2_val));
}
