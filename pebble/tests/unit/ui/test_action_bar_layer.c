/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <time.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/ui/action_bar_layer.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/timing.h>
#include <pebble/graphics/ui/action_bar_layer.h>
#include <pebble/graphics/ui/action_bar_layer_private.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/pebble_process_md.h>
#include <stubs_app_state.h>
#include <stubs_compiled_with_legacy2_sdk.h>
#include <stubs_logging.h>
#include <stubs_pbl_malloc.h>

static bool s_left_handed;
static PebbleTask s_task = PebbleTask_App;
static ProcessAppSDKType s_sdk_type = ProcessAppSDKType_System;
static GRect s_drawn_icon_rect;

bool display_orientation_is_left(void) {
  pbl_test_assert_msg(false, "applib must read orientation through a syscall");
  return false;
}

bool sys_display_orientation_is_left(void) {
  return s_left_handed;
}

PebbleTask pebble_task_get_current(void) {
  return s_task;
}

const PebbleProcessMd *sys_process_manager_get_current_process_md(void) {
  pbl_test_assert_msg(false, "applib must not dereference process metadata");
  return nullptr;
}

ProcessAppSDKType process_metadata_get_app_sdk_type(const PebbleProcessMd *md) {
  pbl_test_assert_msg(false, "applib must not dereference process metadata");
  return ProcessAppSDKType_System;
}

ProcessAppSDKType sys_process_manager_get_current_process_sdk_type(void) {
  return s_sdk_type;
}

PlatformType process_manager_current_platform(void) {
  return PBL_PLATFORM_TYPE_CURRENT;
}

void window_schedule_render(struct Window *window) {
  (void)window;
}

void recognizer_destroy(Recognizer *recognizer) {
  (void)recognizer;
}

void recognizer_add_to_list(Recognizer *recognizer, RecognizerList *list) {
  (void)recognizer;
  (void)list;
}

void recognizer_remove_from_list(Recognizer *recognizer, RecognizerList *list) {
  (void)recognizer;
  (void)list;
}

RecognizerManager *window_get_recognizer_manager(Window *window) {
  (void)window;
  return nullptr;
}

void recognizer_manager_cancel_and_reset(RecognizerManager *manager) {
  (void)manager;
}

bool recognizer_list_iterate(RecognizerList *list, RecognizerListIteratorCb iter_cb,
                             void *context) {
  (void)list;
  (void)iter_cb;
  (void)context;
  return false;
}

void recognizer_manager_register_recognizer(RecognizerManager *manager, Recognizer *recognizer) {
  (void)manager;
  (void)recognizer;
}

void recognizer_manager_deregister_recognizer(RecognizerManager *manager, Recognizer *recognizer) {
  (void)manager;
  (void)recognizer;
}

GDrawState graphics_context_get_drawing_state(GContext *ctx) {
  (void)ctx;
  return (GDrawState){0};
}

void graphics_context_set_drawing_state(GContext *ctx, GDrawState draw_state) {
  (void)ctx;
  (void)draw_state;
}

bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  (void)ctx;
  (void)buffer;
  return false;
}

AnimationProgress animation_timing_curve(AnimationProgress time_normalized, AnimationCurve curve) {
  (void)curve;
  return time_normalized;
}

void window_set_click_config_provider_with_context(Window *window,
                                                   ClickConfigProvider click_config_provider,
                                                   void *context) {
  (void)window;
  (void)click_config_provider;
  (void)context;
}

void window_raw_click_subscribe(ButtonId button_id, ClickHandler down_handler,
                                ClickHandler up_handler, void *context) {
  (void)button_id;
  (void)down_handler;
  (void)up_handler;
  (void)context;
}

void window_set_click_context(ButtonId button_id, void *context) {
  (void)button_id;
  (void)context;
}

void graphics_context_set_fill_color(GContext *ctx, GColor color) {
  (void)ctx;
  (void)color;
}

void graphics_context_set_compositing_mode(GContext *ctx, GCompOp mode) {
  (void)ctx;
  (void)mode;
}

void graphics_fill_rect(GContext *ctx, const GRect *rect) {
  (void)ctx;
  (void)rect;
}

void graphics_fill_oval(GContext *ctx, GRect rect, GOvalScaleMode scale_mode) {
  (void)ctx;
  (void)rect;
  (void)scale_mode;
}

void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bitmap, const GRect *rect) {
  (void)ctx;
  (void)bitmap;
  s_drawn_icon_rect = *rect;
}

uint64_t graphics_get_ticks(void) {
  return 0;
}

static void prv_reset(void) {
  s_left_handed = false;
  s_task = PebbleTask_App;
  s_sdk_type = ProcessAppSDKType_System;
}

PBL_TEST_SETUP(action_bar_layer) {
  prv_reset();
}

PBL_TEST_TEARDOWN(action_bar_layer) {
  prv_reset();
}

static int16_t prv_add_and_get_x(void) {
  Window window = {};
  layer_init(&window.layer, &GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  ActionBarLayer bar;
  action_bar_layer_init(&bar);
  action_bar_layer_add_to_window(&bar, &window);
  const int16_t x = bar.layer.frame.origin.x;
  action_bar_layer_deinit(&bar);
  layer_deinit(&window.layer);
  return x;
}

PBL_TEST(action_bar_layer, system_app_stays_right_when_not_left_handed) {
  pbl_test_assert(action_bar_layer_is_on_right());
  pbl_test_assert_eq(prv_add_and_get_x(), PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
  pbl_test_assert_eq(action_bar_layer_get_content_origin_x(), 0);
}

PBL_TEST(action_bar_layer, system_app_moves_left_when_left_handed) {
  s_left_handed = true;
  pbl_test_assert(!action_bar_layer_is_on_right());
  pbl_test_assert_eq(prv_add_and_get_x(), 0);
  pbl_test_assert_eq(action_bar_layer_get_content_origin_x(), ACTION_BAR_WIDTH);
}

PBL_TEST(action_bar_layer, third_party_app_stays_right_when_left_handed) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  pbl_test_assert(action_bar_layer_is_on_right());
  pbl_test_assert_eq(prv_add_and_get_x(), PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
}

PBL_TEST(action_bar_layer, system_ui_moves_left_when_left_handed) {
  s_left_handed = true;
  s_task = PebbleTask_Main;
  s_sdk_type = ProcessAppSDKType_4x;
  pbl_test_assert(!action_bar_layer_is_on_right());
  pbl_test_assert_eq(prv_add_and_get_x(), 0);
}

PBL_TEST(action_bar_layer, inset_bounds_shifts_origin_when_on_left) {
  s_left_handed = true;
  const GRect inset =
      action_bar_layer_preferred_inset_bounds(GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  pbl_test_assert_eq(inset.origin.x, ACTION_BAR_WIDTH);
  pbl_test_assert_eq(inset.size.w, PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
}

PBL_TEST(action_bar_layer, attached_bar_keeps_drawing_side_after_pref_change) {
  s_left_handed = true;
  Window window = {};
  layer_init(&window.layer, &GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  ActionBarLayer bar;
  action_bar_layer_init(&bar);
  action_bar_layer_add_to_window(&bar, &window);
  GBitmap icon = {.bounds = GRect(0, 0, 10, 10)};
  bar.icons[0] = &icon;
  bar.is_highlighted = 1;
  bar.animation[0] = ActionBarLayerIconPressAnimationMoveLeft;
  GContext ctx = {};
  bar.layer.update_proc(&bar.layer, &ctx);
  const int16_t before = s_drawn_icon_rect.origin.x;

  s_left_handed = false;
  GRect sliding_frame = bar.layer.frame;
  sliding_frame.origin.x = -1;
  layer_set_frame(&bar.layer, &sliding_frame);
  bar.layer.update_proc(&bar.layer, &ctx);
  pbl_test_assert_eq(s_drawn_icon_rect.origin.x, before);

  action_bar_layer_add_to_window(&bar, &window);
  pbl_test_assert_eq(bar.layer.frame.origin.x, PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
  bar.layer.update_proc(&bar.layer, &ctx);
  pbl_test_assert(s_drawn_icon_rect.origin.x < before);
  action_bar_layer_deinit(&bar);
  layer_deinit(&window.layer);
}

typedef struct {
  Window window;
  ActionBarLayer bar;
} BarFixture;

static void prv_fixture_init(BarFixture *f, GRect window_bounds) {
  *f = (BarFixture){};
  layer_init(&f->window.layer, &window_bounds);
  action_bar_layer_init(&f->bar);
}

static void prv_fixture_deinit(BarFixture *f) {
  action_bar_layer_deinit(&f->bar);
  layer_deinit(&f->window.layer);
}

PBL_TEST(action_bar_layer, third_party_bar_moves_left_when_opted_in) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_set_follows_orientation(&f.bar, true);
  pbl_test_assert(action_bar_layer_is_on_left(&f.bar));
  action_bar_layer_add_to_window(&f.bar, &f.window);
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, 0);
  pbl_test_assert(action_bar_layer_is_on_left(&f.bar));
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, third_party_opt_in_stays_right_when_not_left_handed) {
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_set_follows_orientation(&f.bar, true);
  action_bar_layer_add_to_window(&f.bar, &f.window);
  pbl_test_assert(!action_bar_layer_is_on_left(&f.bar));
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, third_party_bar_stays_right_without_opt_in) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_add_to_window(&f.bar, &f.window);
  pbl_test_assert(!action_bar_layer_is_on_left(&f.bar));
  const GRect inset =
      action_bar_layer_inset_bounds(&f.bar, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  pbl_test_assert_eq(inset.origin.x, 0);
  pbl_test_assert_eq(inset.size.w, PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, opt_in_is_per_bar) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture a;
  BarFixture b;
  prv_fixture_init(&a, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  prv_fixture_init(&b, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_set_follows_orientation(&a.bar, true);
  action_bar_layer_add_to_window(&a.bar, &a.window);
  action_bar_layer_add_to_window(&b.bar, &b.window);
  pbl_test_assert(action_bar_layer_is_on_left(&a.bar));
  pbl_test_assert(!action_bar_layer_is_on_left(&b.bar));
  // Third-party bar-less queries keep the right-edge default.
  pbl_test_assert(action_bar_layer_is_on_right());
  prv_fixture_deinit(&a);
  prv_fixture_deinit(&b);
}

PBL_TEST(action_bar_layer, toggling_attached_bar_moves_it) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_add_to_window(&f.bar, &f.window);
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);

  GBitmap icon = {.bounds = GRect(0, 0, 10, 10)};
  f.bar.icons[0] = &icon;
  f.bar.is_highlighted = 1;
  f.bar.animation[0] = ActionBarLayerIconPressAnimationMoveLeft;
  GContext ctx = {};
  f.bar.layer.update_proc(&f.bar.layer, &ctx);
  const int16_t icon_x_right = s_drawn_icon_rect.origin.x;

  action_bar_layer_set_follows_orientation(&f.bar, true);
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, 0);
  pbl_test_assert(action_bar_layer_is_on_left(&f.bar));
  // MoveLeft now presses toward the content, which is to the right.
  f.bar.layer.update_proc(&f.bar.layer, &ctx);
  pbl_test_assert(s_drawn_icon_rect.origin.x > icon_x_right);

  action_bar_layer_set_follows_orientation(&f.bar, false);
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH);
  pbl_test_assert(!action_bar_layer_is_on_left(&f.bar));
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, attached_bar_keeps_side_after_pref_change) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_set_follows_orientation(&f.bar, true);
  action_bar_layer_add_to_window(&f.bar, &f.window);
  s_left_handed = false;
  pbl_test_assert(action_bar_layer_is_on_left(&f.bar));
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, 0);
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, system_bar_follows_orientation_without_opt_in) {
  s_left_handed = true;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_set_follows_orientation(&f.bar, false);
  pbl_test_assert(action_bar_layer_is_on_left(&f.bar));
  action_bar_layer_add_to_window(&f.bar, &f.window);
  pbl_test_assert_eq(f.bar.layer.frame.origin.x, 0);
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, inset_bounds_follows_bar_side) {
  s_left_handed = true;
  s_sdk_type = ProcessAppSDKType_4x;
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_set_follows_orientation(&f.bar, true);
  action_bar_layer_add_to_window(&f.bar, &f.window);
  const GRect bounds = GRect(7, 11, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  GRect inset = action_bar_layer_inset_bounds(&f.bar, bounds);
  pbl_test_assert_eq(inset.origin.x, bounds.origin.x + ACTION_BAR_WIDTH);
  pbl_test_assert_eq(inset.origin.y, bounds.origin.y);
  pbl_test_assert_eq(inset.size.w, bounds.size.w - ACTION_BAR_WIDTH);

  action_bar_layer_set_follows_orientation(&f.bar, false);
  inset = action_bar_layer_inset_bounds(&f.bar, bounds);
  pbl_test_assert_eq(inset.origin.x, bounds.origin.x);
  pbl_test_assert_eq(inset.size.w, bounds.size.w - ACTION_BAR_WIDTH);
  prv_fixture_deinit(&f);
}

PBL_TEST(action_bar_layer, removal_clears_the_pressed_button) {
  BarFixture f;
  prv_fixture_init(&f, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  action_bar_layer_add_to_window(&f.bar, &f.window);
  f.bar.is_highlighted = 1;
  action_bar_layer_remove_from_window(&f.bar);
  pbl_test_assert_eq(f.bar.is_highlighted, 0);
  prv_fixture_deinit(&f);
}
