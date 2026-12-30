/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/menu_layer.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <pebble/shell/system_theme_style.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

#include <fake_pfs.h>
#include <fake_resource_syscalls.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <stubs_compiled_with_legacy2_sdk.h>
#include <support/fixtures/load_test_resources.h>
#include <support/fixtures/screen_grid.h>

static bool s_cell_is_highlighted = false;

bool menu_cell_layer_is_highlighted(const Layer *cell_layer) {
  return s_cell_is_highlighted;
}

// Controllable replacement for stubs_pebble_tasks.h so tests can simulate an app task

static PebbleTask s_current_task = PebbleTask_Main;

PebbleTask pebble_task_get_current(void) {
  return s_current_task;
}

struct pbl_thread *pebble_task_get_thread(PebbleTask task) {
  return nullptr;
}

const char *pebble_task_get_name(PebbleTask task) {
  return nullptr;
}

void pebble_task_unregister(PebbleTask task) {
}

//! System install ids are negative, app-db (third-party) install ids are positive
static AppInstallId s_current_process_id = (AppInstallId)(-1);

AppInstallId sys_process_manager_get_current_process_id(void) {
  return s_current_process_id;
}

// Stubs
/////////////////////

// Hide the PBL_WEAK stub so the controllable strong definition above owns the real symbol
#define sys_process_manager_get_current_process_id \
  prv_stubbed_sys_process_manager_get_current_process_id
#undef sys_process_manager_get_current_process_id

void window_long_click_subscribe(ButtonId button_id, uint16_t delay_ms, ClickHandler down_handler,
                                 ClickHandler up_handler) {
}

void window_set_click_config_provider_with_context(Window *window,
                                                   ClickConfigProvider click_config_provider,
                                                   void *context) {
}

void window_set_click_context(ButtonId button_id, void *context) {
}

void window_single_click_subscribe(ButtonId button_id, ClickHandler handler) {
}

void window_single_repeating_click_subscribe(ButtonId button_id, uint16_t repeat_interval_ms,
                                             ClickHandler handler) {
}

// Helper Functions
/////////////////////
#include "../graphics/test_graphics.h"
#include "../graphics/util.h"

// Setup and Teardown
////////////////////////////////////

static FrameBuffer *fb;
static GTextContext s_ctx;

static GBitmap *s_dest_bitmap;

static GBitmap s_tictoc_icon_bitmap;
static GBitmap s_smart_alarm_icon_bitmap;

static void prv_initialize_icons(void) {
  gbitmap_init_with_resource(&s_tictoc_icon_bitmap, RESOURCE_ID_MENU_ICON_TICTOC_WATCH);
  gbitmap_init_with_resource(&s_smart_alarm_icon_bitmap, RESOURCE_ID_SMART_ALARM_ICON_BLACK);
}

PBL_TEST_SETUP(menu_layer_system_cells) {
  process_manager_set_compiled_with_legacy2_sdk(false);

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

  prv_initialize_icons();
}

PBL_TEST_TEARDOWN(menu_layer_system_cells) {
  free(fb);
  fb = nullptr;

  gbitmap_deinit(&s_tictoc_icon_bitmap);
  gbitmap_deinit(&s_smart_alarm_icon_bitmap);

  gbitmap_destroy(s_dest_bitmap);
  s_dest_bitmap = nullptr;
}

// Helpers
//////////////////////

// This struct represents the data for a column of the grid of our resulting test image
typedef struct {
  const char *title_font;
  const char *subtitle_font;
  const char *value_font;
} MenuLayerSystemCellTestColumnData;

static const MenuLayerSystemCellTestColumnData s_menu_system_basic_cell_test_column_data[] = {
  {nullptr, nullptr, nullptr}, // Use the default fonts
};

static const MenuLayerSystemCellTestColumnData s_menu_system_cell_layer_test_column_data[] = {
  {FONT_KEY_GOTHIC_24_BOLD, FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_24_BOLD},
  {FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_24_BOLD, FONT_KEY_GOTHIC_14},
};

// This struct represents the data for a row of the grid of our resulting test image
typedef struct {
  char *title;
  char *subtitle;
  char *value;
  GBitmap *icon;
  MenuCellLayerIconAlign icon_align;
  bool icon_subbitmap;
  GBoxModel *icon_box_model;
  int horizontal_inset;
  bool icon_form_fit;
} MenuLayerSystemCellTestRowData;

#define DEFAULT_ICON_ALIGN PBL_IF_RECT_ELSE(MenuCellLayerIconAlign_Left, MenuCellLayerIconAlign_Top)

static const MenuLayerSystemCellTestRowData s_menu_system_cell_test_row_data[] = {
  {"Star Wars", nullptr, nullptr, nullptr, DEFAULT_ICON_ALIGN},
  {"The Lord of the Rings", "The Fellowship of the Ring", nullptr, nullptr, DEFAULT_ICON_ALIGN},
  {"The Lord of the Rings", nullptr, nullptr, &s_tictoc_icon_bitmap, DEFAULT_ICON_ALIGN},
  {"The Matrix", "Revolutions", nullptr, &s_tictoc_icon_bitmap, DEFAULT_ICON_ALIGN},
  {"8:00 AM", "Weekdays", "OFF", nullptr, DEFAULT_ICON_ALIGN},
  {"8:00 AM", "Weekdays", nullptr, &s_tictoc_icon_bitmap, MenuCellLayerIconAlign_Right},
  {"8:00 AM", "Weekdays", "OFF", &s_smart_alarm_icon_bitmap, MenuCellLayerIconAlign_TopLeft, false,
   &(GBoxModel){.offset = {0, 5}, .margin = {6, 0}}, PBL_IF_ROUND_ELSE(-6, 0), true},
  {"The Lord of the Rings", nullptr, nullptr, &s_tictoc_icon_bitmap, DEFAULT_ICON_ALIGN, true},
  {"The Matrix", "Revolutions", nullptr, &s_tictoc_icon_bitmap, DEFAULT_ICON_ALIGN, true},
};

// We render all of the row data's for each of the following heights
static const int16_t s_menu_system_cell_test_row_heights[] = {
#if PBL_ROUND
  MENU_CELL_ROUND_UNFOCUSED_SHORT_CELL_HEIGHT,
  MENU_CELL_ROUND_UNFOCUSED_TALL_CELL_HEIGHT,
#endif
  0, //!< Will be interpreted as "use menu_cell_basic_cell_height()"
  MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT,
  MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT,
};

#define GRID_CELL_PADDING 5

static int16_t prv_get_row_height_for_index(int i) {
  return (s_menu_system_cell_test_row_heights[i] == 0) ? menu_cell_basic_cell_height()
                                                       : s_menu_system_cell_test_row_heights[i];
}

static int16_t prv_calculate_overall_grid_height(void) {
  int16_t sum = 0;
  const unsigned int num_distinct_rows = PBL_ARRAY_SIZE(s_menu_system_cell_test_row_data);
  const unsigned int num_row_heights = PBL_ARRAY_SIZE(s_menu_system_cell_test_row_heights);
  for (int i = 0; i < num_row_heights; i++) {
    sum += GRID_CELL_PADDING + prv_get_row_height_for_index(i);
  }
  return (sum * num_distinct_rows) + GRID_CELL_PADDING;
}

typedef enum MenuCellType {
  MenuCellType_Basic,
  MenuCellType_BasicCustom,
  MenuCellType_CellLayer,
} MenuCellType;

//! Allows testing other cell drawing functions using MenuCellLayerConfig
static void prv_menu_cell_draw_dispatch(GContext *ctx, Layer *cell_layer, MenuCellType cell_type,
                                        const MenuCellLayerConfig *config, bool icon_subbitmap) {
  GRect old_icon_bounds = GRectZero;
  if (config->icon) {
    old_icon_bounds = config->icon->bounds;
    if (icon_subbitmap) {
      gpoint_add_eq(&config->icon->bounds.origin, GPoint(4, 4));
      config->icon->bounds.size.w -= 8;
      config->icon->bounds.size.h -= 8;
    }
  }
  switch (cell_type) {
    case MenuCellType_Basic:
      // These should be ignored, we want to make sure they are!
      menu_cell_basic_draw(ctx, cell_layer, config->title, config->subtitle, config->icon);
      break;
    case MenuCellType_BasicCustom:
      menu_cell_basic_draw_custom(
          ctx, cell_layer, config->title_font, config->title, config->value_font, config->value,
          config->subtitle_font, config->subtitle, config->icon,
          (config->icon_align == MenuCellLayerIconAlign_Right), config->overflow_mode);
      break;
    case MenuCellType_CellLayer:
      menu_cell_layer_draw(ctx, cell_layer, config);
      break;
  }

  if (config->icon) {
    config->icon->bounds = old_icon_bounds;
  }
}

static void prv_draw_cell(MenuCellType cell_type, const GRect *cell_bounds,
                          const MenuLayerSystemCellTestRowData *row_data,
                          const MenuLayerSystemCellTestColumnData *column_data, bool is_selected) {
  s_ctx.gcontext.draw_state.drawing_box.origin = cell_bounds->origin;
  const GRect cell_frame = GRect(0, 0, cell_bounds->size.w, cell_bounds->size.h);

  const GColor background_color = is_selected ? GColorCobaltBlue : GColorWhite;
  graphics_context_set_fill_color(&s_ctx.gcontext, background_color);
  graphics_fill_rect(&s_ctx.gcontext, &cell_frame);

  const GColor foreground_color = is_selected ? GColorWhite : GColorBlack;
  graphics_context_set_text_color(&s_ctx.gcontext, foreground_color);
  graphics_context_set_tint_color(&s_ctx.gcontext, foreground_color);
  graphics_context_set_stroke_color(&s_ctx.gcontext, foreground_color);

  Layer cell_layer;
  layer_init(&cell_layer, &cell_frame);
  cell_layer.is_highlighted = is_selected;
  s_cell_is_highlighted = is_selected;

  const MenuCellLayerConfig config = {
    .title_font =
        column_data->title_font ? fonts_get_system_font(column_data->title_font) : nullptr,
    .subtitle_font =
        column_data->subtitle_font ? fonts_get_system_font(column_data->subtitle_font) : nullptr,
    .value_font =
        column_data->value_font ? fonts_get_system_font(column_data->value_font) : nullptr,
    .title = row_data->title,
    .subtitle = row_data->subtitle,
    .value = row_data->value,
    .icon = row_data->icon,
    .icon_align = row_data->icon_align,
    .icon_box_model = row_data->icon_box_model,
    .icon_form_fit = row_data->icon_form_fit,
    .horizontal_inset = row_data->horizontal_inset,
    .overflow_mode = GTextOverflowModeFill,
  };
  prv_menu_cell_draw_dispatch(&s_ctx.gcontext, &cell_layer, cell_type, &config,
                              row_data->icon_subbitmap);
}

void prv_prepare_canvas_and_render_cells(MenuCellType cell_type, int16_t cell_width,
                                         const MenuLayerSystemCellTestColumnData *columns,
                                         unsigned int num_columns, bool is_legacy2) {
  gbitmap_destroy(s_dest_bitmap);

  const unsigned int num_row_heights = PBL_ARRAY_SIZE(s_menu_system_cell_test_row_heights);
  const unsigned int num_rows = PBL_ARRAY_SIZE(s_menu_system_cell_test_row_data);

  // Multiply num_columns * 2 to account for drawing both focused and unfocused side-by-side
  const int num_columns_accounting_for_focused_unfocused = num_columns * 2;
  const int16_t bitmap_width =
      (cell_width * num_columns_accounting_for_focused_unfocused) +
      (GRID_CELL_PADDING * (num_columns_accounting_for_focused_unfocused + 1));
  const int16_t bitmap_height = prv_calculate_overall_grid_height();
  const GSize bitmap_size = GSize(bitmap_width, bitmap_height);
  s_dest_bitmap =
      gbitmap_create_blank(bitmap_size, PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBitmapFormat1Bit));

  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box.size = bitmap_size;
  s_ctx.gcontext.draw_state.drawing_box.size = bitmap_size;

  // Fill the bitmap with pink so it's easier to see errors
  memset(s_dest_bitmap->addr, GColorShockingPinkARGB8,
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);

  process_manager_set_compiled_with_legacy2_sdk(is_legacy2);

  int16_t y_offset = 0;
  for (unsigned int row_index = 0; row_index < num_rows; row_index++) {
    const MenuLayerSystemCellTestRowData row_data = s_menu_system_cell_test_row_data[row_index];
    for (unsigned int row_height_index = 0; row_height_index < num_row_heights;
         row_height_index++) {
      y_offset += GRID_CELL_PADDING;
      const int16_t row_height = prv_get_row_height_for_index(row_height_index);
      for (unsigned int column_index = 0; column_index < num_columns; column_index++) {
        const MenuLayerSystemCellTestColumnData column_data = columns[column_index];

        int16_t x_offset =
            GRID_CELL_PADDING + column_index * ((GRID_CELL_PADDING + cell_width) * 2);

        GRect cell_bounds = GRect(x_offset, y_offset, cell_width, row_height);
        prv_draw_cell(cell_type, &cell_bounds, &row_data, &column_data, true);
        cell_bounds.origin.x += cell_width + GRID_CELL_PADDING;
        prv_draw_cell(cell_type, &cell_bounds, &row_data, &column_data, false);
      }
      y_offset += row_height;
    }
  }

  process_manager_set_compiled_with_legacy2_sdk(false);
}

// Tests
//////////////////////

PBL_TEST(menu_layer_system_cells, basic_cell_width_144_legacy2) {
#if defined(CONFIG_PLATFORM_FLINT)
  // NOTE: The generated bitmap will look really funky because it's rendering 8bit gbitmaps as
  //       1bit due to the legacy2 check in gbitmap_get_format. This is normal and expected.

  const int16_t cell_width = 144;
  prv_prepare_canvas_and_render_cells(MenuCellType_Basic, cell_width,
                                      s_menu_system_basic_cell_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_basic_cell_test_column_data),
                                      /* is_legacy2 */ true);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(menu_layer_system_cells, basic_cell_width_144) {
  const int16_t cell_width = 144;
  prv_prepare_canvas_and_render_cells(MenuCellType_Basic, cell_width,
                                      s_menu_system_basic_cell_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_basic_cell_test_column_data),
                                      /* is_legacy2 */ false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(menu_layer_system_cells, basic_custom_cell_width_144) {
  const int16_t cell_width = 144;
  prv_prepare_canvas_and_render_cells(MenuCellType_BasicCustom, cell_width,
                                      s_menu_system_cell_layer_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_cell_layer_test_column_data),
                                      /* is_legacy2 */ false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(menu_layer_system_cells, cell_width_32) {
#if PBL_ROUND
  const int16_t cell_width = 32;
  prv_prepare_canvas_and_render_cells(MenuCellType_CellLayer, cell_width,
                                      s_menu_system_cell_layer_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_cell_layer_test_column_data),
                                      /* is_legacy2 */ false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(menu_layer_system_cells, cell_width_100) {
  const int16_t cell_width = 100;
  prv_prepare_canvas_and_render_cells(MenuCellType_CellLayer, cell_width,
                                      s_menu_system_cell_layer_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_cell_layer_test_column_data),
                                      /* is_legacy2 */ false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(menu_layer_system_cells, cell_width_144) {
  const int16_t cell_width = 144;
  prv_prepare_canvas_and_render_cells(MenuCellType_CellLayer, cell_width,
                                      s_menu_system_cell_layer_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_cell_layer_test_column_data),
                                      /* is_legacy2 */ false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(menu_layer_system_cells, cell_width_180) {
  const int16_t cell_width = 180;
  prv_prepare_canvas_and_render_cells(MenuCellType_CellLayer, cell_width,
                                      s_menu_system_cell_layer_test_column_data,
                                      PBL_ARRAY_SIZE(s_menu_system_cell_layer_test_column_data),
                                      /* is_legacy2 */ false);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

//! Renders the basic cell rows once per PreferredContentSize (columns, focused and unfocused
//! side-by-side) to verify that fonts and cell heights follow the user's content size.
PBL_TEST(menu_layer_system_cells, basic_cell_content_sizes) {
  const int16_t cell_width = 144;
  const unsigned int num_rows = PBL_ARRAY_SIZE(s_menu_system_cell_test_row_data);

  gbitmap_destroy(s_dest_bitmap);

  // Two cells (focused and unfocused) per content size column
  const int num_cell_columns = NumPreferredContentSizes * 2;
  const int16_t bitmap_width =
      (cell_width * num_cell_columns) + (GRID_CELL_PADDING * (num_cell_columns + 1));

  // Cell heights follow the content size, so size the canvas for the tallest column
  int16_t bitmap_height = 0;
  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    system_theme_set_content_size(size);
    const int16_t column_height =
        GRID_CELL_PADDING + (num_rows * (menu_cell_basic_cell_height() + GRID_CELL_PADDING));
    bitmap_height = PBL_MAX(bitmap_height, column_height);
  }

  const GSize bitmap_size = GSize(bitmap_width, bitmap_height);
  s_dest_bitmap =
      gbitmap_create_blank(bitmap_size, PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBitmapFormat1Bit));

  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box.size = bitmap_size;
  s_ctx.gcontext.draw_state.drawing_box.size = bitmap_size;

  // Fill the bitmap with pink so it's easier to see errors
  memset(s_dest_bitmap->addr, GColorShockingPinkARGB8,
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);

  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    system_theme_set_content_size(size);
    const int16_t row_height = menu_cell_basic_cell_height();
    const int16_t x_offset = GRID_CELL_PADDING + (size * ((GRID_CELL_PADDING + cell_width) * 2));
    int16_t y_offset = 0;
    for (unsigned int row_index = 0; row_index < num_rows; row_index++) {
      y_offset += GRID_CELL_PADDING;
      GRect cell_bounds = GRect(x_offset, y_offset, cell_width, row_height);
      prv_draw_cell(MenuCellType_Basic, &cell_bounds, &s_menu_system_cell_test_row_data[row_index],
                    &s_menu_system_basic_cell_test_column_data[0], true /* is_selected */);
      cell_bounds.origin.x += cell_width + GRID_CELL_PADDING;
      prv_draw_cell(MenuCellType_Basic, &cell_bounds, &s_menu_system_cell_test_row_data[row_index],
                    &s_menu_system_basic_cell_test_column_data[0], false /* is_selected */);
      y_offset += row_height;
    }
  }

  // The content size setting leaks across tests in this process, restore it before checking
  system_theme_set_content_size(PreferredContentSizeDefault);

  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

//! Highlighted text that doesn't fit shows an ellipsis, then scrolls sideways after a pause.
//! Columns: start, mid-scroll, and a third-party app at the same time, which never scrolls.
PBL_TEST(menu_layer_system_cells, scrolling_text) {
#if PBL_RECT
  const int16_t cell_width = 144;
  const MenuLayerSystemCellTestRowData rows[] = {
    {"The Lord of the Rings", nullptr, nullptr, nullptr, DEFAULT_ICON_ALIGN},
    {"The Lord of the Rings", "The Fellowship of the Ring", nullptr, nullptr, DEFAULT_ICON_ALIGN},
    {"Star Wars", "The Empire Strikes Back", nullptr, &s_tictoc_icon_bitmap, DEFAULT_ICON_ALIGN},
  };
  const int num_columns = 3;
  const int16_t row_height = menu_cell_basic_cell_height();

  gbitmap_destroy(s_dest_bitmap);
  const GSize bitmap_size =
      GSize(GRID_CELL_PADDING + num_columns * (cell_width + GRID_CELL_PADDING),
            GRID_CELL_PADDING + PBL_ARRAY_SIZE(rows) * (row_height + GRID_CELL_PADDING));
  s_dest_bitmap =
      gbitmap_create_blank(bitmap_size, PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBitmapFormat1Bit));
  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box.size = bitmap_size;
  s_ctx.gcontext.draw_state.drawing_box.size = bitmap_size;
  memset(s_dest_bitmap->addr, GColorShockingPinkARGB8,
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);

  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(rows); i++) {
    GRect cell_bounds =
        GRect(GRID_CELL_PADDING, GRID_CELL_PADDING + i * (row_height + GRID_CELL_PADDING),
              cell_width, row_height);
    fake_rtc_set_ticks(0);
    prv_draw_cell(MenuCellType_Basic, &cell_bounds, &rows[i],
                  &s_menu_system_basic_cell_test_column_data[0], true /* is_selected */);

    // Past the 800 ms pause
    fake_rtc_set_ticks(PBL_TICK_HZ * 3 / 2);
    cell_bounds.origin.x += cell_width + GRID_CELL_PADDING;
    prv_draw_cell(MenuCellType_Basic, &cell_bounds, &rows[i],
                  &s_menu_system_basic_cell_test_column_data[0], true /* is_selected */);

    s_current_task = PebbleTask_App;
    s_current_process_id = (AppInstallId)1;
    cell_bounds.origin.x += cell_width + GRID_CELL_PADDING;
    prv_draw_cell(MenuCellType_Basic, &cell_bounds, &rows[i],
                  &s_menu_system_basic_cell_test_column_data[0], true /* is_selected */);
    s_current_task = PebbleTask_Main;
    s_current_process_id = (AppInstallId)(-1);
  }

  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
#endif
}

//! Third-party apps must keep the runtime platform's default cell dimensions no matter what
//! content size the user prefers.
PBL_TEST(menu_layer_system_cells, third_party_app_keeps_platform_default) {
  // Simulate a third-party app: app task with an app-db (positive) install id
  s_current_task = PebbleTask_App;
  s_current_process_id = (AppInstallId)1;

  // Capture the dimensions before changing the user's content size preference
  system_theme_set_content_size(PreferredContentSizeDefault);
  const int16_t default_basic_cell_height = menu_cell_basic_cell_height();
  const int16_t default_small_cell_height = menu_cell_small_cell_height();
  const int16_t default_horizontal_inset = menu_cell_basic_horizontal_inset();
  // 144x168 displays default to Medium, the others to Large
  const bool default_is_medium = (PreferredContentSizeDefault == PreferredContentSizeMedium);
  pbl_test_assert_eq(default_basic_cell_height, default_is_medium ? 44 : 61);
  pbl_test_assert_eq(default_small_cell_height, default_is_medium ? 34 : 42);
  pbl_test_assert_eq(default_horizontal_inset, default_is_medium ? 5 : 10);

  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    system_theme_set_content_size(size);
    pbl_test_assert_eq(menu_cell_basic_cell_height(), default_basic_cell_height);
    pbl_test_assert_eq(menu_cell_small_cell_height(), default_small_cell_height);
    pbl_test_assert_eq(menu_cell_basic_horizontal_inset(), default_horizontal_inset);
  }

  // Positive control: a system process follows the content size
  system_theme_set_content_size(PreferredContentSizeExtraLarge);
  s_current_task = PebbleTask_Main;
  pbl_test_assert_eq(
      menu_cell_basic_cell_height(),
      system_theme_get_style_for_size(PreferredContentSizeExtraLarge)->menu_cell.basic_cell_height);

  // Restore process identity and content size for subsequent tests
  s_current_process_id = (AppInstallId)(-1);
  system_theme_set_content_size(PreferredContentSizeDefault);
}

PBL_TEST(menu_layer_system_cells, system_cell_heights) {
  const int16_t expected_heights[NumPreferredContentSizes] = {
    PBL_IF_RECT_ELSE(42, 44),
    44,
#if defined(CONFIG_PLATFORM_FLINT)
    60,
#else
    PBL_IF_RECT_ELSE(50, 61),
#endif
    PBL_IF_RECT_ELSE(64, 85),
  };
  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    system_theme_set_content_size(size);
    pbl_test_assert_eq(menu_cell_basic_cell_height(), expected_heights[size]);
  }
  system_theme_set_content_size(PreferredContentSizeDefault);
}

static unsigned int prv_count_basic_cell_foreground(int16_t cell_height, const char *title,
                                                    const char *subtitle, GFont subtitle_font,
                                                    GBitmap *icon, bool selected,
                                                    GRect *foreground_bounds) {
  const int16_t width = 144;
  GBitmap *bitmap = gbitmap_create_blank(GSize(width, 128),
                                         PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBitmapFormat1Bit));
  pbl_test_assert(bitmap);
  memset(bitmap->addr, PBL_IF_COLOR_ELSE(GColorWhiteARGB8, 0xff),
         bitmap->row_size_bytes * bitmap->bounds.size.h);

  const GBitmap previous_bitmap = s_ctx.gcontext.dest_bitmap;
  const GRect previous_clip_box = s_ctx.gcontext.draw_state.clip_box;
  const GRect previous_drawing_box = s_ctx.gcontext.draw_state.drawing_box;
  s_ctx.gcontext.dest_bitmap = *bitmap;
  s_ctx.gcontext.draw_state.clip_box = GRect(0, 0, width, cell_height);
  s_ctx.gcontext.draw_state.drawing_box = s_ctx.gcontext.draw_state.clip_box;
  graphics_context_set_text_color(&s_ctx.gcontext, GColorBlack);
  graphics_context_set_tint_color(&s_ctx.gcontext, GColorBlack);
  s_cell_is_highlighted = selected;

  Layer layer;
  layer_init(&layer, &s_ctx.gcontext.draw_state.clip_box);
  layer.is_highlighted = selected;
  menu_cell_basic_draw_custom(&s_ctx.gcontext, &layer, nullptr, title, nullptr, nullptr,
                              subtitle_font, subtitle, icon, false, GTextOverflowModeFill);

  unsigned int foreground_pixels = 0;
  int16_t min_x = width;
  int16_t min_y = bitmap->bounds.size.h;
  int16_t max_x = -1;
  int16_t max_y = -1;
  for (int16_t y = 0; y < bitmap->bounds.size.h; y++) {
    const uint8_t *row = (uint8_t *)bitmap->addr + y * bitmap->row_size_bytes;
    for (int16_t x = 0; x < width; x++) {
      if (PBL_IF_COLOR_ELSE(row[x] == GColorBlackARGB8, !((row[x / 8] >> (x % 8)) & 1))) {
        foreground_pixels++;
        min_x = PBL_MIN(min_x, x);
        min_y = PBL_MIN(min_y, y);
        max_x = PBL_MAX(max_x, x);
        max_y = PBL_MAX(max_y, y);
      }
    }
  }

  if (foreground_bounds) {
    *foreground_bounds =
        foreground_pixels ? GRect(min_x, min_y, max_x - min_x + 1, max_y - min_y + 1) : GRectZero;
  }

  s_ctx.gcontext.dest_bitmap = previous_bitmap;
  s_ctx.gcontext.draw_state.clip_box = previous_clip_box;
  s_ctx.gcontext.draw_state.drawing_box = previous_drawing_box;
  gbitmap_destroy(bitmap);
  return foreground_pixels;
}

PBL_TEST(menu_layer_system_cells, basic_height_preserves_accents_and_descenders) {
  const char *titles[NumPreferredContentSizes] = {"Ůgj", "Ůĺgj", "Ůĺgj", "ŐŰgj"};
  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    system_theme_set_content_size(size);
    for (int selected = 0; selected <= 1; selected++) {
      GBitmap *icon = PBL_IF_RECT_ELSE(&s_tictoc_icon_bitmap, nullptr);
      const unsigned int reference_pixels = prv_count_basic_cell_foreground(
          128, titles[size], "ÿģĳ,", nullptr, icon, selected, nullptr);
      const unsigned int actual_pixels = prv_count_basic_cell_foreground(
          menu_cell_basic_cell_height(), titles[size], "ÿģĳ,", nullptr, icon, selected, nullptr);
      pbl_test_assert(reference_pixels > 0);
      pbl_test_assert_eq(actual_pixels, reference_pixels);
    }
  }
  system_theme_set_content_size(PreferredContentSizeDefault);
}

PBL_TEST(menu_layer_system_cells, caption_rows_preserve_accents_and_descenders) {
  const char *titles[NumPreferredContentSizes] = {"Ůgj", "Ůĺgj", "Ůĺgj", "ŐŰgj"};
  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    system_theme_set_content_size(size);
    GFont caption_font = system_theme_get_font(TextStyleFont_Caption);
    GFont subtitle_font = system_theme_get_font(TextStyleFont_MenuCellSubtitle);
    const int16_t saved_height =
        PBL_MAX(0, fonts_get_font_height(subtitle_font) - fonts_get_font_height(caption_font));
    const unsigned int reference_pixels = prv_count_basic_cell_foreground(
        128, titles[size], "ÿgj,", caption_font, nullptr, true, nullptr);
    const unsigned int actual_pixels =
        prv_count_basic_cell_foreground(menu_cell_basic_cell_height() - saved_height, titles[size],
                                        "ÿgj,", caption_font, nullptr, true, nullptr);
    pbl_test_assert(reference_pixels > 0);
    pbl_test_assert_eq(actual_pixels, reference_pixels);
  }
  system_theme_set_content_size(PreferredContentSizeDefault);
}

PBL_TEST(menu_layer_system_cells, larger_two_line_cell_has_matching_padding) {
#ifdef CONFIG_PLATFORM_FLINT
  system_theme_set_content_size(PreferredContentSizeLarge);
  const int16_t height = menu_cell_basic_cell_height();
  GRect foreground;
  prv_count_basic_cell_foreground(height, "Backlight", "Standard", nullptr, nullptr, true,
                                  &foreground);
  pbl_test_assert(foreground.size.h > 0);
  pbl_test_assert(foreground.origin.x >= menu_cell_basic_horizontal_inset());
  pbl_test_assert_eq(foreground.origin.y, foreground.origin.x);
  pbl_test_assert_eq(height - foreground.origin.y - foreground.size.h, foreground.origin.x);
  system_theme_set_content_size(PreferredContentSizeDefault);
#endif
}

//! A screen of rows with only a title, as Settings and Quiet Time list them, at each size
PBL_TEST(menu_layer_system_cells, single_line_content_sizes) {
  static const char *const titles[] = {
    "Notifications", "Bluetooth", "Quiet Time", "Display", "Timeline", "Health", "System",
  };
  ScreenGrid grid;
  screen_grid_init(&grid, 1);

  gbitmap_destroy(s_dest_bitmap);
  s_dest_bitmap = gbitmap_create_blank(DISP_FRAME.size,
                                       PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBitmapFormat1Bit));
  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box = DISP_FRAME;
  s_ctx.gcontext.draw_state.drawing_box = DISP_FRAME;

  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    system_theme_set_content_size(size);
    const int16_t row_height = menu_cell_basic_cell_height();
    int16_t y_offset = 0;
    for (unsigned int i = 0; i < PBL_ARRAY_SIZE(titles); i++) {
      const MenuLayerSystemCellTestRowData row_data = {
        .title = (char *)titles[i],
        .icon_align = DEFAULT_ICON_ALIGN,
      };
      const GRect cell_bounds = GRect(0, y_offset, PBL_DISPLAY_WIDTH, row_height);
      prv_draw_cell(MenuCellType_Basic, &cell_bounds, &row_data,
                    &s_menu_system_basic_cell_test_column_data[0], i == 0 /* is_selected */);
      y_offset += row_height;
    }
    s_ctx.gcontext.draw_state.drawing_box = DISP_FRAME;
    screen_grid_add(&grid, &s_ctx.gcontext, size, 0);
  }

  // The content size setting leaks across tests in this process, restore it before checking
  system_theme_set_content_size(PreferredContentSizeDefault);

  screen_grid_check(&grid, TEST_PBI_FILE);
}
