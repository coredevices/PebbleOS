/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/kernel/assert.h>
#include <pbl/util/hash.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/testing.h>

#include <apps/normal/system/settings/content_size.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/ui/action_menu_window.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/action_menu_hierarchy.h>
#include <pebble/graphics/ui/action_menu_layer.h>
#include <pebble/graphics/ui/action_menu_window.h>
#include <pebble/graphics/ui/action_menu_window_private.h>
#include <pebble/graphics/ui/content_indicator.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/graphics/ui/crumbs_layer.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/app_window_stack.h>

static GTextContext s_ctx;

// Fakes
/////////////////////

#include "../../fixtures/load_test_resources.h"

#include <fake_content_indicator.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

// Stubs
/////////////////////

#include <stubs_buffer.h>

int16_t interpolate_int16(int32_t normalized, int16_t from, int16_t to) {
  return to;
}

AnimationProgress animation_timing_scaled(AnimationProgress time_normalized,
                                          AnimationProgress interval_start,
                                          AnimationProgress interval_end) {
  return interval_end;
}

int64_t interpolate_moook(int32_t normalized, int64_t from, int64_t to) {
  return to;
}

uint32_t interpolate_moook_duration() {
  return 0;
}

// Helper Functions
/////////////////////

#include "../graphics/test_graphics.h"
#include "../graphics/util.h"

// Setup and Teardown
////////////////////////////////////

static FrameBuffer *fb = nullptr;
static GBitmap *s_dest_bitmap;
static PreferredContentSize s_content_size_override = NumPreferredContentSizes;

// To easily render multiple windows in a single canvas, we'll use an 8-bit bitmap for color
// displays (including round), but we can use the native format for black and white displays (1-bit)
#define CANVAS_GBITMAP_FORMAT PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBITMAP_NATIVE_FORMAT)

// Overrides same function in graphics.c; we need to do this so we can pass in the GBitmapFormat
// we need to use for the unit test output canvas instead of relying on GBITMAP_NATIVE_FORMAT, which
// wouldn't work for Spalding since it uses GBitmapFormat8BitCircular
GBitmap *graphics_capture_frame_buffer(GContext *ctx) {
  PBL_ASSERTN(ctx);
  return graphics_capture_frame_buffer_format(ctx, CANVAS_GBITMAP_FORMAT);
}

// Overrides same function in graphics.c; we need to do this so we can release the framebuffer we're
// using even though its format doesn't match GBITMAP_NATIVE_FORMAT (see comment for mocked
// graphics_capture_frame_buffer() above)
bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  PBL_ASSERTN(ctx);
  ctx->lock = false;
  framebuffer_dirty_all(graphics_context_get_framebuffer(ctx));
  return true;
}

// The drawing code captures the frame buffer through these
GBitmap *graphics_capture_frame_buffer_native(GContext *ctx) {
  return graphics_capture_frame_buffer(ctx);
}

bool graphics_release_frame_buffer_native(GContext *ctx, GBitmap *buffer) {
  return graphics_release_frame_buffer(ctx, buffer);
}

PBL_TEST_SETUP(action_menu_window) {
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_gcontext_init(&s_ctx, fb);
  framebuffer_clear(fb);

  // Setup resources
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);

  resource_init();
}

PBL_TEST_TEARDOWN(action_menu_window) {
  free(fb);

  gbitmap_destroy(s_dest_bitmap);
  s_dest_bitmap = nullptr;
  s_content_size_override = NumPreferredContentSizes;
  system_theme_set_dark_mode(false);
}

// Helpers
//////////////////////

static void prv_action_menu_did_close_cb(ActionMenu *action_menu, const ActionMenuItem *item,
                                         void *context) {
  ActionMenuLevel *root_level = action_menu_get_root_level(action_menu);
  action_menu_hierarchy_destroy(root_level, nullptr, nullptr);
}

static void prv_noop_action_callback(ActionMenu *action_menu, const ActionMenuItem *action,
                                     void *context) {
  // Do nothing
}

// From action_menu_layer.c, needed to scroll the action menu layer to the point of interest
void prv_set_selected_index(ActionMenuLayer *aml, int selected_index, bool animated);

typedef enum {
  ActionMenuLayerLongLabelScrollingAnimationState_Top,
  ActionMenuLayerLongLabelScrollingAnimationState_Middle,
  ActionMenuLayerLongLabelScrollingAnimationState_Bottom,
  ActionMenuLayerLongLabelScrollingAnimationStateCount
} ActionMenuLayerLongLabelScrollingAnimationState;

void prv_set_cell_offset(void *subject, int16_t value);

static void prv_update_cell_for_long_label_scrolling_animation_state(
    ActionMenuLayer *aml, ActionMenuLayerLongLabelScrollingAnimationState state) {
  const bool item_animation_is_valid = (aml && aml->item_animation.animation);
  if (item_animation_is_valid) {
    ActionMenuItemAnimation *item_animation = &aml->item_animation;
    int16_t new_cell_origin_y = 0;
    switch (state) {
      case ActionMenuLayerLongLabelScrollingAnimationState_Top:
        new_cell_origin_y = item_animation->bottom_offset_y;
        break;
      case ActionMenuLayerLongLabelScrollingAnimationState_Middle:
        new_cell_origin_y = (item_animation->top_offset_y + item_animation->bottom_offset_y) / 2;
        break;
      case ActionMenuLayerLongLabelScrollingAnimationState_Bottom:
        new_cell_origin_y = item_animation->top_offset_y;
        break;
      default:
        return;
    }

    prv_set_cell_offset(aml, new_cell_origin_y);
  }
}

static void prv_render_action_menu_window(const ActionMenuLevel *root_level,
                                          unsigned int selected_index,
                                          ActionMenuLayerLongLabelScrollingAnimationState state,
                                          unsigned int additional_crumbs) {
  ActionMenuConfig config = {
    .root_level = root_level,
    .colors.background = (root_level->display_mode == ActionMenuLevelDisplayModeGlyphGrid)
                             ? GColorFolly
                             : GColorChromeYellow,
    .did_close = prv_action_menu_did_close_cb,
  };

  ActionMenu *action_menu_window = app_action_menu_open(&config);

  // Set the window on screen so its window handlers will be called
  window_set_on_screen(&action_menu_window->window, true, true);
  if (s_content_size_override < NumPreferredContentSizes) {
    action_menu_set_content_size(action_menu_window, s_content_size_override);
  }

  // Scroll down to the selected index
  ActionMenuData *data = window_get_user_data(&action_menu_window->window);
  data->view_model.num_dots += additional_crumbs;
  data->crumbs_layer.level += additional_crumbs;
  prv_set_selected_index(&data->action_menu_layer, selected_index, false /* animated */);

  // Render the window so that we set the state of the cells again now that we've scrolled
  window_render(&action_menu_window->window, &s_ctx.gcontext);

  // Update the animation state of the selected cell
  prv_update_cell_for_long_label_scrolling_animation_state(&data->action_menu_layer, state);

  // Render the window (for real this time)!
  window_render(&action_menu_window->window, &s_ctx.gcontext);
}

#define GRID_CELL_PADDING 5

typedef void (*RenderCallback)(SettingsContentSize content_size, const ActionMenuLevel *root_level,
                               unsigned int selected_index, unsigned int additional_crumbs);

static void prv_prepare_canvas_and_render_for_each_size(RenderCallback callback,
                                                        const ActionMenuLevel *root_level,
                                                        unsigned int selected_index,
                                                        unsigned int num_rows,
                                                        unsigned int additional_crumbs) {
  gbitmap_destroy(s_dest_bitmap);

  const unsigned int num_columns = SettingsContentSizeCount;

  const int16_t bitmap_width =
      (PBL_DISPLAY_WIDTH * num_columns) + (GRID_CELL_PADDING * (num_columns + 1));
  const int16_t bitmap_height =
      (num_rows == 1) ? PBL_DISPLAY_HEIGHT
                      : ((PBL_DISPLAY_HEIGHT * num_rows) + (GRID_CELL_PADDING * (num_rows + 1)));
  const GSize bitmap_size = GSize(bitmap_width, bitmap_height);
  s_dest_bitmap = gbitmap_create_blank(bitmap_size, CANVAS_GBITMAP_FORMAT);

  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box.size = bitmap_size;
  s_ctx.gcontext.draw_state.drawing_box.size = bitmap_size;

  // Fill the bitmap with pink (on color) or white (on b&w) so it's easier to see errors
  memset(s_dest_bitmap->addr, PBL_IF_COLOR_ELSE(GColorShockingPinkARGB8, GColorWhiteARGB8),
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);

  for (SettingsContentSize content_size = 0; content_size < SettingsContentSizeCount;
       content_size++) {
    system_theme_set_content_size(settings_content_size_to_preferred_size(content_size));
    callback(content_size, root_level, selected_index, additional_crumbs);
  }
}

static void prv_render_action_menus_static(SettingsContentSize content_size,
                                           const ActionMenuLevel *root_level,
                                           unsigned int selected_index,
                                           unsigned int additional_crumbs) {
  const int16_t x_offset =
      GRID_CELL_PADDING + (content_size * (GRID_CELL_PADDING + PBL_DISPLAY_WIDTH));
  s_ctx.gcontext.draw_state.drawing_box.origin = GPoint(x_offset, 0);

  prv_render_action_menu_window(root_level, selected_index,
                                ActionMenuLayerLongLabelScrollingAnimationState_Top,
                                additional_crumbs);
}

static void prv_render_action_menus_animated(SettingsContentSize content_size,
                                             const ActionMenuLevel *root_level,
                                             unsigned int selected_index,
                                             unsigned int additional_crumbs) {
  const int16_t x_offset =
      GRID_CELL_PADDING + (content_size * (GRID_CELL_PADDING + PBL_DISPLAY_WIDTH));

  for (ActionMenuLayerLongLabelScrollingAnimationState animation_state = 0;
       animation_state < ActionMenuLayerLongLabelScrollingAnimationStateCount; animation_state++) {
    const int16_t y_offset =
        GRID_CELL_PADDING + (animation_state * (GRID_CELL_PADDING + PBL_DISPLAY_HEIGHT));
    s_ctx.gcontext.draw_state.drawing_box.origin = GPoint(x_offset, y_offset);
    prv_render_action_menu_window(root_level, selected_index, animation_state, additional_crumbs);
  }
}

// Renders each size through the content size override, with the system size left at Small
static void prv_render_action_menus_static_override(SettingsContentSize content_size,
                                                    const ActionMenuLevel *root_level,
                                                    unsigned int selected_index,
                                                    unsigned int additional_crumbs) {
  s_content_size_override = system_theme_get_content_size();
  system_theme_set_content_size(PreferredContentSizeSmall);
  prv_render_action_menus_static(content_size, root_level, selected_index, additional_crumbs);
}

void prv_prepare_canvas_and_render_action_menus_static(const ActionMenuLevel *root_level,
                                                       unsigned int selected_index,
                                                       unsigned int additional_crumbs) {
  prv_prepare_canvas_and_render_for_each_size(prv_render_action_menus_static, root_level,
                                              selected_index, 1 /* num_rows */, additional_crumbs);
}

void prv_prepare_canvas_and_render_action_menus_animated(const ActionMenuLevel *root_level,
                                                         unsigned int selected_index) {
  prv_prepare_canvas_and_render_for_each_size(
      prv_render_action_menus_animated, root_level, selected_index,
      ActionMenuLayerLongLabelScrollingAnimationStateCount, 0 /* additional_crumbs */);
}

// Tests
//////////////////////

PBL_TEST(action_menu_window, wide_display_mode_with_just_titles) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  ActionMenuLevel *root_level = action_menu_level_create(3);
  action_menu_level_add_action(root_level, "I will text back", prv_noop_action_callback, nullptr);
  action_menu_level_add_action(root_level,
                               "Sorry, I can't talk right now, call me back at a later time",
                               prv_noop_action_callback, nullptr);
  action_menu_level_add_action(root_level, "I will call back", prv_noop_action_callback, nullptr);

  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_action_menus_animated(root_level, selected_index);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_emoji_picker(unsigned int selected_index, bool glyph_grid) {
  // Copied from prv_create_emoji_level_from_action() in timeline_actions.c; it wouldn't work that
  // well to just make the array PBL_T_STATIC in that function because we need to know its length
  // too
  static const char *thin_values[] = {
    "😃", "😉", "😂", "😍", "😘", "\xe2\x9d\xa4\xef\xb8\x8f",
    "😇", "😎", "😛", "😟", "😩", "😭",
    "😴", "😐", "😯", "👍", "👎", "👌",
    "💩", "🎉", "🍺",
  };
  ActionMenuLevel *root_level = action_menu_level_create(PBL_ARRAY_SIZE(thin_values));
  root_level->display_mode =
      glyph_grid ? ActionMenuLevelDisplayModeGlyphGrid : ActionMenuLevelDisplayModeThin;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(thin_values); i++) {
    action_menu_level_add_action(root_level, thin_values[i], prv_noop_action_callback, nullptr);
  }

  prv_prepare_canvas_and_render_action_menus_static(root_level, selected_index, 0);
}

static void prv_check_emoji_picker(unsigned int selected_index, const char *filename) {
#if !PBL_COLOR
  // The glyph grid must fall back to the legacy thin rendering on monochrome displays. The crumb
  // strip keeps each window's configured colors, so compare the menu area of every size.
  prv_render_emoji_picker(selected_index, false);
  GBitmap *legacy = s_dest_bitmap;
  s_dest_bitmap = nullptr;
  prv_render_emoji_picker(selected_index, true);
  const GRect bounds = s_dest_bitmap->bounds;
  const int16_t strip_width = 20; // past the crumb strip inside each frame
  bool equal = true;
  for (int i = 0; i < SettingsContentSizeCount; ++i) {
    const int16_t frame_x =
        GRID_CELL_PADDING + i * (PBL_DISPLAY_WIDTH + GRID_CELL_PADDING) + strip_width;
    const GRect menu_area = GRect(frame_x, 0, PBL_DISPLAY_WIDTH - strip_width, bounds.size.h);
    GBitmap *glyph_area = gbitmap_create_as_sub_bitmap(s_dest_bitmap, menu_area);
    GBitmap *legacy_area = gbitmap_create_as_sub_bitmap(legacy, menu_area);
    equal = gbitmap_eq(glyph_area, legacy_area, filename) && equal;
    gbitmap_destroy(glyph_area);
    gbitmap_destroy(legacy_area);
  }
  pbl_test_check(equal);
  gbitmap_destroy(legacy);
#else
  prv_render_emoji_picker(selected_index, true);
#endif
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, filename));
}

PBL_TEST(action_menu_window, thin_display_mode_with_emoji) {
  prv_check_emoji_picker(0, TEST_PBI_FILE);
  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_28_EMOJI);
  pbl_test_assert_eq(HAS_FEATURE(font->base.md.version, VERSION_FIELD_FEATURE_COLOR) != 0,
                     PBL_IF_COLOR_ELSE(true, false));
}

// Apps can only use the thin display mode, which must show the selected emoji too
PBL_TEST(action_menu_window, thin_display_mode_emoji_selection) {
  prv_render_emoji_picker(4, false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(action_menu_window, emoji_picker_snooze) {
  prv_check_emoji_picker(12, TEST_PBI_FILE);
}

PBL_TEST(action_menu_window, emoji_picker_last_page) {
  prv_check_emoji_picker(20, TEST_PBI_FILE);
}

PBL_TEST(action_menu_window, glyph_grid_not_settable_from_sdk) {
  ActionMenuLevel *level = action_menu_level_create(1);
  action_menu_level_set_display_mode(level, ActionMenuLevelDisplayModeGlyphGrid);
  pbl_test_assert_eq(level->display_mode, ActionMenuLevelDisplayModeWide);
  action_menu_hierarchy_destroy(level, nullptr, nullptr);
}

PBL_TEST(action_menu_window, wide_items_reset_glyph_grid) {
  ActionMenuLevel *root_level = action_menu_level_create(3);
  root_level->display_mode = ActionMenuLevelDisplayModeGlyphGrid;
  for (int i = 0; i < 3; ++i) {
    action_menu_level_add_action(root_level, "😃", prv_noop_action_callback, nullptr);
  }
  ActionMenuConfig config = {
    .root_level = root_level,
    .did_close = prv_action_menu_did_close_cb,
  };
  ActionMenu *action_menu = app_action_menu_open(&config);
  window_set_on_screen(&action_menu->window, true, true);
  ActionMenuData *data = window_get_user_data(&action_menu->window);
  ActionMenuLayer *aml = &data->action_menu_layer;
  pbl_test_assert(aml->glyph_grid);

  action_menu_layer_set_short_items(aml, nullptr, 0, 0);
  action_menu_layer_set_items(aml, root_level->items, 3, 0, 0);
  pbl_test_assert(!aml->glyph_grid);
  pbl_test_assert(aml->layout_cache.font != fonts_get_system_font(FONT_KEY_GOTHIC_28_EMOJI));
}

PBL_TEST(action_menu_window, thin_display_mode_two_row) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  static const char *thin_values[] = {"a", "b", "c", "d", "e"};
  ActionMenuLevel *root_level = action_menu_level_create(PBL_ARRAY_SIZE(thin_values));
  action_menu_level_set_display_mode(root_level, ActionMenuLevelDisplayModeThin);
  for (size_t i = 0; i < PBL_ARRAY_SIZE(thin_values); i++) {
    action_menu_level_add_action(root_level, thin_values[i], prv_noop_action_callback, nullptr);
  }

  const unsigned int selected_index = 4;
  prv_prepare_canvas_and_render_action_menus_static(root_level, selected_index, 0);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(action_menu_window, thin_display_mode_one_row) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  static const char *thin_values[] = {"Y", "N"};
  ActionMenuLevel *root_level = action_menu_level_create(PBL_ARRAY_SIZE(thin_values));
  action_menu_level_set_display_mode(root_level, ActionMenuLevelDisplayModeThin);
  for (size_t i = 0; i < PBL_ARRAY_SIZE(thin_values); i++) {
    action_menu_level_add_action(root_level, thin_values[i], prv_noop_action_callback, nullptr);
  }

  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_action_menus_static(root_level, selected_index, 0);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(action_menu_window, thin_display_mode_one_item) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  static const char *thin_values[] = {"Y"};
  ActionMenuLevel *root_level = action_menu_level_create(PBL_ARRAY_SIZE(thin_values));
  action_menu_level_set_display_mode(root_level, ActionMenuLevelDisplayModeThin);
  for (size_t i = 0; i < PBL_ARRAY_SIZE(thin_values); i++) {
    action_menu_level_add_action(root_level, thin_values[i], prv_noop_action_callback, nullptr);
  }

  const unsigned int selected_index = 0;
  prv_prepare_canvas_and_render_action_menus_static(root_level, selected_index, 0);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static ActionMenuLevel *prv_create_chevron_levels(void) {
  ActionMenuLevel *root_level = action_menu_level_create(3);
  ActionMenuLevel *voice_level = action_menu_level_create(1);
  action_menu_level_add_action(voice_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, voice_level, "Voice");

  ActionMenuLevel *template_level = action_menu_level_create(1);
  action_menu_level_add_action(template_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, template_level, "Template");

  ActionMenuLevel *emoji_level = action_menu_level_create(1);
  action_menu_level_add_action(emoji_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, emoji_level, "Emoji");
  return root_level;
}

PBL_TEST(action_menu_window, wide_display_mode_with_chevron) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_action_menus_static(prv_create_chevron_levels(), selected_index, 0);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(action_menu_window, content_size_override) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_for_each_size(prv_render_action_menus_static_override,
                                              prv_create_chevron_levels(), selected_index,
                                              1 /* num_rows */, 0 /* additional_crumbs */);
  pbl_test_check(gbitmap_pbi_eq(
      s_dest_bitmap,
      TEST_NAMED_PBI_FILE("test_action_menu_window__wide_display_mode_with_chevron")));
}

PBL_TEST(action_menu_window, wide_display_mode_with_chevron_and_long_labels) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  ActionMenuLevel *root_level = action_menu_level_create(3);
  ActionMenuLevel *voice_level = action_menu_level_create(1);
  action_menu_level_add_action(voice_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, voice_level, "I will text back");

  ActionMenuLevel *template_level = action_menu_level_create(1);
  action_menu_level_add_action(template_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, template_level,
                              "Sorry, I can't talk right now, call me back at a later time");

  ActionMenuLevel *emoji_level = action_menu_level_create(1);
  action_menu_level_add_action(emoji_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, emoji_level, "I will call back");

  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_action_menus_animated(root_level, selected_index);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(action_menu_window, wide_display_mode_with_chevron_and_long_labels_hyphenated) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  ActionMenuLevel *root_level = action_menu_level_create(3);
  ActionMenuLevel *voice_level = action_menu_level_create(1);
  action_menu_level_add_action(voice_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, voice_level, "Dismiss");

  ActionMenuLevel *template_level = action_menu_level_create(1);
  action_menu_level_add_action(template_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, template_level,
                              "Reply to HUBERT BLAINE WOLFESCHLEGELSTEINHAUSENBERGERDORFF");

  ActionMenuLevel *emoji_level = action_menu_level_create(1);
  action_menu_level_add_action(emoji_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, emoji_level, "Open on phone");

  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_action_menus_animated(root_level, selected_index);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(action_menu_window, wide_display_mode_with_separator) {
  if (!PBL_COLOR) {
    return; // no monochrome baseline
  }
  ActionMenuLevel *root_level = action_menu_level_create(3);
  action_menu_level_add_action(root_level, "Change Time", prv_noop_action_callback, nullptr);

  action_menu_level_add_action(root_level, "Change Days", prv_noop_action_callback, nullptr);

  ActionMenuLevel *snooze_level = action_menu_level_create(1);
  action_menu_level_add_action(snooze_level, "This won't be seen", prv_noop_action_callback,
                               nullptr);
  action_menu_level_add_child(root_level, snooze_level, "Snooze Delay");

  root_level->separator_index = root_level->num_items - 1;

  const unsigned int selected_index = 1;
  prv_prepare_canvas_and_render_action_menus_static(root_level, selected_index, 1);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static int s_freezing_action_count;
static const ActionMenuItem *s_last_emoji_action;

static void prv_emoji_action_callback(ActionMenu *action_menu, const ActionMenuItem *action,
                                      void *context) {
  s_last_emoji_action = action;
  action_menu_freeze(action_menu);
}

PBL_TEST(action_menu_window, emoji_picker_selection) {
  ActionMenuLevel *root_level = action_menu_level_create(21);
  root_level->display_mode = ActionMenuLevelDisplayModeGlyphGrid;
  for (int i = 0; i < 21; ++i) {
    action_menu_level_add_action(root_level, "😃", prv_emoji_action_callback, nullptr);
  }
  ActionMenuConfig config = {
    .root_level = root_level,
    .did_close = prv_action_menu_did_close_cb,
  };
  ActionMenu *action_menu = app_action_menu_open(&config);
  window_set_on_screen(&action_menu->window, true, true);
  ActionMenuData *data = window_get_user_data(&action_menu->window);
  ActionMenuLayer *aml = &data->action_menu_layer;
  MenuLayer *menu = &aml->menu_layer;
#if PBL_COLOR
  pbl_test_assert_eq(fonts_get_font_height(aml->layout_cache.font), 28);
#else
  const GFont font = aml->layout_cache.font;
  const PreferredContentSize size = system_theme_get_content_size();
  system_theme_set_content_size(PreferredContentSizeSmall);
  action_menu_layer_set_short_items(aml, root_level->items, 21, 0);
  pbl_test_assert(aml->layout_cache.font == font);
  system_theme_set_content_size(size);
#endif

  [[maybe_unused]] static const int round_rows[] = {0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1,
                                                    1, 1, 1, 2, 2, 2, 2, 2, 2, 2};
  for (int count = 0; count <= 21; ++count) {
    action_menu_layer_set_short_items(aml, root_level->items, count, 0);
    const int expected_rows =
        PBL_IF_ROUND_ELSE(PBL_DIV_ROUND_UP(count, 10), PBL_DIV_ROUND_UP(count, 3));
    pbl_test_assert_eq(menu->callbacks.get_num_rows(menu, 0, aml), expected_rows);
#if PBL_ROUND
    int page_counts[3] = {};
    for (int i = 0; i < count; ++i) {
      prv_set_selected_index(aml, i, false);
      const int page = menu_layer_get_selected_index(menu).row;
      pbl_test_assert(page >= 0 && page < expected_rows);
      ++page_counts[page];
    }
    for (int page = 0; page < expected_rows; ++page) {
      pbl_test_assert(page_counts[page] > 0 && page_counts[page] <= 10);
      pbl_test_assert(page_counts[page] >= page_counts[0] - 1);
      pbl_test_assert(page_counts[page] <= page_counts[0] + 1);
    }
#endif
  }

  for (int i = 0; i < 21; ++i) {
    prv_set_selected_index(aml, i, false);
    MenuIndex selected = menu_layer_get_selected_index(menu);
    pbl_test_assert_eq(selected.row, PBL_IF_ROUND_ELSE(round_rows[i], i / 3));
    s_last_emoji_action = nullptr;
    menu->callbacks.select_click(menu, &selected, menu->callback_context);
    pbl_test_assert(s_last_emoji_action == &root_level->items[i]);
    action_menu_unfreeze(action_menu);
  }
  prv_set_selected_index(aml, 21, false);
  pbl_test_assert_eq(aml->selected_index, 20);
  prv_set_selected_index(aml, -1, false);
  pbl_test_assert_eq(aml->selected_index, 0);
}

static void prv_freezing_action_callback(ActionMenu *action_menu, const ActionMenuItem *action,
                                         void *context) {
  s_freezing_action_count++;
  action_menu_freeze(action_menu);
}

PBL_TEST(action_menu_window, frozen_ignores_tap) {
  ActionMenuLevel *root_level = action_menu_level_create(2);
  action_menu_level_add_action(root_level, "Send to phone", prv_freezing_action_callback, nullptr);
  action_menu_level_add_action(root_level, "Other", prv_noop_action_callback, nullptr);

  ActionMenuConfig config = {
    .root_level = root_level,
    .did_close = prv_action_menu_did_close_cb,
  };
  ActionMenu *action_menu = app_action_menu_open(&config);
  window_set_on_screen(&action_menu->window, true, true);

  ActionMenuData *data = window_get_user_data(&action_menu->window);
  MenuLayer *menu_layer = &data->action_menu_layer.menu_layer;
  MenuIndex index = MenuIndex(0, 0);

  s_freezing_action_count = 0;
  menu_layer->callbacks.select_click(menu_layer, &index, menu_layer->callback_context);
  pbl_test_assert(action_menu_is_frozen(action_menu));
  menu_layer->callbacks.select_click(menu_layer, &index, menu_layer->callback_context);
  pbl_test_assert_eq(s_freezing_action_count, 1);

  action_menu_unfreeze(action_menu);
  menu_layer->callbacks.select_click(menu_layer, &index, menu_layer->callback_context);
  pbl_test_assert_eq(s_freezing_action_count, 2);
}

PBL_TEST(action_menu_window, crumbs_follow_theme) {
  system_theme_set_dark_mode(false);
  ActionMenuLevel *root_level = action_menu_level_create(1);
  action_menu_level_add_action(root_level, "Dismiss", prv_noop_action_callback, nullptr);
  ActionMenuConfig config = {
    .root_level = root_level,
    .did_close = prv_action_menu_did_close_cb,
  };
  ActionMenu *action_menu = app_action_menu_open(&config);
  window_set_on_screen(&action_menu->window, true, true);

  ActionMenuData *data = window_get_user_data(&action_menu->window);
  pbl_test_assert_eq(data->crumbs_layer.bg_color.argb,
                     PBL_IF_COLOR_ELSE(GColorWhite, GColorLightGray).argb);
  pbl_test_assert_eq(data->crumbs_layer.fg_color.argb, GColorBlack.argb);

  system_theme_set_dark_mode(true);
  data->action_menu.window.layer.update_proc(&data->action_menu.window.layer, &s_ctx.gcontext);

  pbl_test_assert_eq(data->crumbs_layer.bg_color.argb, GColorBlack.argb);
  pbl_test_assert_eq(data->crumbs_layer.fg_color.argb, GColorWhite.argb);

  action_menu_close(action_menu, false /* animated */);
}

PBL_TEST(action_menu_window, custom_crumb_colors_do_not_follow_theme) {
  system_theme_set_dark_mode(false);
  ActionMenuLevel *root_level = action_menu_level_create(1);
  action_menu_level_add_action(root_level, "Dismiss", prv_noop_action_callback, nullptr);
  ActionMenuConfig config = {
    .root_level = root_level,
    .did_close = prv_action_menu_did_close_cb,
    .colors = {
      .background = GColorChromeYellow,
      .foreground = GColorBlack,
    },
  };
  ActionMenu *action_menu = app_action_menu_open(&config);
  window_set_on_screen(&action_menu->window, true, true);

  ActionMenuData *data = window_get_user_data(&action_menu->window);
  pbl_test_assert_eq(data->crumbs_layer.bg_color.argb,
                     PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorLightGray).argb);
  pbl_test_assert_eq(data->crumbs_layer.fg_color.argb, GColorBlack.argb);

  system_theme_set_dark_mode(true);
  data->action_menu.window.layer.update_proc(&data->action_menu.window.layer, &s_ctx.gcontext);

  pbl_test_assert_eq(data->crumbs_layer.bg_color.argb, GColorChromeYellow.argb);
  pbl_test_assert_eq(data->crumbs_layer.fg_color.argb, GColorBlack.argb);

  action_menu_close(action_menu, false /* animated */);
}
