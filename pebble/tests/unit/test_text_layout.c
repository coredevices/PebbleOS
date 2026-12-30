/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/iterator.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/text/layout_private.h>
#include <pebble/graphics/text/text.h>
#include <stubs_text_resources.h>

///////////////////////////////////////////////////////////
// Stubs

#include <stubs_compiled_with_legacy2_sdk.h>
#include <stubs_fonts.h>

#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
#define FONT_LINE_DELTA 2
#else
#define FONT_LINE_DELTA 0
#endif

static bool s_has_glyph = true;

bool text_resources_has_glyph(FontCache *font_cache, Codepoint codepoint, FontInfo *font_info) {
  return s_has_glyph;
}

///////////////////////////////////////////////////////////
// Tests

// NOTE: Font height is set to be 10 in stubs_fonts.h

PBL_TEST(text_layout, ellipsis_overflow) {
  GTextContext gcontext;
  FrameBuffer *fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});

  graphics_text_context_init(&gcontext, fb, GContextInitializationMode_App);
  framebuffer_clear(fb);

  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){20 * HORIZ_ADVANCE_PX + 1, 13}};
  TextLayoutExtended layout = (TextLayoutExtended){
    .hash = 0,
    .box = (GRect){(GPoint){0, 0}, (GSize){20 * HORIZ_ADVANCE_PX + 1, 13}},
    .font = (GFont){},
    .overflow_mode = GTextOverflowModeWordWrap,
    .alignment = GTextAlignmentLeft,
    .max_used_size = (GSize){0, 0}
  };
  layout.box = box;

  graphics_draw_text(
      &gcontext.gcontext,
      "Twitter\n@pebble is talking about a lot of really really cool important stuff.\n", font, box,
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, (void *)&layout);
  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 8 * HORIZ_ADVANCE_PX);

  graphics_draw_text(&gcontext.gcontext, "Twitter\n\n\n\n\n\n\n\n", font, box,
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, (void *)&layout);
  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 8 * HORIZ_ADVANCE_PX);

  graphics_draw_text(&gcontext.gcontext, "Twitter    \n   \n \n\n   \n \n \n\n     ", font, box,
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, (void *)&layout);
  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 8 * HORIZ_ADVANCE_PX);
}

PBL_TEST(text_layout, cache_vert_overflow) {
  GTextContext gcontext = (GTextContext){};
  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){4 * HORIZ_ADVANCE_PX + 1, 2 * FONT_HEIGHT + 1}};
  TextLayoutExtended layout = (TextLayoutExtended){
    .hash = 0,
    .box = (GRect){(GPoint){0, 0}, (GSize){7 * HORIZ_ADVANCE_PX + 1, FONT_HEIGHT - 1}},
    .font = (GFont){},
    .overflow_mode = GTextOverflowModeWordWrap,
    .alignment = GTextAlignmentLeft,
    .max_used_size = (GSize){0, 0}
  };

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeFill, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert(layout.box.size.w == box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);

  pbl_test_assert_eq(
      layout.max_used_size.h,
      2 * FONT_HEIGHT); // 2 lines - all that will completely fit in the box ("Jr\nWho-")

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert(layout.box.size.w == box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);

  pbl_test_assert_eq(layout.max_used_size.h,
                     3 * FONT_HEIGHT); // 3 lines - one line extra being laid out so that it will
                                       // clip ("Jr\nWho-\npper")

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper 123", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);

  pbl_test_assert_eq(layout.max_used_size.h,
                     3 * FONT_HEIGHT); // 3 lines - but not 4, since the fourth has no chance of
                                       // appearing ("Jr\nWho-\npper")
}

PBL_TEST(text_layout, cache_vert_overflow_first_line) {
  GTextContext gcontext = (GTextContext){};
  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){5 * HORIZ_ADVANCE_PX + 1, 7}};
  TextLayoutExtended layout = (TextLayoutExtended){
    .hash = 0,
    .box = (GRect){(GPoint){0, 0}, (GSize){7 * HORIZ_ADVANCE_PX + 1, FONT_HEIGHT - 1}},
    .font = (GFont){},
    .overflow_mode = GTextOverflowModeWordWrap,
    .alignment = GTextAlignmentLeft,
    .max_used_size = (GSize){0, 0}
  };
  // In all cases, the first line should be laid out (not truncated)

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeFill, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert(layout.box.size.w == box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 5 * HORIZ_ADVANCE_PX); // "JR..."

  pbl_test_assert_eq(layout.max_used_size.h, FONT_HEIGHT);

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert(layout.box.size.w == box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 5 * HORIZ_ADVANCE_PX); // "JR..."

  pbl_test_assert_eq(layout.max_used_size.h, FONT_HEIGHT);

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.max_used_size.w, 2 * HORIZ_ADVANCE_PX); // "JR\nWhopper"

  pbl_test_assert_eq(layout.max_used_size.h, FONT_HEIGHT);
}

PBL_TEST(text_layout, cache_vert_overflow_with_newline) {
  GTextContext gcontext = (GTextContext){};
  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){5 * HORIZ_ADVANCE_PX + 1, 2 * FONT_HEIGHT + 1}};
  TextLayoutExtended layout = (TextLayoutExtended){
    .hash = 0,
    .box = (GRect){(GPoint){0, 0}, (GSize){7 * HORIZ_ADVANCE_PX + 1, FONT_HEIGHT - 1}},
    .font = (GFont){},
    .overflow_mode = GTextOverflowModeWordWrap,
    .alignment = GTextAlignmentLeft,
    .max_used_size = (GSize){0, 0}
  };

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR\n\nWhop", font, box,
                                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w,
                     2 * HORIZ_ADVANCE_PX); // only the JR, since Whop is not being laid out

  pbl_test_assert_eq(
      layout.max_used_size.h,
      2 * FONT_HEIGHT); // Nothing - save for the first line - will be rendered below the box

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR\n\nWhop", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w,
                     4 * HORIZ_ADVANCE_PX); // Includes Whop - as it may be partially rendered at
                                            // the bottom of the box

  pbl_test_assert_eq(layout.max_used_size.h,
                     3 * FONT_HEIGHT); // The blank line before Whop is still being laid out,
                                       // however, so it is still included in the height

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR\n\n\nWhop", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(
      layout.max_used_size.w,
      2 * HORIZ_ADVANCE_PX); // Back to only JR - as the line being laid out from y=20-30px is empty
                             // (and the line from 30-40, Whop, is truncated as it can never appear)

  pbl_test_assert_eq(layout.max_used_size.h,
                     3 * FONT_HEIGHT); // Same as above - the blank line is still laid out

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR\n\n\nWhop", font, box,
                                         GTextOverflowModeFill, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(
      layout.max_used_size.w,
      4 * HORIZ_ADVANCE_PX); // Fill replaces \n's with spaces, so we will always fill the full
                             // horizontal width ("JR   Whop" wraps to "JR\nWhop")

  pbl_test_assert_eq(layout.max_used_size.h,
                     2 * FONT_HEIGHT); // Same behaviour as TrailingEllipsis in this regard
}

PBL_TEST(text_layout, pathological_1) {
  GTextContext gcontext;
  FrameBuffer *fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});

  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){40, 250 * FONT_HEIGHT}};

  graphics_text_context_init(&gcontext, fb, GContextInitializationMode_App);
  framebuffer_clear(fb);
  graphics_draw_text(&gcontext.gcontext, "\n", font, box, GTextOverflowModeFill, GTextAlignmentLeft,
                     nullptr);
  graphics_draw_text(&gcontext.gcontext, "\n\n", font, box, GTextOverflowModeFill,
                     GTextAlignmentLeft, nullptr);
  graphics_draw_text(&gcontext.gcontext, "\1\n", font, box, GTextOverflowModeFill,
                     GTextAlignmentLeft, nullptr);
  graphics_draw_text(&gcontext.gcontext, "", font, box, GTextOverflowModeFill, GTextAlignmentLeft,
                     nullptr);
}

PBL_TEST(text_layout, max_used_size) {
  char *empty_string = "";
  char *singleton = "A";
  char *doubleton = "AA";
  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){3 * HORIZ_ADVANCE_PX + 1, FONT_HEIGHT + 1}};
  TextLayoutExtended layout = (TextLayoutExtended){};
  GTextContext gcontext = (GTextContext){};

  layout.hash = 0;
  layout.box = (GRect){(GPoint){0, 0}, (GSize){7 * HORIZ_ADVANCE_PX + 1, FONT_HEIGHT - 1}};
  layout.font = (GFont){};
  layout.overflow_mode = GTextOverflowModeWordWrap;
  layout.alignment = GTextAlignmentLeft;
  layout.max_used_size = (GSize){0, 0};

  // Ensure that the empty string properly resets our sized boundaries
  graphics_text_layout_get_max_used_size(&gcontext.gcontext, empty_string, font, box,
                                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.h, 0);
  pbl_test_assert_eq(layout.max_used_size.w, 0);

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, singleton, font, box,
                                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 1 * HORIZ_ADVANCE_PX);
  pbl_test_assert_eq(layout.max_used_size.h, FONT_HEIGHT);

  // Ensure that the empty string properly resets our sized boundaries
  graphics_text_layout_get_max_used_size(&gcontext.gcontext, empty_string, font, box,
                                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.h, 0);
  pbl_test_assert_eq(layout.max_used_size.w, 0);

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, doubleton, font, box,
                                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                                         (void *)&layout);

  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 2 * HORIZ_ADVANCE_PX);
  pbl_test_assert_eq(layout.max_used_size.h, FONT_HEIGHT);
}

PBL_TEST(text_layout, disable_paging) {
  TextLayoutExtended l = {.flow_data.paging.page_on_screen.size_h = 123};
  graphics_text_attributes_restore_default_paging((GTextLayoutCacheRef)&l);
  pbl_test_assert_eq(l.flow_data.paging.page_on_screen.size_h, 0);
}

PBL_TEST(text_layout, enable_paging) {
  TextLayoutExtended l = {};
  graphics_text_attributes_enable_paging((GTextLayoutCacheRef)&l, GPoint(1, 2), GRect(3, 4, 5, 6));

  pbl_test_assert_eq(l.flow_data.paging.origin_on_screen.x, 1);
  pbl_test_assert_eq(l.flow_data.paging.origin_on_screen.y, 2);
  pbl_test_assert_eq(l.flow_data.paging.page_on_screen.origin_y, 4);
  pbl_test_assert_eq(l.flow_data.paging.page_on_screen.size_h, 6);
}

PBL_TEST(text_layout, disable_text_flow) {
  TextLayoutExtended l = {.flow_data.perimeter.impl = (const GPerimeter *)(1234)};
  graphics_text_attributes_restore_default_text_flow((GTextLayoutCacheRef)&l);
  pbl_test_assert_ptr_eq(l.flow_data.perimeter.impl, nullptr);
}

// just a fake value to have something to compare against
const GPerimeter *const g_perimeter_for_display = (const GPerimeter *)&g_perimeter_for_display;

PBL_TEST(text_layout, enable_text_flow) {
  TextLayoutExtended l = {};
  graphics_text_attributes_enable_screen_text_flow((GTextLayoutCacheRef)&l, 123);
  pbl_test_assert_ptr_eq(l.flow_data.perimeter.impl, g_perimeter_for_display);
  pbl_test_assert_eq(l.flow_data.perimeter.inset, 123);
}

PBL_TEST(text_layout, create_destroy) {
  GTextAttributes *attributes = graphics_text_attributes_create();
  pbl_test_assert_ptr_eq(attributes->font, nullptr);
  pbl_test_assert_eq(attributes->hash, 0);
  graphics_text_attributes_destroy(attributes);
}

PBL_TEST(text_layout, get_default_flow_data) {
  const TextLayoutFlowData *data1 = graphics_text_layout_get_flow_data(nullptr);
  pbl_test_assert(data1 != nullptr);
  pbl_test_assert_ptr_eq(data1->perimeter.impl, nullptr);
  pbl_test_assert_eq(data1->paging.page_on_screen.size_h, 0);

  // change SP so that we can make sure that graphics_text_layout_get_flow_data doesn't rely on it
  uint8_t change_stack[data1->paging.page_on_screen.size_h + 500];
  memset(change_stack, 0xff, 500);

  const TextLayoutFlowData *data2 = graphics_text_layout_get_flow_data(nullptr);
  pbl_test_assert_ptr_eq(data1, data2);

  // values are still 0
  pbl_test_assert_ptr_eq(data2->perimeter.impl, nullptr);
  pbl_test_assert_eq(data2->paging.page_on_screen.size_h, 0);
}

#include <pebble/applib/legacy2/ui/text_layer_legacy2.h>
PBL_TEST(text_layout, delta) {
  GTextContext gcontext = (GTextContext){};
  GFont font = (GFont){};
  GRect box = (GRect){
    (GPoint){0, 0}, (GSize){4 * HORIZ_ADVANCE_PX + 1, 2 * (FONT_HEIGHT + FONT_LINE_DELTA) + 1}
  };
  TextLayoutExtended layout = (TextLayoutExtended){
    .hash = 0,
    .box = (GRect){(GPoint){0, 0}, (GSize){7 * HORIZ_ADVANCE_PX + 1, FONT_HEIGHT - 1}},
    .font = (GFont){},
    .overflow_mode = GTextOverflowModeWordWrap,
    .alignment = GTextAlignmentLeft,
    .max_used_size = (GSize){0, 0}
  };

  if (!process_manager_compiled_with_legacy2_sdk()) {
    graphics_text_layout_set_line_spacing_delta((void *)&layout, FONT_LINE_DELTA);
  }

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeFill, GTextAlignmentLeft,
                                         (void *)&layout);
  pbl_test_assert(layout.box.size.w == box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);
  // 2 lines - all that will completely fit in the box ("Jr\nWho-")
  pbl_test_assert_eq(layout.max_used_size.h, 2 * (FONT_HEIGHT + FONT_LINE_DELTA));

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);
  pbl_test_assert(layout.box.size.w == box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);
  // 3 lines - one line extra being laid out so that it will clip ("Jr\nWho-\npper")
  pbl_test_assert_eq(layout.max_used_size.h, 3 * (FONT_HEIGHT + FONT_LINE_DELTA));

  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper 123", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);
  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);
  // 3 lines - but not 4, since the fourth has no chance of appearing ("Jr\nWho-\npper\n 123")
  pbl_test_assert_eq(layout.max_used_size.h, 3 * (FONT_HEIGHT + FONT_LINE_DELTA));

  // Update line spacing and ensure the text layout gets updated
  if (!process_manager_compiled_with_legacy2_sdk()) {
    graphics_text_layout_set_line_spacing_delta((void *)&layout, FONT_LINE_DELTA - 1);
    pbl_test_assert_eq(graphics_text_layout_get_line_spacing_delta((void *)&layout),
                       (FONT_LINE_DELTA - 1));
    pbl_test_assert_eq(layout.max_used_size.h, 3 * (FONT_HEIGHT + FONT_LINE_DELTA));
    pbl_test_assert_eq(layout.hash, 0);
  }
  graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper 123", font, box,
                                         GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                         (void *)&layout);
  pbl_test_assert(layout.hash != 0);
  pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);
  if (!process_manager_compiled_with_legacy2_sdk()) {
    // 3 lines - but not 4, since the fourth has no chance of appearing ("Jr\nWho-\npper\n 123")
    pbl_test_assert_eq(layout.max_used_size.h, 3 * (FONT_HEIGHT + (FONT_LINE_DELTA - 1)));
  } else {
    pbl_test_assert_eq(layout.max_used_size.h, 3 * FONT_HEIGHT);
  }

  if (!process_manager_compiled_with_legacy2_sdk()) {
    // Test negative spacing
    graphics_text_layout_set_line_spacing_delta((void *)&layout, (-FONT_HEIGHT));
    graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper 123", font, box,
                                           GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                           (void *)&layout);
    pbl_test_assert_eq(layout.max_used_size.w, 4 * HORIZ_ADVANCE_PX);
    // 4 lines - all four show up but all overlapped so 0 height is returned ("Jr\nWho-\npper\n
    // 123")
    pbl_test_assert_eq(layout.max_used_size.h, 0);

    graphics_text_layout_set_line_spacing_delta((void *)&layout, (1 - FONT_HEIGHT));
    graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper 123", font, box,
                                           GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                           (void *)&layout);
    // 4 lines - all four show up but 1 pixel height per line is returned ("Jr\nWho-\npper\n 123")
    pbl_test_assert_eq(layout.max_used_size.h, 4);

    graphics_text_layout_set_line_spacing_delta((void *)&layout, (-4 * FONT_HEIGHT));
    graphics_text_layout_get_max_used_size(&gcontext.gcontext, "JR Whopper 123", font, box,
                                           GTextOverflowModeWordWrap, GTextAlignmentLeft,
                                           (void *)&layout);
    // 4 lines spaced out at 10-40 = -30 pixels each ("Jr\nWho-\npper\n 123")
    pbl_test_assert_eq(layout.max_used_size.h, -120);
  }
}

PBL_TEST(text_layout, special_codepoints) {
  GTextContext gcontext;
  FrameBuffer *fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});

  graphics_text_context_init(&gcontext, fb, GContextInitializationMode_App);
  framebuffer_clear(fb);

  GFont font = (GFont){};
  GRect box = (GRect){(GPoint){0, 0}, (GSize){20 * HORIZ_ADVANCE_PX + 1, 13}};
  TextLayoutExtended layout = (TextLayoutExtended){
    .hash = 0,
    .box = (GRect){(GPoint){0, 0}, (GSize){20 * HORIZ_ADVANCE_PX + 1, 13}},
    .font = (GFont){},
    .overflow_mode = GTextOverflowModeWordWrap,
    .alignment = GTextAlignmentLeft,
    .max_used_size = (GSize){0, 0}
  };
  layout.box = box;

  graphics_draw_text(&gcontext.gcontext,
                     "\xE2\x80\x8F"      // Left-To-Right mark
                     "\xEF\xB8\x8E"      // Variation Selector 1
                     "\xF0\x9F\x8F\xBB", // White skin tone codepoint
                     font, box, GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                     (void *)&layout);
  pbl_test_assert_eq(layout.box.size.w, box.size.w);
  pbl_test_assert_eq(layout.max_used_size.w, 0 * HORIZ_ADVANCE_PX);
}

static int16_t prv_hebrew_width(const char *text) {
  GTextContext gcontext;
  FrameBuffer *fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  graphics_text_context_init(&gcontext, fb, GContextInitializationMode_App);
  framebuffer_clear(fb);

  GRect box = (GRect){(GPoint){0, 0}, (GSize){20 * HORIZ_ADVANCE_PX + 1, 13}};
  TextLayoutExtended layout = (TextLayoutExtended){.box = box};
  graphics_draw_text(&gcontext.gcontext, text, (GFont){}, box, GTextOverflowModeWordWrap,
                     GTextAlignmentRight, (void *)&layout);
  free(fb);
  return layout.max_used_size.w;
}

// A letter and its point draw as one precomposed glyph when the font has it.
PBL_TEST(text_layout, hebrew_pointed_letter_folds) {
  s_has_glyph = true;
  // alef + patah, bet
  pbl_test_assert_eq(prv_hebrew_width("\xD7\x90\xD6\xB7\xD7\x91"), 2 * HORIZ_ADVANCE_PX);
  // bet + qamats has no precomposed form: the point keeps its own glyph
  pbl_test_assert_eq(prv_hebrew_width("\xD7\x91\xD6\xB8\xD7\x90"), 3 * HORIZ_ADVANCE_PX);
}

// Without the precomposed glyph the letter and point stay apart, as before.
PBL_TEST(text_layout, hebrew_pointed_letter_needs_glyph) {
  s_has_glyph = false;
  pbl_test_assert_eq(prv_hebrew_width("\xD7\x90\xD6\xB7\xD7\x91"), 3 * HORIZ_ADVANCE_PX);
  s_has_glyph = true;
}
