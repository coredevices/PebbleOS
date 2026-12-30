/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/resource/resource.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/option_menu_window.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

#include <fake_app_state.h>
#include <fake_content_indicator.h>
#include <fake_graphics_context.h>
#include <fake_rtc.h>
#include <support/fixtures/load_test_resources.h>
#include <support/fixtures/screen_grid.h>

// Stubs
/////////////////////

#include <pbl/util/units.h>

#include <stubs_buffer.h>

// Setup and Teardown
////////////////////////////////////

typedef struct OptionMenuTestData {
  OptionMenu option_menu;
} OptionMenuTestData;

OptionMenuTestData s_data;

PBL_TEST_SETUP(option_menu_window) {
  fake_app_state_init();
  load_system_resources_fixture();

  s_data = (OptionMenuTestData){};
  pbl_realtime_set(3 * PBL_SEC_PER_DAY);
}

PBL_TEST_TEARDOWN(option_menu_window) {
  system_theme_set_content_size(PreferredContentSizeDefault);
}

// Helpers
//////////////////////

typedef struct MenuItemConfig {
  const char *title;
  const char *subtitle;
} MenuItemConfig;

typedef struct MenuConfig {
  OptionMenuCallbacks callbacks;
  const char *title;
  size_t num_items;
  MenuItemConfig *items;
  OptionMenuContentType content_type;
  bool icons_enabled;
} MenuConfig;

static uint16_t prv_menu_get_num_rows(OptionMenu *option_menu, void *context) {
  return ((MenuConfig *)context)->num_items;
}

static void prv_menu_draw_row(OptionMenu *option_menu, GContext *ctx, const Layer *cell_layer,
                              const GRect *cell_frame, uint32_t row, bool selected, void *context) {
  MenuConfig *data = context;
  option_menu_system_draw_row(option_menu, ctx, cell_layer, cell_frame, data->items[row].title,
                              selected, context);
}

static uint16_t prv_menu_get_cell_height(OptionMenu *option_menu, uint16_t row, bool selected,
                                         void *context) {
  MenuConfig *data = context;
  return option_menu_system_cell_height(option_menu, data->items[row].title, selected);
}

static void prv_create_menu_and_render(MenuConfig *config) {
  option_menu_init(&s_data.option_menu);

  const OptionMenuConfig option_menu_config = {
    .title = config->title ?: "Option Menu",
    .content_type = config->content_type,
    .status_colors = {GColorWhite, GColorBlack},
    .highlight_colors = {PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack), GColorWhite},
    .icons_enabled = config->icons_enabled,
  };
  option_menu_configure(&s_data.option_menu, &option_menu_config);

  const OptionMenuCallbacks callbacks = {
    .draw_row = config->callbacks.draw_row ?: prv_menu_draw_row,
    .get_num_rows = config->callbacks.get_num_rows ?: prv_menu_get_num_rows,
    .get_cell_height = config->callbacks.get_cell_height ?: prv_menu_get_cell_height,
  };
  option_menu_set_callbacks(&s_data.option_menu, &callbacks, config);

  window_set_on_screen(&s_data.option_menu.window, true, true);
  window_render(&s_data.option_menu.window, fake_graphics_context_get_context());
}

// Tests
//////////////////////

// These tests test all permutations on all platforms even if the combination on the particular
// platform was not designed and thus does not appear pleasant. Make sure you are looking at the
// combination relevant to your use case when examining the unit test output of Option Menu.

void prv_create_menu_and_render_long_title(bool icons_enabled, const char *title,
                                           bool special_height) {
  prv_create_menu_and_render(&(MenuConfig){
    .title = title,
    .content_type =
        special_height ? OptionMenuContentType_DoubleLine : OptionMenuContentType_Default,
    .num_items = 3,
    .items =
        (MenuItemConfig[]){
          {
            .title = "Allow All Notifications",
          },
          {
            .title = "Allow Phone Calls Only",
          },
          {
            .title = "Mute All Notifications",
          }
        },
    .icons_enabled = icons_enabled,
  });
}

PBL_TEST(option_menu_window, long_title_special_height) {
  prv_create_menu_and_render_long_title(false /* icons_enabled */, "Special Height",
                                        true /* special_height */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

void prv_create_menu_and_render_short_title(bool icons_enabled, const char *title,
                                            bool special_height) {
  prv_create_menu_and_render(&(MenuConfig){
    .title = title,
    .content_type =
        special_height ? OptionMenuContentType_SingleLine : OptionMenuContentType_Default,
    .num_items = 3,
    .items =
        (MenuItemConfig[]){
          {
            .title = "Smaller",
          },
          {
            .title = "Default",
          },
          {
            .title = "Larger",
          }
        },
    .icons_enabled = icons_enabled,
  });
}

PBL_TEST(option_menu_window, short_title_default_height) {
  prv_create_menu_and_render_short_title(false /* icons_enabled */, "Default Height",
                                         false /* special_height */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(option_menu_window, short_title_special_height) {
  prv_create_menu_and_render_short_title(false /* icons_enabled */, "Special Height",
                                         true /* special_height */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

//! More rows than fit, a middle one selected: on round, rows reach the bottom edge of the
//! display and pass under the status bar at the top
PBL_TEST(option_menu_window, many_rows) {
  prv_create_menu_and_render(&(MenuConfig){
    .title = "Many Rows",
    .num_items = 5,
    .items = (MenuItemConfig[]){
      {.title = "Smaller"},
      {.title = "Default"},
      {.title = "Larger"},
      {.title = "Largest"},
      {.title = "Huge"},
    },
  });
  menu_layer_set_selected_index(&s_data.option_menu.menu_layer, MenuIndex(0, 1), MenuRowAlignCenter,
                                false /* animated */);
  window_render(&s_data.option_menu.window, fake_graphics_context_get_context());
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

//! Renders once per content size and checks the screens side by side, from Small
static void prv_render_for_each_size(void (*render)(void), const char *pbi_file) {
  ScreenGrid grid;
  screen_grid_init(&grid, 1);
  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    system_theme_set_content_size(size);
    s_data = (OptionMenuTestData){};
    render();
    screen_grid_add(&grid, fake_graphics_context_get_context(), size, 0);
  }

  screen_grid_check(&grid, pbi_file);
}

static void prv_render_long_title_default_height(void) {
  prv_create_menu_and_render_long_title(false /* icons_enabled */, "Default Height",
                                        false /* special_height */);
}

static void prv_render_long_title_default_height_icons(void) {
  prv_create_menu_and_render_long_title(true /* icons_enabled */, "Default Height",
                                        false /* special_height */);
}

static void prv_render_long_title_special_height_icons(void) {
  prv_create_menu_and_render_long_title(true /* icons_enabled */, "Special Height",
                                        true /* special_height */);
}

static void prv_render_short_title_default_height_icons(void) {
  prv_create_menu_and_render_short_title(true /* icons_enabled */, "Default Height",
                                         false /* special_height */);
}

static void prv_render_short_title_special_height_icons(void) {
  prv_create_menu_and_render_short_title(true /* icons_enabled */, "Special Height",
                                         true /* special_height */);
}

PBL_TEST(option_menu_window, content_sizes_long_title_default_height) {
  prv_render_for_each_size(prv_render_long_title_default_height, TEST_PBI_FILE);
}

PBL_TEST(option_menu_window, content_sizes_long_title_default_height_icons) {
  prv_render_for_each_size(prv_render_long_title_default_height_icons, TEST_PBI_FILE);
}

PBL_TEST(option_menu_window, content_sizes_long_title_special_height_icons) {
  prv_render_for_each_size(prv_render_long_title_special_height_icons, TEST_PBI_FILE);
}

PBL_TEST(option_menu_window, content_sizes_short_title_default_height_icons) {
  prv_render_for_each_size(prv_render_short_title_default_height_icons, TEST_PBI_FILE);
}

PBL_TEST(option_menu_window, content_sizes_short_title_special_height_icons) {
  prv_render_for_each_size(prv_render_short_title_special_height_icons, TEST_PBI_FILE);
}

//! The selected single line row at rest, then after the pause once its overlong title scrolls
//! sideways. Sizes where the title fits and doesn't scroll are blank in the second row.
PBL_TEST(option_menu_window, long_title_single_line_scrolled) {
  MenuConfig config = {
    .title = "Single Line",
    .content_type = OptionMenuContentType_SingleLine,
    .num_items = 3,
    .items = (MenuItemConfig[]){
      {.title = "Allow Notifications From Every App"},
      {.title = "Allow Phone Calls Only"},
      {.title = "Mute All Notifications"},
    },
  };
  GContext *ctx = fake_graphics_context_get_context();
  ScreenGrid grid;
  screen_grid_init_frames(&grid);
  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    system_theme_set_content_size(size);
    s_data = (OptionMenuTestData){};
    prv_create_menu_and_render(&config);
    screen_grid_add(&grid, ctx, size, 0);
    fake_rtc_increment_ticks(PBL_TICK_HZ * 3 / 2);
    window_render(&s_data.option_menu.window, ctx);
    screen_grid_add(&grid, ctx, size, 1);
    // Ends the scroll so the next size starts from the beginning
    option_menu_deinit(&s_data.option_menu);
  }
  screen_grid_check(&grid, TEST_PBI_FILE);
}
