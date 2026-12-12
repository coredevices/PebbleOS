/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/graphics_context.h>
#include <pebble/applib/graphics/raw_image.h>
#include <pebble/resource/resource.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

#include <support/fixtures/load_test_resources.h>

// Stubs
/////////////////////

// Helper Functions
/////////////////////
#include "../graphics/test_graphics.h"
#include "../graphics/util.h"
#include "fake_pfs.h"

// Setup and Teardown
////////////////////////////////////

static FrameBuffer *fb;
static GTextContext s_ctx;
static FontInfo s_font_info;

static GBitmap *s_dest_bitmap;

PBL_TEST_SETUP(emoji_fonts) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);

  memset(&s_font_info, 0, sizeof(s_font_info));

  resource_init();

  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});

  test_gcontext_init(&s_ctx, fb);
  framebuffer_clear(fb);
}

PBL_TEST_TEARDOWN(emoji_fonts) {
  free(fb);
  fb = nullptr;

  gbitmap_destroy(s_dest_bitmap);
  s_dest_bitmap = nullptr;
}

// Helpers
//////////////////////

static char s_emoji_string[] =
    "😄😃😀😊☺😉😍😘😚😗😙😜😝😛😳😁😔😌😒😞😣😢😂😭😥😪😰😅😓😩😫😨😱"
    "😠😡😤😖😆😋😷😎😴😵😲😟😧😈👿😮😬😐😕😯😶😇😏😑😺😸😻😽😼🙀😿😹😾💩"
    "👍👎👌👊✊✌👋✋👐👆👇👉👈🙌🙏☝👏💛💙💜💚❤💔💗💓💕💖💞💘💋🐥🎉💩🍻🍺"
    "💪🔥🐵🙈→►★🎤🎥📷🎵🎁";

static void prv_render_text(GContext *ctx, const char *text, GFont const font, const GRect *box,
                            const GTextOverflowMode overflow_mode, const GTextAlignment alignment,
                            GTextLayoutCacheRef layout, bool render) {
  if (render) {
    graphics_draw_text(ctx, text, font, *box, overflow_mode, alignment, layout);
  } else {
    graphics_text_layout_get_max_used_size(ctx, text, font, *box, overflow_mode, alignment, layout);
  }
}

static GSize prv_draw_emoji(GContext *ctx, const GRect *bounds, GFont font, bool render) {
  TextLayoutExtended layout = {
    .line_spacing_delta = 2, // Give some space for the larger emojis
  };
  graphics_context_set_text_color(ctx, GColorBlack);
  prv_render_text(ctx, s_emoji_string, font, bounds, GTextOverflowModeWordWrap, GTextAlignmentLeft,
                  (GTextLayoutCacheRef)&layout, true /* render */);
  return layout.max_used_size;
}

void prv_prepare_canvas(GSize bitmap_size, GColor background_color) {
  gbitmap_destroy(s_dest_bitmap);

  s_dest_bitmap = gbitmap_create_blank(bitmap_size, GBitmapFormat8Bit);

  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box.size = bitmap_size;
  s_ctx.gcontext.draw_state.drawing_box.size = bitmap_size;

  memset(s_dest_bitmap->addr, background_color.argb,
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);
}

void prv_prepare_canvas_and_render_emoji(ResourceId font_handle) {
  // Calculate canvas size necessary
  pbl_test_assert(text_resources_init_font(0, font_handle, 0, &s_font_info));

  const GPoint margin = {10, 10}; // Canvas margins
  const int max_width = 300;      // Canvas width, choose any visually pleasing width
  const int max_height = 2000;    // Large size protected from overflow and automatically truncated
  const GSize max_size = {max_width, max_height};

  // graphics_text_layout_get_max_used_size is capped by the framebuffer size, so measure on a
  // larger canvas.
  prv_prepare_canvas(max_size, GColorWhite);

  const GRect max_draw_frame = grect_inset_internal((GRect){.size = max_size}, margin.x, margin.y);
  const GSize used_size =
      prv_draw_emoji(&s_ctx.gcontext, &max_draw_frame, &s_font_info, false /* render */);

  // Resize the canvas to the used size.
  const GSize canvas_size = {max_width, used_size.h + 2 * margin.y};
  prv_prepare_canvas(canvas_size, GColorWhite);

  // Create the new canvas
  const GRect draw_frame = grect_inset_internal((GRect){.size = canvas_size}, margin.x, margin.y);
  prv_draw_emoji(&s_ctx.gcontext, &draw_frame, &s_font_info, true /* render */);
}

// Tests
//////////////////////

PBL_TEST(emoji_fonts, gothic_14_emoji) {
  prv_prepare_canvas_and_render_emoji(RESOURCE_ID_GOTHIC_14_EMOJI);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(emoji_fonts, gothic_18_emoji) {
  prv_prepare_canvas_and_render_emoji(RESOURCE_ID_GOTHIC_18_EMOJI);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(emoji_fonts, gothic_24_emoji) {
  prv_prepare_canvas_and_render_emoji(RESOURCE_ID_GOTHIC_24_EMOJI);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(emoji_fonts, gothic_28_emoji) {
  prv_prepare_canvas_and_render_emoji(RESOURCE_ID_GOTHIC_28_EMOJI);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(emoji_fonts, gothic_36_text) {
  // Gothic 36 has no emoji font of its own, so it draws them from an emoji font
  prv_prepare_canvas_and_render_emoji(RESOURCE_ID_GOTHIC_36);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}
