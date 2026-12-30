/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/graphics/ui/text_layer.h>

// Stubs
/////////////////////
#include <stubs_app_state.h>

GFont fonts_get_system_font(const char *font_key) {
  return nullptr;
}

void graphics_context_set_fill_color(GContext *ctx, GColor color) {
}
void graphics_context_set_text_color(GContext *ctx, GColor color) {
}

// Fakes
////////////////////////

#define MOCKED_CREATED_LAYOUT (GTextLayoutCacheRef)123456
void graphics_text_layout_cache_init(GTextLayoutCacheRef *layout_cache) {
  *layout_cache = MOCKED_CREATED_LAYOUT;
}

void graphics_text_layout_cache_deinit(GTextLayoutCacheRef *layout_cache) {
}
void graphics_text_layout_set_line_spacing_delta(GTextLayoutCacheRef layout, int16_t delta) {
}

int16_t graphics_text_layout_get_line_spacing_delta(const GTextLayoutCacheRef layout) {
  return 0;
}

GSize graphics_text_layout_get_max_used_size(GContext *ctx, const char *text, GFont const font,
                                             const GRect box, const GTextOverflowMode overflow_mode,
                                             const GTextAlignment alignment,
                                             GTextLayoutCacheRef layout) {
  return GSizeZero;
}

typedef struct {
  struct {
    GTextLayoutCacheRef layout;
  } disable_text_flow;
  struct {
    GTextLayoutCacheRef layout;
    uint8_t inset;
  } enable_text_flow;
  struct {
    GTextLayoutCacheRef layout;
  } disable_paging;
  struct {
    GTextLayoutCacheRef layout;
    GPoint origin;
    GRect paging;
  } enable_paging;
} MockValues;

static MockValues s_actual;

void graphics_text_attributes_restore_default_text_flow(GTextLayoutCacheRef layout) {
  s_actual.disable_text_flow.layout = layout;
}

void graphics_text_attributes_enable_screen_text_flow(GTextLayoutCacheRef layout, uint8_t inset) {
  s_actual.enable_text_flow.layout = layout;
  s_actual.enable_text_flow.inset = inset;
}

void graphics_text_attributes_restore_default_paging(GTextLayoutCacheRef layout) {
  s_actual.disable_paging.layout = layout;
}

void graphics_text_attributes_enable_paging(GTextLayoutCacheRef layout,
                                            GPoint content_origin_on_screen,
                                            GRect paging_on_screen) {
  s_actual.enable_paging.layout = layout;
  s_actual.enable_paging.origin = content_origin_on_screen;
  s_actual.enable_paging.paging = paging_on_screen;
}

#define MOCKED_PAGING_ORIGIN GPoint(1, 2)
#define MOCKED_PAGING_PAGE   GRect(3, 4, 5, 6)
bool s_text_layer_calc_text_flow_paging_values_result;
bool text_layer_calc_text_flow_paging_values(const TextLayer *text_layer,
                                             GPoint *content_origin_on_screen,
                                             GRect *page_rect_on_screen) {
  *content_origin_on_screen = MOCKED_PAGING_ORIGIN;
  *page_rect_on_screen = MOCKED_PAGING_PAGE;
  return s_text_layer_calc_text_flow_paging_values_result;
}

// Tests
//////////////////////

#define pbl_test_assert_mocks_called(expected)                                                    \
  do {                                                                                            \
    pbl_test_assert_ptr_eq((expected).disable_text_flow.layout,                                   \
                           s_actual.disable_text_flow.layout);                                    \
    pbl_test_assert_ptr_eq((expected).enable_text_flow.layout, s_actual.enable_text_flow.layout); \
    pbl_test_assert_eq((expected).enable_text_flow.inset, s_actual.enable_text_flow.inset);       \
    pbl_test_assert_ptr_eq((expected).disable_paging.layout, s_actual.disable_paging.layout);     \
    pbl_test_assert_ptr_eq((expected).enable_paging.layout, s_actual.enable_paging.layout);       \
    pbl_test_assert_eq((expected).enable_paging.origin.x, s_actual.enable_paging.origin.x);       \
    pbl_test_assert_eq((expected).enable_paging.origin.y, s_actual.enable_paging.origin.y);       \
    pbl_test_assert_eq((expected).enable_paging.paging.origin.x,                                  \
                       s_actual.enable_paging.paging.origin.x);                                   \
    pbl_test_assert_eq((expected).enable_paging.paging.origin.y,                                  \
                       s_actual.enable_paging.paging.origin.y);                                   \
    pbl_test_assert_eq((expected).enable_paging.paging.size.w,                                    \
                       s_actual.enable_paging.paging.size.w);                                     \
    pbl_test_assert_eq((expected).enable_paging.paging.size.h,                                    \
                       s_actual.enable_paging.paging.size.h);                                     \
  } while (0)

Window window;
TextLayer text_layer;

PBL_TEST_SETUP(text_layer) {
  s_actual = (MockValues){};
  window = (Window){};
  text_layer_init(&text_layer, &GRect(10, 20, 30, 40));
  s_text_layer_calc_text_flow_paging_values_result = true;
}

PBL_TEST_TEARDOWN(text_layer) {
}

PBL_TEST(text_layer, enable_text_flow_does_nothing_outside_view_hierarchy) {
  text_layer_enable_screen_text_flow_and_paging(&text_layer, 8);
  // nothing called
  pbl_test_assert_mocks_called((MockValues){});
  pbl_test_assert(text_layer.layout_cache == nullptr);
}

PBL_TEST(text_layer, enable_text_flow) {
  text_layer.layer.window = &window;
  text_layer_enable_screen_text_flow_and_paging(&text_layer, 8);

  pbl_test_assert_mocks_called(((MockValues){
    .enable_text_flow.layout = text_layer.layout_cache,
    .enable_text_flow.inset = 8,
    .enable_paging.layout = text_layer.layout_cache,
    .enable_paging.origin = MOCKED_PAGING_ORIGIN,
    .enable_paging.paging = MOCKED_PAGING_PAGE,
  }));
  pbl_test_assert(text_layer.layout_cache == MOCKED_CREATED_LAYOUT);
}

PBL_TEST(text_layer, enable_text_flow_requires_successful_calc_for_paging) {
  text_layer.layer.window = &window;
  s_text_layer_calc_text_flow_paging_values_result = false;
  text_layer_enable_screen_text_flow_and_paging(&text_layer, 8);
  pbl_test_assert_mocks_called(((MockValues){
    .enable_text_flow.layout = text_layer.layout_cache,
    .enable_text_flow.inset = 8,
  }));
  pbl_test_assert(text_layer.layout_cache == MOCKED_CREATED_LAYOUT);
}

PBL_TEST(text_layer, disable_text_flow) {
  text_layer.layout_cache = MOCKED_CREATED_LAYOUT;
  text_layer_restore_default_text_flow_and_paging(&text_layer);
  pbl_test_assert_mocks_called(((MockValues){
    .disable_paging.layout = text_layer.layout_cache,
    .disable_text_flow.layout = text_layer.layout_cache,
  }));
}
