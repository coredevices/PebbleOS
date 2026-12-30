/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/malloc.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/apps/system/timeline/text_node.h>
#include <pebble_asserts.h>
#include <stubs_app_state.h>

// Stubs
/////////////////////

// Fakes
/////////////////////

typedef struct GTextNodeTestData {
  GTextContext gcontext;
  GRect clip_box;
  GTextNode *text_node;
  GSize max_used_size;
} GTextNodeTestData;

GTextNodeTestData s_data;

#define TEST_TEXT      "DUMMY TEXT"
#define TEST_FONT      ((void *)0xf0a7f0a7)
#define TEST_TEXT_SIZE GSize(50, 18)
#define TEST_TEXT_BOX  GRect(10, 10, 140, 200)

void graphics_draw_text(GContext *ctx, const char *text, GFont const font, const GRect box,
                        const GTextOverflowMode overflow_mode, const GTextAlignment alignment,
                        const GTextLayoutCacheRef layout_ref) {
  GTextNodeText *text_node = (GTextNodeText *)s_data.text_node;
  pbl_test_assert(text_node);
  pbl_test_assert_str_eq(text_node->text, text);
  pbl_test_assert_ptr_eq(text_node->font, font);
  pbl_test_assert_eq(text_node->overflow, overflow_mode);
  pbl_test_assert_eq(text_node->alignment, alignment);

  TextLayoutExtended *layout = (TextLayoutExtended *)layout_ref;
  pbl_test_assert_eq(text_node->line_spacing_delta, layout->line_spacing_delta);

  layout->max_used_size = s_data.max_used_size;
}

GSize graphics_text_layout_get_max_used_size(GContext *ctx, const char *text, GFont const font,
                                             const GRect box, const GTextOverflowMode overflow_mode,
                                             const GTextAlignment alignment,
                                             GTextLayoutCacheRef layout_ref) {
  GTextNodeText *text_node = (GTextNodeText *)s_data.text_node;
  pbl_test_assert(text_node);
  pbl_test_assert_str_eq(text_node->text, text);
  pbl_test_assert_ptr_eq(text_node->font, font);
  pbl_test_assert_eq(text_node->overflow, overflow_mode);
  pbl_test_assert_eq(text_node->alignment, alignment);

  TextLayoutExtended *layout = (TextLayoutExtended *)layout_ref;
  pbl_test_assert_eq(text_node->line_spacing_delta, layout->line_spacing_delta);

  layout->max_used_size = s_data.max_used_size;
  return layout->max_used_size;
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(graphics_text_node) {
  s_data = (GTextNodeTestData){};
}

PBL_TEST_TEARDOWN(graphics_text_node) {
}

// Tests
////////////////////////////////////

PBL_TEST(graphics_text_node, text_draw) {
  GContext *ctx = &s_data.gcontext.gcontext;
  GTextNodeText text_node = {};
  text_node.text = (char *)TEST_TEXT;
  text_node.font = TEST_FONT;
  text_node.overflow = GTextOverflowModeTrailingEllipsis;
  text_node.alignment = GTextAlignmentCenter;

  s_data.text_node = &text_node.node;
  s_data.max_used_size = TEST_TEXT_SIZE;

  GSize size;
  graphics_text_node_draw(&text_node.node, ctx, &TEST_TEXT_BOX, nullptr, &size);
  pbl_test_assert(size.w > 0);
  pbl_test_assert(size.h > 0);
  pbl_test_assert_eq(size.w, TEST_TEXT_SIZE.w);
  pbl_test_assert_eq(size.h, TEST_TEXT_SIZE.h);
}

PBL_TEST(graphics_text_node, text_size) {
  GContext *ctx = &s_data.gcontext.gcontext;
  GTextNodeText text_node = {};
  text_node.text = (char *)TEST_TEXT;
  text_node.font = TEST_FONT;
  text_node.overflow = GTextOverflowModeTrailingEllipsis;
  text_node.alignment = GTextAlignmentCenter;

  s_data.text_node = &text_node.node;
  s_data.max_used_size = TEST_TEXT_SIZE;

  GSize size;
  graphics_text_node_get_size(&text_node.node, ctx, &TEST_TEXT_BOX, nullptr, &size);
  pbl_test_assert(size.w > 0);
  pbl_test_assert(size.h > 0);
  pbl_test_assert_eq(size.w, TEST_TEXT_SIZE.w);
  pbl_test_assert_eq(size.h, TEST_TEXT_SIZE.h);
}

static int s_num_draw_custom_calls = 0;

static void prv_draw_custom(GContext *ctx, const GRect *box, const GTextNodeDrawConfig *config,
                            bool render, GSize *size_out, void *user_data) {
  s_num_draw_custom_calls++;
  *size_out = TEST_TEXT_SIZE;
}

PBL_TEST(graphics_text_node, custom_cached_size) {
  GContext *ctx = &s_data.gcontext.gcontext;
  GTextNodeCustom custom_node = {};
  custom_node.node.type = GTextNodeType_Custom;
  custom_node.callback = prv_draw_custom;

  GSize size;
  graphics_text_node_get_size(&custom_node.node, ctx, &TEST_TEXT_BOX, nullptr, &size);
  pbl_test_assert(size.w > 0);
  pbl_test_assert(size.h > 0);
  pbl_test_assert_eq(size.w, TEST_TEXT_SIZE.w);
  pbl_test_assert_eq(size.h, TEST_TEXT_SIZE.h);
  pbl_test_assert_eq(size.w, custom_node.node.cached_size.w);
  pbl_test_assert_eq(size.h, custom_node.node.cached_size.h);
  pbl_test_assert_eq(s_num_draw_custom_calls, 1);

  graphics_text_node_get_size(&custom_node.node, ctx, &TEST_TEXT_BOX, nullptr, &size);
  pbl_test_assert(size.w > 0);
  pbl_test_assert(size.h > 0);
  pbl_test_assert_eq(size.w, TEST_TEXT_SIZE.w);
  pbl_test_assert_eq(size.h, TEST_TEXT_SIZE.h);
  pbl_test_assert_eq(size.w, custom_node.node.cached_size.w);
  pbl_test_assert_eq(size.h, custom_node.node.cached_size.h);
  pbl_test_assert_eq(s_num_draw_custom_calls, 1);
}

PBL_TEST(graphics_text_node, create_container_nodes_buffer) {
  GTextNodeHorizontal *h_empty = graphics_text_node_create_horizontal(0);
  pbl_test_assert_eq(h_empty->container.max_nodes, 0);
  pbl_test_assert_ptr_eq(nullptr, h_empty->container.nodes);

  GTextNodeHorizontal *h_nodes = graphics_text_node_create_horizontal(3);
  pbl_test_assert_eq(h_nodes->container.max_nodes, 3);
  pbl_test_assert_ptr_eq(h_nodes + 1, (void *)h_nodes->container.nodes);

  GTextNodeVertical *v_empty = graphics_text_node_create_vertical(0);
  pbl_test_assert_eq(v_empty->container.max_nodes, 0);
  pbl_test_assert_ptr_eq(nullptr, v_empty->container.nodes);

  GTextNodeVertical *v_nodes = graphics_text_node_create_vertical(3);
  pbl_test_assert_eq(v_nodes->container.max_nodes, 3);
  pbl_test_assert_ptr_eq(v_nodes + 1, (void *)v_nodes->container.nodes);
}

PBL_TEST(graphics_text_node, destroy) {
  const char *str_a = "A";
  GTextNodeText *text_a = graphics_text_node_create_text(strlen(str_a) + 1);
  pbl_test_assert(text_a->node.free_on_destroy);
  strcpy((char *)text_a->text, str_a);

  const char *str_b = pbl_strdup("B");
  GTextNodeText *text_b = graphics_text_node_create_text(0);
  pbl_test_assert(text_b->node.free_on_destroy);
  text_b->text = (char *)str_b;

  const char *str_c = "C";
  GTextNodeText text_c = {
    .text = (char *)str_c,
  };
  pbl_test_assert(!text_c.node.free_on_destroy);

  GTextNodeCustom *custom_a = graphics_text_node_create_custom(nullptr, nullptr);
  pbl_test_assert(custom_a->node.free_on_destroy);

  GTextNodeHorizontal *horizontal_a = graphics_text_node_create_horizontal(3);
  pbl_test_assert(horizontal_a->container.node.free_on_destroy);
  pbl_test_assert_eq(horizontal_a->container.max_nodes, 3);
  pbl_test_assert_eq(horizontal_a->container.num_nodes, 0);
  pbl_test_assert(graphics_text_node_container_add_child(&horizontal_a->container, &text_a->node));
  pbl_test_assert(graphics_text_node_container_add_child(&horizontal_a->container, &text_b->node));
  pbl_test_assert(graphics_text_node_container_add_child(&horizontal_a->container, &text_c.node));
  pbl_test_assert(
      !graphics_text_node_container_add_child(&horizontal_a->container, &custom_a->node));
  pbl_test_assert_eq(horizontal_a->container.num_nodes, 3);

  GTextNodeVertical *vertical_a = graphics_text_node_create_vertical(2);
  pbl_test_assert(vertical_a->container.node.free_on_destroy);
  pbl_test_assert_eq(vertical_a->container.max_nodes, 2);
  pbl_test_assert_eq(vertical_a->container.num_nodes, 0);
  pbl_test_assert(graphics_text_node_container_add_child(&vertical_a->container,
                                                         &horizontal_a->container.node));
  pbl_test_assert(graphics_text_node_container_add_child(&vertical_a->container, &custom_a->node));
  pbl_test_assert(!graphics_text_node_container_add_child(&vertical_a->container, &text_c.node));
  pbl_test_assert_eq(vertical_a->container.num_nodes, 2);

  graphics_text_node_destroy(&vertical_a->container.node);

  pbl_free((char *)str_b);
}

static void prv_draw_custom_clip(GContext *ctx, const GRect *box, const GTextNodeDrawConfig *config,
                                 bool render, GSize *size_out, void *user_data) {
  pbl_test_assert_grect_eq(ctx->draw_state.clip_box, s_data.clip_box);
}

#define TEST_CLIP_BOX GRect(10, 20, 30, 40)

PBL_TEST(graphics_text_node, clip) {
  GContext *ctx = &s_data.gcontext.gcontext;
  GTextNodeCustom custom_node = {};
  custom_node.node.type = GTextNodeType_Custom;
  custom_node.callback = prv_draw_custom_clip;

  // Clipping off
  s_data.gcontext.gcontext.draw_state.clip_box = DISP_FRAME;
  s_data.clip_box = DISP_FRAME;
  graphics_text_node_draw(&custom_node.node, ctx, &TEST_CLIP_BOX, nullptr, nullptr);
  pbl_test_assert_grect_eq(ctx->draw_state.clip_box, DISP_FRAME);

  // Clipping on
  custom_node.node.clip = true;
  s_data.gcontext.gcontext.draw_state.clip_box = DISP_FRAME;
  s_data.clip_box = TEST_CLIP_BOX;
  graphics_text_node_draw(&custom_node.node, ctx, &TEST_CLIP_BOX, nullptr, nullptr);
  pbl_test_assert_grect_eq(ctx->draw_state.clip_box, DISP_FRAME);
}
