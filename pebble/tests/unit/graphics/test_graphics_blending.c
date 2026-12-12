/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/gtypes.h>

const int FrameBuffer_MaxX = 144;
const int FrameBuffer_MaxY = 85;

// stubs
bool gbitmap_init_with_png_data(GBitmap *bitmap, const uint8_t *data, size_t data_size) {
  return false;
}
bool gbitmap_png_data_is_png(const uint8_t *data, size_t data_size) {
  return false;
}

void cos_lookup() {
}
void sin_lookup() {
}
void framebuffer_dirty_all() {
}
void framebuffer_mark_dirty_rect() {
}
void graphics_circle_draw_quadrant(GContext *ctx, int x0, int y0, uint16_t radius,
                                   GCornerMask quadrant) {
}
void graphics_circle_quadrant_draw_1px_non_aa(GContext *ctx, GPoint p, uint16_t radius,
                                              GCornerMask quadrant) {
}
void graphics_internal_circle_quadrant_fill_aa(GContext *ctx, GPoint p, uint16_t radius,
                                               GCornerMask quadrant) {
}
void graphics_circle_quadrant_draw(GContext *ctx, GPoint p, uint16_t radius, GCornerMask quadrant) {
}
void graphics_circle_quadrant_fill_non_aa(GContext *ctx, GPoint p, uint16_t radius,
                                          GCornerMask quadrant) {
}
void sys_get_current_resource_num() {
}
void sys_resource_read_only_bytes() {
}
void sys_resource_load_range() {
}
void sys_resource_size() {
}
int32_t integer_sqrt(int64_t x) {
  return 0;
}

GBitmap framebuffer_get_as_bitmap(FrameBuffer *fb, const GSize *size) {
  return (GBitmap){
    .addr = fb,
    .row_size_bytes = FrameBuffer_MaxX,
    .info = (BitmapInfo){.format = GBitmapFormat8Bit, .version = GBITMAP_VERSION_CURRENT},
    .bounds = (GRect){{0, 0}, {FrameBuffer_MaxX, FrameBuffer_MaxY}},
  };
}

// tests
PBL_TEST(graphics_blending, closest_opaque) {
  pbl_test_assert_eq(GColorRedARGB8, gcolor_closest_opaque((GColor8){.a = 3, .r = 3}).argb);
  pbl_test_assert_eq(GColorRedARGB8, gcolor_closest_opaque((GColor8){.a = 2, .r = 3}).argb);
  pbl_test_assert_eq(GColorClearARGB8, gcolor_closest_opaque((GColor8){.a = 1, .r = 3}).argb);
  pbl_test_assert_eq(GColorClearARGB8, gcolor_closest_opaque((GColor8){.a = 0, .r = 3}).argb);
}

PBL_TEST(graphics_blending, ctx_text_color_discards_alpha) {
  GContext ctx = {};
  graphics_context_set_text_color(&ctx, (GColor8){.a = 3, .r = 3});
  pbl_test_assert_eq(GColorRedARGB8, ctx.draw_state.text_color.argb);
  graphics_context_set_text_color(&ctx, (GColor8){.a = 2, .r = 3});
  pbl_test_assert_eq(GColorRedARGB8, ctx.draw_state.text_color.argb);
  graphics_context_set_text_color(&ctx, (GColor8){.a = 1, .r = 3});
  pbl_test_assert_eq(GColorClearARGB8, ctx.draw_state.text_color.argb);
  graphics_context_set_text_color(&ctx, (GColor8){.a = 0, .r = 3});
  pbl_test_assert_eq(GColorClearARGB8, ctx.draw_state.text_color.argb);
}

PBL_TEST(graphics_blending, ctx_stroke_color_discards_alpha) {
  GContext ctx = {};
  graphics_context_set_stroke_color(&ctx, (GColor8){.a = 3, .r = 3});
  pbl_test_assert_eq(GColorRedARGB8, ctx.draw_state.stroke_color.argb);
  graphics_context_set_stroke_color(&ctx, (GColor8){.a = 2, .r = 3});
  pbl_test_assert_eq(GColorRedARGB8, ctx.draw_state.stroke_color.argb);
  graphics_context_set_stroke_color(&ctx, (GColor8){.a = 1, .r = 3});
  pbl_test_assert_eq(GColorClearARGB8, ctx.draw_state.stroke_color.argb);
  graphics_context_set_stroke_color(&ctx, (GColor8){.a = 0, .r = 3});
  pbl_test_assert_eq(GColorClearARGB8, ctx.draw_state.stroke_color.argb);
}

PBL_TEST(graphics_blending, ctx_fill_color_discards_alpha) {
  GContext ctx = {};
  graphics_context_set_fill_color(&ctx, (GColor8){.a = 3, .r = 3});
  pbl_test_assert_eq(GColorRedARGB8, ctx.draw_state.fill_color.argb);
  graphics_context_set_fill_color(&ctx, (GColor8){.a = 2, .r = 3});
  pbl_test_assert_eq(GColorRedARGB8, ctx.draw_state.fill_color.argb);
  graphics_context_set_fill_color(&ctx, (GColor8){.a = 1, .r = 3});
  pbl_test_assert_eq(GColorClearARGB8, ctx.draw_state.fill_color.argb);
  graphics_context_set_fill_color(&ctx, (GColor8){.a = 0, .r = 3});
  pbl_test_assert_eq(GColorClearARGB8, ctx.draw_state.fill_color.argb);
}
