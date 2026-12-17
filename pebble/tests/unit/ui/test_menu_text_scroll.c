/* SPDX-FileCopyrightText: 2026 Scott Anderson */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/units.h>

#include <fake_app_timer.h>
#include <fake_pebble_tasks.h>
#include <fake_rtc.h>
#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/ui/layer.h>
#include <pebble/graphics/ui/menu_text_scroll.h>

// Stubs
////////////////////////////////////

FAKE_VOID_FUNC(layer_mark_dirty, Layer *);

static bool s_scroll_allowed;

bool menu_text_scroll_is_allowed(void) {
  return s_scroll_allowed;
}

// Helpers
////////////////////////////////////

static Layer s_content_layer;
static Layer s_row_a;
static Layer s_row_b;

static void prv_set_ms(uint32_t ms) {
  fake_rtc_set_ticks(PBL_DIV_ROUND_UP((uint64_t)ms * PBL_TICK_HZ, PBL_MSEC_PER_SEC));
}

static AppTimer *prv_timer(void) {
  return s_fake_app_timer_head ? (AppTimer *)(uintptr_t)s_fake_app_timer_head->timer_id : nullptr;
}

// Tests
////////////////////////////////////

PBL_TEST_SETUP(menu_text_scroll) {
  fake_app_timer_init();
  RESET_FAKE(layer_mark_dirty);
  s_scroll_allowed = true;
  prv_set_ms(0);
  s_content_layer = (Layer){};
  s_row_a = (Layer){.parent = &s_content_layer, .frame = GRect(0, 0, 200, 40)};
  s_row_b = (Layer){.parent = &s_content_layer, .frame = GRect(0, 40, 200, 40)};
}

PBL_TEST_TEARDOWN(menu_text_scroll) {
  s_scroll_allowed = true;
  menu_text_scroll_layer_deinit(&s_content_layer);
  fake_app_timer_deinit();
}

// 60 px of overflow scrolls for 1 s between 800 ms pauses, then starts over
PBL_TEST(menu_text_scroll, pauses_scrolls_and_loops) {
  const int16_t overflow = 60;
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, overflow), 0);
  prv_set_ms(799);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, overflow), 0);
  prv_set_ms(1300);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, overflow), 30);
  prv_set_ms(1800);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, overflow), overflow);
  prv_set_ms(2590);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, overflow), overflow);
  prv_set_ms(2610);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, overflow), 0);
}

PBL_TEST(menu_text_scroll, new_row_starts_over) {
  prv_set_ms(1300);
  menu_text_scroll_get_offset(&s_row_a, 60);
  prv_set_ms(2000);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_b, 60), 0);
  // Same row with different text also starts over
  prv_set_ms(3000);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_b, 90), 0);
}

PBL_TEST(menu_text_scroll, redraws_until_drawing_stops) {
  menu_text_scroll_get_offset(&s_row_a, 60);
  pbl_test_assert(prv_timer());

  // Still drawing: the timer marks the menu dirty and reschedules
  prv_set_ms(33);
  pbl_test_assert(app_timer_trigger(prv_timer()));
  pbl_test_assert_eq(layer_mark_dirty_fake.call_count, 1);
  pbl_test_assert(prv_timer());

  // The row stopped drawing (e.g. scrolled away or deselected): the timer stops
  prv_set_ms(1000);
  pbl_test_assert(app_timer_trigger(prv_timer()));
  pbl_test_assert_eq(layer_mark_dirty_fake.call_count, 1);
  pbl_test_assert(!prv_timer());
}

PBL_TEST(menu_text_scroll, deinit_cancels_timer) {
  menu_text_scroll_get_offset(&s_row_a, 60);
  pbl_test_assert(prv_timer());

  // Another menu's teardown leaves it alone
  Layer other = {};
  menu_text_scroll_layer_deinit(&other);
  pbl_test_assert(prv_timer());

  menu_text_scroll_layer_deinit(&s_content_layer);
  pbl_test_assert(!prv_timer());
}

// Third-party apps can't access the scroll state
PBL_TEST(menu_text_scroll, not_allowed_leaves_state_alone) {
  s_scroll_allowed = false;
  prv_set_ms(1300);
  pbl_test_assert_eq(menu_text_scroll_get_offset(&s_row_a, 60), 0);
  pbl_test_assert(!prv_timer());

  s_scroll_allowed = true;
  menu_text_scroll_get_offset(&s_row_a, 60);
  s_scroll_allowed = false;
  menu_text_scroll_layer_deinit(&s_content_layer);
  pbl_test_assert(prv_timer());
}
