/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <applib/pbl_std/timelocal.h>
#include <applib/ui/day_picker.h>
#include <applib/ui/menu_layer.h>
#include <applib/ui/window.h>
#include <clar.h>

// Fakes capturing what the picker hands to its menu layer and window stack.

#define MAX_WINDOWS 4

static MenuLayerCallbacks s_callbacks;
static void *s_callback_context;
static MenuIndex s_selected_index;
static void *s_user_data[MAX_WINDOWS];
static int s_num_user_data;
static int s_num_results;
static DayPickerResult s_result;

void menu_layer_set_callbacks(MenuLayer *menu_layer, void *callback_context,
                              const MenuLayerCallbacks *callbacks) {
  s_callbacks = *callbacks;
  s_callback_context = callback_context;
}

void menu_layer_set_selected_index(MenuLayer *menu_layer, MenuIndex index,
                                   MenuRowAlign scroll_align, bool animated) {
  s_selected_index = index;
}

void window_set_user_data(Window *window, void *data) {
  cl_assert(s_num_user_data < MAX_WINDOWS);
  s_user_data[s_num_user_data++] = data;
}

// Stubs for what the default stubs do not cover.

void window_init(Window *window, const char *debug_name) {
}

void *window_get_user_data(const Window *window) {
  return nullptr;
}

int16_t menu_cell_small_cell_height(void) {
  return 0;
}

void menu_cell_basic_draw_icon_right(GContext *ctx, const Layer *cell_layer, const char *title,
                                     const char *subtitle, GBitmap *icon) {
}

void menu_layer_set_highlight_colors(MenuLayer *menu_layer, GColor background, GColor foreground) {
}

void menu_layer_set_scroll_wrap_around(MenuLayer *menu_layer, bool scroll_wrap_around) {
}

void menu_layer_set_scroll_vibe_on_wrap(MenuLayer *menu_layer, bool scroll_vibe_on_wrap) {
}

void menu_layer_set_scroll_vibe_on_blocked(MenuLayer *menu_layer, bool scroll_vibe_on_blocked) {
}

bool gbitmap_init_with_resource(GBitmap *bitmap, uint32_t resource_id) {
  return true;
}

void gbitmap_deinit(GBitmap *bitmap) {
}

void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bitmap, const GRect *rect) {
}

const struct lc_time_T *time_locale_get(void) {
  return nullptr;
}

static void prv_result_callback(DayPickerResult result, void *context) {
  s_result = result;
  s_num_results++;
}

void test_day_picker__initialize(void) {
  s_callbacks = (MenuLayerCallbacks){};
  s_callback_context = nullptr;
  s_selected_index = (MenuIndex){};
  s_num_user_data = 0;
  s_num_results = 0;
  s_result = (DayPickerResult){};
}

void test_day_picker__cleanup(void) {
  // The window stack is faked, so the windows are never unloaded.
  for (int i = 0; i < s_num_user_data; ++i) {
    free(s_user_data[i]);
  }
}

static void prv_push(bool allow_once, DayPickerKind initial) {
  day_picker_push((DayPickerConfig){.initial = {.kind = initial}, .allow_once = allow_once},
                  prv_result_callback, nullptr);
}

static uint16_t prv_num_rows(void) {
  return s_callbacks.get_num_rows(nullptr, 0, s_callback_context);
}

static DayPickerKind prv_select_row(uint16_t row) {
  const int num_results = s_num_results;
  s_callbacks.select_click(nullptr, &(MenuIndex){.row = row}, s_callback_context);
  cl_assert_equal_i(s_num_results, num_results + 1);
  return s_result.kind;
}

void test_day_picker__repeating_only(void) {
  prv_push(false, DayPickerKindEveryday);
  cl_assert_equal_i(prv_num_rows(), 4);
  cl_assert_equal_i(prv_select_row(0), DayPickerKindEveryday);
  cl_assert_equal_i(prv_select_row(1), DayPickerKindWeekdays);
  cl_assert_equal_i(prv_select_row(2), DayPickerKindWeekends);
}

void test_day_picker__one_time_kinds_first(void) {
  prv_push(true, DayPickerKindEveryday);
  cl_assert_equal_i(prv_num_rows(), 6);
  cl_assert_equal_i(prv_select_row(0), DayPickerKindJustOnce);
  cl_assert_equal_i(prv_select_row(1), DayPickerKindJustOnceThenDelete);
  cl_assert_equal_i(prv_select_row(2), DayPickerKindEveryday);
  cl_assert_equal_i(prv_select_row(3), DayPickerKindWeekdays);
  cl_assert_equal_i(prv_select_row(4), DayPickerKindWeekends);
}

void test_day_picker__custom_opens_custom_picker(void) {
  prv_push(true, DayPickerKindEveryday);
  s_callbacks.select_click(nullptr, &(MenuIndex){.row = 5}, s_callback_context);
  cl_assert_equal_i(s_num_results, 0);
  cl_assert_equal_i(s_num_user_data, 2);
}

void test_day_picker__initial_selection(void) {
  prv_push(true, DayPickerKindJustOnceThenDelete);
  cl_assert_equal_i(s_selected_index.row, 1);

  prv_push(true, DayPickerKindWeekends);
  cl_assert_equal_i(s_selected_index.row, 4);

  // One-time kinds are not offered, so fall back to the first row.
  prv_push(false, DayPickerKindJustOnceThenDelete);
  cl_assert_equal_i(s_selected_index.row, 0);

  prv_push(false, DayPickerKindWeekends);
  cl_assert_equal_i(s_selected_index.row, 2);
}
