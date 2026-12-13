/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/graphics/ui/scroll_layer.h>
#include <pebble_asserts.h>
#include <subsys/graphics/ui/text_layer_flow.h>

// Stubs
/////////////////////
#include <stubs_app_state.h>

void graphics_context_set_fill_color(GContext *ctx, GColor color) {
}
void graphics_context_set_text_color(GContext *ctx, GColor color) {
}

// Fakes
////////////////////////

Layer *scroll_layer_is_instance_value;
bool scroll_layer_is_instance(const Layer *layer) {
  return scroll_layer_is_instance_value == layer;
}

TextLayer text_layer;
Window window;

PBL_TEST_SETUP(text_layer_flow) {
  window = (Window){.layer.window = &window};
  text_layer_init(&text_layer, &GRect(10, 20, 30, 40));
  text_layer.layer.window = &window;
  scroll_layer_is_instance_value = nullptr;
}

PBL_TEST_TEARDOWN(text_layer_flow) {
}

PBL_TEST(text_layer_flow, return_value_handling) {
  GPoint origin;
  GRect page;
  pbl_test_assert(false == text_layer_calc_text_flow_paging_values(&text_layer, &origin, &page));
  layer_add_child(&window.layer, &text_layer.layer);
  pbl_test_assert(true == text_layer_calc_text_flow_paging_values(&text_layer, &origin, &page));
  pbl_test_assert(true == text_layer_calc_text_flow_paging_values(&text_layer, &origin, nullptr));
  pbl_test_assert(true == text_layer_calc_text_flow_paging_values(&text_layer, nullptr, &page));
  pbl_test_assert(true == text_layer_calc_text_flow_paging_values(&text_layer, nullptr, nullptr));
  pbl_test_assert(false == text_layer_calc_text_flow_paging_values(nullptr, nullptr, nullptr));

  pbl_test_assert_gpoint_eq(origin, text_layer.layer.frame.origin);
  pbl_test_assert_gpoint_eq(page.origin, origin);
  pbl_test_assert_gsize_eq(
      page.size, GSize(text_layer.layer.frame.size.w, TEXT_LAYER_FLOW_DEFAULT_PAGING_HEIGHT));
}

PBL_TEST(text_layer_flow, paging_container) {
  Layer container;
  layer_init(&container, &GRect(30, 40, 100, 10));
  layer_add_child(&window.layer, &container);
  layer_add_child(&container, &text_layer.layer);

  GPoint origin;
  GRect page;
  scroll_layer_is_instance_value = nullptr;
  pbl_test_assert(true == text_layer_calc_text_flow_paging_values(&text_layer, &origin, &page));

  // text_layer's absolute coordinate as
  pbl_test_assert_gpoint_eq(origin, GPoint(40, 60));
  // text_layer's absolute coordinate as there's no container
  pbl_test_assert_gpoint_eq(page.origin, GPoint(40, 60));
  pbl_test_assert_gsize_eq(page.size, GSize(30, TEXT_LAYER_FLOW_DEFAULT_PAGING_HEIGHT));

  scroll_layer_is_instance_value = &container;
  pbl_test_assert(true == text_layer_calc_text_flow_paging_values(&text_layer, &origin, &page));

  pbl_test_assert_gpoint_eq(origin, GPoint(40, 60));
  // containers's absolute coordinate
  pbl_test_assert_gpoint_eq(page.origin, GPoint(30, 40));
  pbl_test_assert_gsize_eq(page.size, GSize(100, 10));
}

PBL_TEST(text_layer_flow, no_overflow_on_default_page_height) {
  // first, make sure that grect_max_y itself overflows
  pbl_test_assert(grect_get_max_y(&(GRect){.origin.y = 1, .size.h = INT16_MAX}) < 0);

  text_layer.layer.frame.origin.y = 1;
  layer_add_child(&window.layer, &text_layer.layer);

  GPoint origin;
  GRect page;
  pbl_test_assert(text_layer_calc_text_flow_paging_values(&text_layer, &origin, &page));
  pbl_test_assert_eq(page.origin.y, text_layer.layer.frame.origin.y);

  // must not overflow
  pbl_test_assert(grect_get_max_y(&page) > 0);
}
