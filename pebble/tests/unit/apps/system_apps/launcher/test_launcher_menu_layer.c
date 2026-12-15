/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>
#include <pbl/util/testing.h>

#include <apps/normal/system/launcher/default/menu_layer.h>
#include <pbl_test.h>
#include <pebble/applib/app_glance.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/ui/vibes.h>
#include <pebble/apps/system/launcher/default/menu_layer.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/services/app_glances/app_glance_service.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/blob_db/app_glance_db.h>
#include <pebble/shell/prefs.h>
#include <resource/resource_ids.auto.h>

static GTextContext s_ctx;

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_settings.h>
#include <fake_spi_flash.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <support/fixtures/load_test_resources.h>
#include <support/fixtures/screen_grid.h>

extern const uint16_t g_timeline_resources[][TimelineResourceSizeCount];
#define TIMELINE_RESOURCE_TEST_FAKE_PNG (9999 | 0x80000000)

//! Add more values to this enum and the array below to add new apps to the launcher in these
//! unit tests.
typedef enum LauncherMenuLayerTestApp {
  LauncherMenuLayerTestApp_Watchfaces,
  LauncherMenuLayerTestApp_LongTitle,
  LauncherMenuLayerTestApp_InteriorApp,
  LauncherMenuLayerTestApp_Travel,
  LauncherMenuLayerTestApp_NoIcon,

  LauncherMenuLayerTestAppCount
} LauncherMenuLayerTestApp;

typedef struct LauncherMenuLayerTestAppNode {
  AppMenuNode node;
  uint32_t bitmap_icon_resource_id;
  uint32_t pdc_icon_resource_id;
  uint32_t bitmap_slice_icon_resource_id;
  uint32_t pdc_slice_icon_resource_id;
} LauncherMenuLayerTestAppNode;

static bool s_use_pdc_icons;
//! Replaces the Watchfaces row with Settings, whose glance shows the battery
static bool s_show_settings_app;

static const LauncherMenuLayerTestAppNode s_fake_app_nodes[LauncherMenuLayerTestAppCount] = {
  [LauncherMenuLayerTestApp_Watchfaces] = {
    .node = {
      .name = "Watchfaces",
      .uuid = (Uuid) {0xc3, 0xcf, 0xda, 0xa9, 0x76, 0x1f, 0x49, 0x89,
                      0x99, 0x4c, 0x30, 0x13, 0xcd, 0xc3, 0xef, 0xb9},
    },
    .bitmap_icon_resource_id = RESOURCE_ID_MENU_LAYER_GENERIC_WATCHFACE_ICON,
    .pdc_icon_resource_id = RESOURCE_ID_ALARM_CLOCK_TINY,
    .bitmap_slice_icon_resource_id = TIMELINE_RESOURCE_TEST_FAKE_PNG,
    .pdc_slice_icon_resource_id = TIMELINE_RESOURCE_BASKETBALL,
  },
  [LauncherMenuLayerTestApp_LongTitle] = {
    .node = {
      .name = "Really really long title",
      .uuid = (Uuid) {0xd4, 0x17, 0x61, 0x3c, 0x43, 0x31, 0x44, 0x90,
                      0xa1, 0x68, 0xf2, 0x46, 0x53, 0xd3, 0x76, 0x3a},
    },
    // these icons are too big and will be replaced with the generic app icon
    .bitmap_icon_resource_id = RESOURCE_ID_SETTINGS_ICON_BLUETOOTH,
    .pdc_icon_resource_id = RESOURCE_ID_AMERICAN_FOOTBALL_SMALL,
    .bitmap_slice_icon_resource_id = TIMELINE_RESOURCE_TEST_FAKE_PNG,
    .pdc_slice_icon_resource_id = TIMELINE_RESOURCE_BASKETBALL,
  },
  [LauncherMenuLayerTestApp_InteriorApp] = {
    .node = {
      .name = "Interior App",
      .uuid = (Uuid) {0x11, 0xcf, 0xac, 0x66, 0x29, 0x9c, 0x4a, 0xa6,
                      0x94, 0x5d, 0xf0, 0x53, 0x6e, 0xd1, 0x4e, 0xe8},
    },
    // these icons are too big and will be replaced with the generic app icon
    .bitmap_icon_resource_id = RESOURCE_ID_SETTINGS_ICON_BLUETOOTH_ALT,
    .pdc_icon_resource_id = RESOURCE_ID_BASEBALL_GAME_SMALL,
    .bitmap_slice_icon_resource_id = TIMELINE_RESOURCE_TEST_FAKE_PNG,
    .pdc_slice_icon_resource_id = TIMELINE_RESOURCE_BASKETBALL,
  },
  [LauncherMenuLayerTestApp_Travel] = {
    .node = {
      .name = "Travel",
      .uuid = (Uuid) {0x27, 0x53, 0xd0, 0xc, 0x65, 0xbb, 0x41, 0x83,
                      0x9c, 0xf1, 0x17, 0x3e, 0x6, 0xdf, 0xda, 0xde},
    },
    .bitmap_icon_resource_id = RESOURCE_ID_SETTINGS_ICON_AIRPLANE,
    .pdc_icon_resource_id = RESOURCE_ID_SCHEDULED_FLIGHT_TINY,
    .bitmap_slice_icon_resource_id = TIMELINE_RESOURCE_TEST_FAKE_PNG,
    .pdc_slice_icon_resource_id = TIMELINE_RESOURCE_BASKETBALL,
  },
  [LauncherMenuLayerTestApp_NoIcon] = {
    .node = {
      .name = "No Icon",
      .uuid = (Uuid) {0x7f, 0x4f, 0xc1, 0x32, 0x32, 0x78, 0x47, 0xec,
                      0x91, 0x64, 0xf1, 0x76, 0xf9, 0xea, 0x1f, 0xc2},
    },
  }
};

AppMenuNode *app_menu_data_source_get_node_at_index(AppMenuDataSource *source, uint16_t row_index) {
  pbl_test_assert(source);
  pbl_test_assert(row_index < PBL_ARRAY_SIZE(s_fake_app_nodes));
  const LauncherMenuLayerTestAppNode *test_node = &s_fake_app_nodes[row_index];
  static AppMenuNode node_copy;
  node_copy = test_node->node;
  if (s_show_settings_app && (row_index == LauncherMenuLayerTestApp_Watchfaces)) {
    node_copy.name = "Settings";
    node_copy.uuid = (Uuid){0x07, 0xe0, 0xd9, 0xcb, 0x89, 0x57, 0x4b, 0xf7,
                            0x9d, 0x42, 0x35, 0xbf, 0x47, 0xca, 0xad, 0xfe};
  }
  node_copy.icon_resource_id =
      s_use_pdc_icons ? test_node->pdc_icon_resource_id : test_node->bitmap_icon_resource_id;
  return &node_copy;
}

uint16_t app_menu_data_source_get_count(AppMenuDataSource *source) {
  pbl_test_assert(source);
  return PBL_ARRAY_SIZE(s_fake_app_nodes);
}

static GBitmap s_default_app_icon_bitmap;
void app_menu_data_source_enable_icons(AppMenuDataSource *source, uint32_t fallback_icon_id) {
  pbl_test_assert(source);
  source->show_icons = true;
  gbitmap_deinit(&s_default_app_icon_bitmap);
  gbitmap_init_with_resource_system(&s_default_app_icon_bitmap, SYSTEM_APP, fallback_icon_id);
  source->default_icon = &s_default_app_icon_bitmap;
}

static GBitmap s_app_icon_bitmap;
GBitmap *app_menu_data_source_get_node_icon(AppMenuDataSource *source, AppMenuNode *node) {
  pbl_test_assert(source);
  pbl_test_assert(node);

  if (!node->icon_resource_id) {
    return &s_default_app_icon_bitmap;
  }

  gbitmap_deinit(&s_app_icon_bitmap);
  gbitmap_init_with_resource(&s_app_icon_bitmap, node->icon_resource_id);
  return &s_app_icon_bitmap;
}

//! We use this function in the app glance service to create a key (the install ID) for an app
//! glance cache entry; just fake it by constructing a 32-bit number from the first 4 bytes of the
//! app's UUID
AppInstallId app_install_get_id_for_uuid(const Uuid *uuid) {
  if (!uuid) {
    return INSTALL_ID_INVALID;
  }
  return ((uuid->byte3 << 24) | (uuid->byte2 << 16) | (uuid->byte1 << 8) | uuid->byte0);
}

bool timeline_resources_get_id_system(TimelineResourceId timeline_id, TimelineResourceSize size,
                                      ResAppNum res_app_num, AppResourceInfo *res_info_out) {
  if (timeline_id == TIMELINE_RESOURCE_TEST_FAKE_PNG) {
    // random PNG resource for testing since no timeline resources use PNGs
    res_info_out->res_id = RESOURCE_ID_MUSIC_APP_GLANCE_PLAY;
  } else {
    res_info_out->res_id = g_timeline_resources[timeline_id & 0x7FFFFFFF][size];
  }
  return true;
}

bool timeline_resources_is_system(TimelineResourceId timeline_id) {
  return false;
}

// Stubs
/////////////////////

GColor shell_prefs_get_theme_highlight_color(void) {
  // Black and white displays always highlight in black
  return PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack);
}

GColor system_theme_get_highlight_color(void) {
  return shell_prefs_get_theme_highlight_color();
}

bool alerts_preferences_get_notification_alternative_design(void) {
  return false;
}

MenuScrollVibeBehavior shell_prefs_get_menu_scroll_vibe_behavior(void) {
  return MenuScrollNoVibe;
}

bool shell_prefs_get_menu_scroll_wrap_around_enable(void) {
  return false;
}

static PreferredContentSize s_content_size;

static BatteryChargeState s_battery_state;

BatteryChargeState battery_state_service_peek(void) {
  return s_battery_state;
}

PreferredContentSize system_theme_get_content_size(void) {
  return s_content_size;
}

void vibes_enqueue_custom_pattern(VibePattern pattern) {
}

// We can't include stubs_process_manager.h because it conflicts with the two helper includes below
bool process_manager_call(PebbleTask task, pbl_work_call_fn_t callback, void *data) {
  return true;
}

//! The last timer registered with a non-zero timeout for each callback data, 0 for none
static const void *s_timer_data;
static uint32_t s_timer_timeout_ms;

AppTimer *app_timer_register(uint32_t timeout_ms, AppTimerCallback callback, void *callback_data) {
  if (timeout_ms != 0) {
    s_timer_data = callback_data;
    s_timer_timeout_ms = timeout_ms;
  }
  return nullptr;
}

// Helper Functions
/////////////////////

#include "../../../graphics/test_graphics.h"
#include "../../../graphics/util.h"

// Setup and Teardown
////////////////////////////////////

static FrameBuffer *fb = nullptr;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(launcher_menu_layer) {
  // Setup framebuffer and graphics context
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_gcontext_init(&s_ctx, fb);
  graphics_context_set_antialiased(&s_ctx.gcontext, true);

  // Setup resources
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();

  // Setup content indicators buffer
  ContentIndicatorsBuffer *buffer = content_indicator_get_current_buffer();
  content_indicator_init_buffer(buffer);

  // Setup AppGlanceDB
  fake_settings_reset();
  app_glance_db_init();

  // Setup AppGlanceService
  app_glance_service_init();

  // Default to showing bitmap icons
  s_use_pdc_icons = false;

  s_content_size = PreferredContentSizeDefault;
  s_show_settings_app = false;
  s_battery_state = (BatteryChargeState){.charge_percent = 60};
  fake_rtc_init(0, 0);
  s_timer_data = nullptr;
  s_timer_timeout_ms = 0;
}

void app_glance_db_deinit(void);

PBL_TEST_TEARDOWN(launcher_menu_layer) {
  app_glance_db_deinit();
  gbitmap_deinit(&s_app_icon_bitmap);
  gbitmap_deinit(&s_default_app_icon_bitmap);
  free(fb);
}

// Helpers
//////////////////////

//! Declared PBL_T_STATIC in launcher_menu_layer.c so we can easily change the launcher's selected
//! index from unit tests without also specifying the y offset for the scroll layer that is required
//! by `launcher_menu_layer_set_selection_state()`.
void prv_launcher_menu_layer_set_selection_index(LauncherMenuLayer *launcher_menu_layer,
                                                 uint16_t index, MenuRowAlign row_align,
                                                 bool animated);

//! Renders the launcher with the selected glance elapsed_ms into its selection animation
static void prv_render_launcher_menu_layer_at(uint16_t selected_index, uint32_t elapsed_ms) {
  AppMenuDataSource data_source = {};
  app_menu_data_source_init(&data_source, nullptr, nullptr);
  app_menu_data_source_enable_icons(&data_source, RESOURCE_ID_MENU_LAYER_GENERIC_WATCHAPP_ICON);

  LauncherMenuLayer launcher_menu_layer = {};
  launcher_menu_layer_init(&launcher_menu_layer, &data_source);
  const bool animated = false;
  // If we used MenuRowAlignCenter on rect then the test images would show the top and bottom
  // rows being clipped by the edge of the screen
  const MenuRowAlign row_align = PBL_IF_RECT_ELSE(MenuRowAlignTop, MenuRowAlignCenter);
  prv_launcher_menu_layer_set_selection_index(&launcher_menu_layer, selected_index, row_align,
                                              animated);
  if (elapsed_ms) {
    launcher_menu_layer_set_selection_animations_enabled(&launcher_menu_layer, true);
    KinoReel *reel = kino_player_get_reel(&launcher_menu_layer.glance_service.glance_reel_player);
    pbl_test_assert(reel);
    kino_reel_set_elapsed(reel, elapsed_ms);
  }

  layer_render_tree(launcher_menu_layer_get_layer(&launcher_menu_layer), &s_ctx.gcontext);

  launcher_menu_layer_deinit(&launcher_menu_layer);
  app_menu_data_source_deinit(&data_source);
}

void prv_render_launcher_menu_layer(uint16_t selected_index) {
  prv_render_launcher_menu_layer_at(selected_index, 0);
}

//! Renders the launcher once per content size and checks the screens side by side, from Small
static void prv_render_launcher_menu_layer_for_each_size(uint16_t selected_index,
                                                         const char *pbi_file) {
  ScreenGrid grid;
  screen_grid_init(&grid, 1);
  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    s_content_size = size;
    framebuffer_clear(fb);
    prv_render_launcher_menu_layer(selected_index);
    screen_grid_add(&grid, &s_ctx.gcontext, size, 0);
  }

  screen_grid_check(&grid, pbi_file);
}

// Tests
//////////////////////

//! The selected long title at rest, then one second in, past the pause before a scroll starts.
//! Sizes where it fits and doesn't scroll are blank in the second row.
PBL_TEST(launcher_menu_layer, long_title_scrolled) {
  ScreenGrid grid;
  screen_grid_init_frames(&grid);
  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    s_content_size = size;
    framebuffer_clear(fb);
    prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_LongTitle);
    screen_grid_add(&grid, &s_ctx.gcontext, size, 0);
    framebuffer_clear(fb);
    prv_render_launcher_menu_layer_at(LauncherMenuLayerTestApp_LongTitle, 1000);
    screen_grid_add(&grid, &s_ctx.gcontext, size, 1);
  }
  screen_grid_check(&grid, TEST_PBI_FILE);
}

PBL_TEST(launcher_menu_layer, no_icon) {
  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_NoIcon);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, interior_app) {
  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_InteriorApp);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, no_icon_app_with_glance) {
  // Insert a glance with a slice for the app that doesn't have a default icon
  const AppGlance glance = (AppGlance){
    .num_slices = 1,
    .slices = {
      {
        .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = TIMELINE_RESOURCE_SCHEDULED_FLIGHT,
          .template_string = "Glances baby!",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(
                         &s_fake_app_nodes[LauncherMenuLayerTestApp_NoIcon].node.uuid, &glance),
                     0);

  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_NoIcon);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

static void prv_insert_glances_for_app_selected_and_apps_above_and_below_with_glances_test(void) {
  // Insert glances with 1 slice for the app above the interior app, the interior app, and the app
  // below the interior app so we can see that the subtitle is positioned properly in all 3 cases
  pbl_test_assert(LauncherMenuLayerTestApp_InteriorApp > 0);
  for (LauncherMenuLayerTestApp i = LauncherMenuLayerTestApp_InteriorApp - 1;
       i <= LauncherMenuLayerTestApp_InteriorApp + 1; i++) {
    const LauncherMenuLayerTestAppNode *test_node = &s_fake_app_nodes[i];
    const uint32_t icon_resource_id = s_use_pdc_icons ? test_node->pdc_slice_icon_resource_id
                                                      : test_node->bitmap_slice_icon_resource_id;
    AppGlance glance = (AppGlance){
      .num_slices = 1,
      .slices = {
        {
          .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
          .type = AppGlanceSliceType_IconAndSubtitle,
          .icon_and_subtitle = {
            // Just continue using their default icon, we care more about the subtitle in this test
            .icon_resource_id = icon_resource_id,
          },
        },
      },
    };
    snprintf(glance.slices[0].icon_and_subtitle.template_string,
             sizeof(glance.slices[0].icon_and_subtitle.template_string), "%s glance",
             s_fake_app_nodes[i].node.name);
    pbl_test_assert_eq(app_glance_db_insert_glance(&s_fake_app_nodes[i].node.uuid, &glance), 0);
  }
}

PBL_TEST(launcher_menu_layer, content_size_change_keeps_selection) {
  AppMenuDataSource data_source = {};
  app_menu_data_source_init(&data_source, nullptr, nullptr);
  app_menu_data_source_enable_icons(&data_source, RESOURCE_ID_MENU_LAYER_GENERIC_WATCHAPP_ICON);

  LauncherMenuLayer launcher_menu_layer = {};
  launcher_menu_layer_init(&launcher_menu_layer, &data_source);
  pbl_test_assert_eq(launcher_menu_layer.content_size, PreferredContentSizeDefault);

  const uint16_t selected_row = LauncherMenuLayerTestApp_NoIcon;
  prv_launcher_menu_layer_set_selection_index(&launcher_menu_layer, selected_row,
                                              MenuRowAlignBottom, false /* animated */);
  LauncherMenuLayerSelectionState state;
  launcher_menu_layer_get_selection_state(&launcher_menu_layer, &state);
  pbl_test_assert_eq(state.row_index, selected_row);
  pbl_test_assert_eq(state.content_size, PreferredContentSizeDefault);

  // Nothing to do while the preference is unchanged
  launcher_menu_layer_update_content_size(&launcher_menu_layer);
  pbl_test_assert_eq(launcher_menu_layer.content_size, PreferredContentSizeDefault);

  s_content_size = PreferredContentSizeExtraLarge;
  launcher_menu_layer_update_content_size(&launcher_menu_layer);
  pbl_test_assert_eq(launcher_menu_layer.content_size, PreferredContentSizeExtraLarge);
  pbl_test_assert_eq(menu_layer_get_selected_index(&launcher_menu_layer.menu_layer).row,
                     selected_row);

  // The selection must still be on screen despite the taller cells
  GRangeVertical selection_range;
  launcher_menu_layer_get_selection_vertical_range(&launcher_menu_layer, &selection_range);
  pbl_test_assert(selection_range.origin_y >= 0);
  pbl_test_assert(selection_range.origin_y + selection_range.size_h <= PBL_DISPLAY_HEIGHT);

  // Restoring a state captured with a different content size also keeps the row on screen
  launcher_menu_layer_set_selection_state(&launcher_menu_layer, &state);
  pbl_test_assert_eq(menu_layer_get_selected_index(&launcher_menu_layer.menu_layer).row,
                     selected_row);
  launcher_menu_layer_get_selection_vertical_range(&launcher_menu_layer, &selection_range);
  pbl_test_assert(selection_range.origin_y >= 0);
  pbl_test_assert(selection_range.origin_y + selection_range.size_h <= PBL_DISPLAY_HEIGHT);

  launcher_menu_layer_deinit(&launcher_menu_layer);
  app_menu_data_source_deinit(&data_source);
}

PBL_TEST(launcher_menu_layer, long_title_pdc) {
  s_use_pdc_icons = true;
  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_LongTitle);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, no_icon_pdc) {
  s_use_pdc_icons = true;
  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_NoIcon);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, interior_app_pdc) {
  s_use_pdc_icons = true;
  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_InteriorApp);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, no_icon_app_with_glance_pdc) {
  s_use_pdc_icons = true;
  // Insert a glance with a slice for the app that doesn't have a default icon
  const AppGlance glance = (AppGlance){
    .num_slices = 1,
    .slices = {
      {
        .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = TIMELINE_RESOURCE_SCHEDULED_FLIGHT,
          .template_string = "Glances baby!",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(
                         &s_fake_app_nodes[LauncherMenuLayerTestApp_NoIcon].node.uuid, &glance),
                     0);

  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_NoIcon);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, app_selected_and_apps_above_and_below_with_glances_pdc) {
  s_use_pdc_icons = true;
  prv_insert_glances_for_app_selected_and_apps_above_and_below_with_glances_test();
  prv_render_launcher_menu_layer(LauncherMenuLayerTestApp_InteriorApp);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(launcher_menu_layer, content_sizes_with_glances) {
  prv_insert_glances_for_app_selected_and_apps_above_and_below_with_glances_test();
  prv_render_launcher_menu_layer_for_each_size(LauncherMenuLayerTestApp_InteriorApp, TEST_PBI_FILE);
}

PBL_TEST(launcher_menu_layer, content_sizes_long_title) {
  prv_render_launcher_menu_layer_for_each_size(LauncherMenuLayerTestApp_LongTitle, TEST_PBI_FILE);
}

PBL_TEST(launcher_menu_layer, content_sizes_watchfaces) {
  prv_render_launcher_menu_layer_for_each_size(LauncherMenuLayerTestApp_Watchfaces, TEST_PBI_FILE);
}

PBL_TEST(launcher_menu_layer, content_sizes_settings) {
  s_show_settings_app = true;
  prv_render_launcher_menu_layer_for_each_size(LauncherMenuLayerTestApp_Watchfaces, TEST_PBI_FILE);
}

PBL_TEST(launcher_menu_layer, content_sizes_settings_charging) {
  s_show_settings_app = true;
  s_battery_state =
      (BatteryChargeState){.charge_percent = 60, .is_charging = true, .is_plugged = true};
  prv_render_launcher_menu_layer_for_each_size(LauncherMenuLayerTestApp_Watchfaces, TEST_PBI_FILE);
}

//! The glance cache is sized for rows no shorter than the launcher's minimum
PBL_TEST(launcher_menu_layer, cell_heights_at_least_minimum) {
  for (PreferredContentSize size = PreferredContentSizeSmall; size < NumPreferredContentSizes;
       size++) {
    s_content_size = size;
    const LauncherMenuLayerStyle *style = launcher_menu_layer_get_style();
#if PBL_RECT
    pbl_test_assert(style->cell_height >= SYSTEM_THEME_LAUNCHER_MIN_CELL_HEIGHT);
#else
    pbl_test_assert(style->focused_cell_height >= SYSTEM_THEME_LAUNCHER_MIN_FOCUSED_CELL_HEIGHT);
    pbl_test_assert(style->unfocused_cell_height >=
                    SYSTEM_THEME_LAUNCHER_MIN_UNFOCUSED_CELL_HEIGHT);
#endif
  }
}

//! Arms the launcher for a glance slice expiring at the given time, and checks the timer
static void prv_check_slice_expiration_timer(time_t expiration_time, uint32_t timeout_ms) {
  const AppGlance glance = (AppGlance){
    .num_slices = 1,
    .slices = {
      {
        .expiration_time = expiration_time,
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = TIMELINE_RESOURCE_SCHEDULED_FLIGHT,
          .template_string = "Expiring",
        },
      },
    },
  };
  const Uuid *uuid = &s_fake_app_nodes[LauncherMenuLayerTestApp_NoIcon].node.uuid;
  // Replaced, as a glance created in the same second as the last is refused
  app_glance_db_delete_glance(uuid);
  pbl_test_assert_eq(app_glance_db_insert_glance(uuid, &glance), 0);
  s_timer_data = nullptr;
  s_timer_timeout_ms = 0;

  AppMenuDataSource data_source = {};
  app_menu_data_source_init(&data_source, nullptr, nullptr);
  LauncherMenuLayer launcher_menu_layer = {};
  launcher_menu_layer_init(&launcher_menu_layer, &data_source);
  prv_launcher_menu_layer_set_selection_index(&launcher_menu_layer, LauncherMenuLayerTestApp_NoIcon,
                                              MenuRowAlignTop, false /* animated */);
  layer_render_tree(launcher_menu_layer_get_layer(&launcher_menu_layer), &s_ctx.gcontext);

  const LauncherAppGlanceService *service = &launcher_menu_layer.glance_service;
  if (timeout_ms != 0) {
    pbl_test_assert_ptr_eq(s_timer_data, service);
    pbl_test_assert_eq(s_timer_timeout_ms, timeout_ms);
    pbl_test_assert(service->next_slice_expiration_time == expiration_time);
  } else {
    pbl_test_assert_ptr_eq(s_timer_data, nullptr);
    pbl_test_assert(service->next_slice_expiration_time == APP_GLANCE_SLICE_NO_EXPIRATION);
  }

  launcher_menu_layer_deinit(&launcher_menu_layer);
  app_menu_data_source_deinit(&data_source);
}

PBL_TEST(launcher_menu_layer, slice_expiration_timer_past_2038) {
  // Wed, 25 Dec 2041 00:00:00 GMT
  const time_t now = 2271456000LL;
  const time_t max_timer_s = UINT32_MAX / PBL_MSEC_PER_SEC;
  fake_rtc_init(0, now);

  prv_check_slice_expiration_timer(now + PBL_SEC_PER_HOUR, PBL_SEC_PER_HOUR * PBL_MSEC_PER_SEC);
  prv_check_slice_expiration_timer(now + max_timer_s, max_timer_s * PBL_MSEC_PER_SEC);
  // Too far for a timer, without wrapping into a short one
  prv_check_slice_expiration_timer(now + max_timer_s + 1, 0);
  prv_check_slice_expiration_timer(now + (1LL << 32) + PBL_SEC_PER_HOUR, 0);
  prv_check_slice_expiration_timer(INT64_MAX, 0);
}
