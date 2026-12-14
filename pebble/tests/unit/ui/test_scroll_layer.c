/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/ui/scroll_layer.h>
#include <pebble/graphics/ui/window.h>

// Stubs
////////////////////////////////////

#define DEFAULT_SCROLL_HEIGHT 32

// Stubs
////////////////////////////////////
static GRect s_graphics_draw_bitmap_in_rect__rect = GRectZero;

void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *src_bitmap, const GRect *rect) {
  s_graphics_draw_bitmap_in_rect__rect = *rect;
}
bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  return false;
}
void window_schedule_render(struct Window *window) {
}
void window_set_click_config_provider_with_context(struct Window *window,
                                                   ClickConfigProvider click_config_provider,
                                                   void *context) {
}
void window_set_click_context(ButtonId button_id, void *context) {
}
void window_single_repeating_click_subscribe(ButtonId button_id, uint16_t repeat_interval_ms,
                                             ClickHandler handler) {
}

// Internal definitions
////////////////////////////////////
extern bool prv_scroll_layer_is_paging_enabled(ScrollLayer *scroll_layer);
extern void prv_scroll_layer_set_content_offset_internal(ScrollLayer *scroll_layer, GPoint offset);
extern uint16_t prv_scroll_layer_get_paging_height(ScrollLayer *scroll_layer);

// Setup
////////////////////////////////////

PBL_TEST_SETUP(scroll_layer) {
}
PBL_TEST_TEARDOWN(scroll_layer) {
}

// Tests
////////////////////////////////////

PBL_TEST(scroll_layer, enable_paging) {
  GRect scroll_bounds = GRect(0, 0, 180, 180);
  ScrollLayer *scroll_layer = scroll_layer_create(scroll_bounds);

  // Verify paging is disabled by default
  pbl_test_assert(!prv_scroll_layer_is_paging_enabled(scroll_layer));
  // Verify shadow_layer is not hidden when paging disabled
  pbl_test_assert(!scroll_layer_get_shadow_hidden(scroll_layer));

  scroll_layer_set_paging(scroll_layer, true);

  // Verify paging is enabled
  pbl_test_assert(prv_scroll_layer_is_paging_enabled(scroll_layer));
  // Verify shadow_layer is hidden now that paging enabled
  pbl_test_assert(scroll_layer_get_shadow_hidden(scroll_layer));

  // verify disable paging works
  scroll_layer_set_paging(scroll_layer, false);
  pbl_test_assert(!prv_scroll_layer_is_paging_enabled(scroll_layer));
  // verify shadow layer is hidden on paging disabled
  pbl_test_assert(scroll_layer_get_shadow_hidden(scroll_layer));
}

PBL_TEST(scroll_layer, paging_vs_shadow_bits) {
  ScrollLayer *scroll_layer = scroll_layer_create(GRect(0, 0, 180, 180));

  // Validate that paging_disabled is same position as shadow clips
  scroll_layer->shadow_sublayer.clips = true;
  pbl_test_assert(scroll_layer->paging.paging_disabled);
  pbl_test_assert(!scroll_layer->paging.shadow_hidden);

  scroll_layer->shadow_sublayer.clips = false;
  pbl_test_assert(!scroll_layer->paging.paging_disabled);
  pbl_test_assert(!scroll_layer->paging.shadow_hidden);

  // Validate that shadow_hidden is same position as layer hidden in shadow sublayer
  scroll_layer->shadow_sublayer.hidden = true;
  pbl_test_assert(!scroll_layer->paging.paging_disabled);
  pbl_test_assert(scroll_layer->paging.shadow_hidden);

  scroll_layer->shadow_sublayer.hidden = false;
  pbl_test_assert(!scroll_layer->paging.paging_disabled);
  pbl_test_assert(!scroll_layer->paging.shadow_hidden);
}

PBL_TEST(scroll_layer, scrolling) {
  GRect scroll_bounds = GRect(0, 0, 180, 180);
  ScrollLayer *scroll_layer = scroll_layer_create(scroll_bounds);

  GSize content_size = GSize(180, 2000);
  scroll_layer_set_content_size(scroll_layer, content_size);

  int32_t scroll_height = DEFAULT_SCROLL_HEIGHT;

  int32_t offset = 0;

  for (offset = 0; offset < content_size.h - scroll_bounds.size.h; offset += scroll_height) {
    // scroll offset for scroll down is negative, so invert offset.y
    pbl_test_assert_eq(offset, -((int32_t)scroll_layer_get_content_offset(scroll_layer).y));
    scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
  }

  // can only scroll to content offset == content_size.h - bounds.size.h
  // so the last scroll from the above loop is expected to have stopped short
  pbl_test_assert(offset > -((int32_t)scroll_layer_get_content_offset(scroll_layer).y));
}

PBL_TEST(scroll_layer, paging_with_scroll) {
  ScrollLayer *scroll_layer = scroll_layer_create(GRect(0, 0, 180, 180));
  int16_t page_height = 0;

  page_height = scroll_layer->layer.frame.size.h;
  scroll_layer_set_paging(scroll_layer, true);
  pbl_test_assert_eq(page_height, prv_scroll_layer_get_paging_height(scroll_layer));

  // paging should force < page_height offsets to ceil of modulo page height
  scroll_layer_set_content_size(scroll_layer, GSize(180, 2000));
  scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
  // scroll offset for scroll down is negative, so invert offset.y
  pbl_test_assert_eq(page_height, -((int32_t)scroll_layer_get_content_offset(scroll_layer).y));
}

PBL_TEST(scroll_layer, paging_last_pages_content) {
  uint16_t page_height = 86;
  ScrollLayer *scroll_layer = scroll_layer_create(GRect(0, 0, 180, page_height));

  // validate enable paging works for paging height
  scroll_layer_set_paging(scroll_layer, true);
  pbl_test_assert_eq(page_height, prv_scroll_layer_get_paging_height(scroll_layer));

  int pages = 2;
  int offset = 0;
  // setup content size to be slightly more than 2 pages
  GSize content_size = GSize(180, page_height * pages + 10);
  scroll_layer_set_content_size(scroll_layer, content_size);

  // paging should force full contents of last page to show
  // so content size rounded up to the next modulo of page_height
  pbl_test_assert_eq(offset, -scroll_layer_get_content_offset(scroll_layer).y);

  scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
  offset += page_height;
  pbl_test_assert_eq(offset, -scroll_layer_get_content_offset(scroll_layer).y);

  // we expect to scroll to the end of content padded to the last full page
  scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
  offset += page_height;
  pbl_test_assert_eq(offset, -scroll_layer_get_content_offset(scroll_layer).y);
  pbl_test_assert_eq(page_height * pages, -scroll_layer_get_content_offset(scroll_layer).y);

  // once the last full page of content has been displayed
  // another scroll down shouldn't advance the offset
  scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
  pbl_test_assert_eq(page_height * pages, -scroll_layer_get_content_offset(scroll_layer).y);
}

PBL_TEST(scroll_layer, fullscreen_paging) {
  GRect scroll_bounds = GRect(0, 0, 180, 180);
  ScrollLayer *scroll_layer = scroll_layer_create(scroll_bounds);

  int16_t page_height = scroll_bounds.size.h;
  scroll_layer_set_paging(scroll_layer, true);
  pbl_test_assert_eq(page_height, prv_scroll_layer_get_paging_height(scroll_layer));

  int pages = 22;
  int offset = 0;
  // setup content size to be slightly more than the pages
  GSize content_size = GSize(scroll_bounds.size.w, page_height * pages + 24);
  scroll_layer_set_content_size(scroll_layer, content_size);

  // paging should force full contents of last page to show
  // so content size rounded up to the next modulo of page_height
  pbl_test_assert_eq(offset, -scroll_layer_get_content_offset(scroll_layer).y);

  // we expect to scroll to the end of content padded to the last full page
  for (int i = 0; i < pages; i++) {
    scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
    offset += page_height;
    pbl_test_assert_eq(offset, -scroll_layer_get_content_offset(scroll_layer).y);
  }

  // once the last full page of content has been displayed
  // another scroll down shouldn't advance the offset
  scroll_layer_scroll(scroll_layer, ScrollDirectionDown, false);
  pbl_test_assert_eq(page_height * pages, -scroll_layer_get_content_offset(scroll_layer).y);
}
