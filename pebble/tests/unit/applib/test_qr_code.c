/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/qr_code.h>
#include <util.h>

// Helper Functions
////////////////////////////////////
#include <8bit/test_framebuffer.h>
#include <test_graphics.h>

// Stubs
////////////////////////////////////
#include <graphics_common_stubs.h>

#define MAX_DATA_LEN 1274

static FrameBuffer *s_fb;
static GContext s_ctx;
static uint8_t s_data[MAX_DATA_LEN];

PBL_TEST_SETUP(qr_code) {
  uint32_t x = 0x12345678;

  for (size_t i = 0; i < MAX_DATA_LEN; i++) {
    x = x * 1103515245 + 12345;
    s_data[i] = x >> 16;
  }

  s_fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_graphics_context_init(&s_ctx, s_fb);
  setup_test_aa_sw(&s_ctx, s_fb, GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT),
                   GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT), false, 1);
  graphics_context_set_fill_color(&s_ctx, GColorRed);
  graphics_fill_rect(&s_ctx, &GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
}

PBL_TEST_TEARDOWN(qr_code) {
  free(s_fb);
}

static void prv_render(size_t len, QRCodeECC ecc) {
  QRCode *qr_code = qr_code_create(GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));

  pbl_test_assert(qr_code != nullptr);
  qr_code_set_data(qr_code, s_data, len);
  qr_code_set_ecc(qr_code, ecc);
  layer_render_tree(&qr_code->layer, &s_ctx);
  qr_code_destroy(qr_code);
}

PBL_TEST(qr_code, short_low) {
  prv_render(17, QRCodeECCLow);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(qr_code, medium_medium) {
  prv_render(106, QRCodeECCMedium);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(qr_code, boundary_quartile) {
  prv_render(152, QRCodeECCQuartile);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(qr_code, long_high) {
  prv_render(1273, QRCodeECCHigh);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(qr_code, over_capacity) {
  uint8_t *before = malloc(FRAMEBUFFER_SIZE_BYTES);

  pbl_test_assert(before != nullptr);
  memcpy(before, s_fb->buffer, FRAMEBUFFER_SIZE_BYTES);
  prv_render(1274, QRCodeECCHigh);
  pbl_test_assert_mem_eq(s_fb->buffer, before, FRAMEBUFFER_SIZE_BYTES);
  free(before);
}
