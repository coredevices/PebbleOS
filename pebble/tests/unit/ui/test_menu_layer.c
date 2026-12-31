/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#include <fake_app_timer.h>
#include <fake_rtc.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/graphics/animation/property_animation_private.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/graphics/ui/menu_layer.h>
#include <pebble/graphics/ui/menu_layer_private.h>
#include <pebble/graphics/ui/recognizer/list.h>
#include <pebble/graphics/ui/recognizer/manager.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <pebble/graphics/ui/recognizer/touch_nav.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble_asserts.h>
#include <stubs_app_state.h>
#include <stubs_compiled_with_legacy2_sdk.h>
#include <subsys/graphics/ui/scroll_layer.h>

// Stubs
/////////////////////
#include <pbl/util/testing.h>

// ---------------------------------------------------------------------------------------------
// Touch-navigation harness (CONFIG_TOUCH). menu_layer.c resolves the per-task touch-nav state
// through these accessors; the recognizer manager needs a few window/layer collaborators to link.

static bool s_nav_enabled = true;
bool sys_touch_nav_enabled(void) {
  return s_nav_enabled;
}
bool sys_touch_app_nav_active(void) {
  return false;
}

bool menu_text_scroll_is_allowed(void) {
  return true;
}

static TouchNavState s_touch_nav_state;
struct TouchNavState *touch_nav_get_current_state(void) {
  return &s_touch_nav_state;
}

static Layer s_root_layer; // window root, holds the menu under test while driving pans
static RecognizerManager s_recognizer_manager;
static RecognizerList s_global_list;

struct Layer *window_get_root_layer(const Window *window) {
  return &s_root_layer;
}
RecognizerList *window_get_recognizer_list(Window *window) {
  return nullptr;
}
RecognizerManager *window_get_recognizer_manager(Window *window) {
  return &s_recognizer_manager;
}

// Fake bridge ops so swipe-left BACK is observable.
typedef struct FakeBridgeOps {
  bool overrides_back;
  int pop_count;
  int emit_count;
  ButtonId last_emit;
} FakeBridgeOps;
static FakeBridgeOps s_bridge;
static bool prv_bridge_top_overrides_back(void *ctx) {
  return ((FakeBridgeOps *)ctx)->overrides_back;
}
static void prv_bridge_pop_top(void *ctx) {
  ((FakeBridgeOps *)ctx)->pop_count++;
}
static void prv_bridge_emit_button(void *ctx, ButtonId b) {
  FakeBridgeOps *o = ctx;
  o->emit_count++;
  o->last_emit = b;
}
static TouchNavOps s_bridge_ops;

// Bring up a real per-task touch-nav state so menu_layer_init() registers into a live registry.
static void prv_touch_nav_setup(void) {
  s_bridge = (FakeBridgeOps){};
  s_bridge_ops = (TouchNavOps){
    .top_overrides_back = prv_bridge_top_overrides_back,
    .pop_top = prv_bridge_pop_top,
    .emit_button = prv_bridge_emit_button,
    .ctx = &s_bridge,
  };
  layer_init(&s_root_layer, &GRect(0, 0, 200, 400));
  recognizer_list_init(&s_global_list);
  recognizer_manager_init(&s_recognizer_manager);
  s_recognizer_manager.window = (Window *)&s_root_layer; // non-NULL sentinel
  s_recognizer_manager.global_list = &s_global_list;
  touch_nav_state_init(&s_touch_nav_state, &s_recognizer_manager, &s_bridge_ops);
}

// Fakes
////////////////////////

// #include <fake_gbitmap_png.c>

GDrawState graphics_context_get_drawing_state(GContext *ctx) {
  return (GDrawState){};
}

void graphics_context_set_drawing_state(GContext *ctx, GDrawState draw_state) {
}
void graphics_context_set_fill_color(GContext *ctx, GColor color) {
}

Layer *inverter_layer_get_layer(InverterLayer *inverter_layer) {
  return &inverter_layer->layer;
}

void inverter_layer_init(InverterLayer *inverter, const GRect *frame) {
}

void window_long_click_subscribe(ButtonId button_id, uint16_t delay_ms, ClickHandler down_handler,
                                 ClickHandler up_handler) {
}
void window_single_click_subscribe(ButtonId button_id, ClickHandler handler) {
}
void window_single_repeating_click_subscribe(ButtonId button_id, uint16_t repeat_interval_ms,
                                             ClickHandler handler) {
}
void window_set_click_config_provider_with_context(Window *window,
                                                   ClickConfigProvider click_config_provider,
                                                   void *context) {
}
void window_set_click_context(ButtonId button_id, void *context) {
}

void content_indicator_destroy_for_scroll_layer(ScrollLayer *scroll_layer) {
}

ContentIndicator s_content_indicator;
ContentIndicator *content_indicator_get_for_scroll_layer(ScrollLayer *scroll_layer) {
  return &s_content_indicator;
}
ContentIndicator *content_indicator_get_or_create_for_scroll_layer(ScrollLayer *scroll_layer) {
  return &s_content_indicator;
}

static bool s_content_available[NumContentIndicatorDirections];
void content_indicator_set_content_available(ContentIndicator *content_indicator,
                                             ContentIndicatorDirection direction, bool available) {
  s_content_available[direction] = available;
}

void graphics_context_set_compositing_mode(GContext *ctx, GCompOp mode) {
}
void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bitmap, const GRect *rect) {
}

int16_t menu_cell_basic_cell_height(void) {
  return 44;
}

// Tests
//////////////////////

static uint16_t s_num_rows;

// Strong overrides of the PBL_WEAK animation stubs: capture the scroll animation's to-target and
// stopped handler so fling physics are observable and the coast end can be simulated by the test.
static GPoint s_anim_to;
static AnimationHandlers s_anim_handlers;
static void *s_anim_handlers_context;

bool property_animation_init(PropertyAnimation *animation,
                             const PropertyAnimationImplementation *implementation, void *subject,
                             void *from_value, void *to_value) {
  if (!animation) {
    return false;
  }
  *(PropertyAnimationPrivate *)animation = (PropertyAnimationPrivate){
    .animation.implementation = (const AnimationImplementation *)implementation,
    .subject = subject,
  };
  if (to_value) {
    s_anim_to = *(GPoint *)to_value; // every scroll animation targets a GPoint offset
  }
  return true;
}

bool animation_set_handlers(Animation *animation, AnimationHandlers callbacks, void *context) {
  if (!animation) {
    return false;
  }
  ((AnimationPrivate *)animation)->context = context;
  s_anim_handlers = callbacks;
  s_anim_handlers_context = context;
  return true;
}

bool animation_set_implementation(Animation *animation,
                                  const AnimationImplementation *implementation) {
  if (!animation) {
    return false;
  }
  ((AnimationPrivate *)animation)->implementation = implementation;
  return true;
}

PBL_TEST_SETUP(menu_layer) {
  s_num_rows = 10;
  fake_app_timer_init();
  fake_rtc_init(0, 0);
  s_anim_to = GPointZero;
  s_anim_handlers = (AnimationHandlers){};
  s_anim_handlers_context = nullptr;
  s_nav_enabled = true;
  // A zeroed state has a NULL manager, so menu_layer_init() registration is inert for the tests
  // that do not opt into the touch-nav harness (prv_touch_nav_setup()).
  s_touch_nav_state = (TouchNavState){};
  process_manager_set_compiled_with_legacy2_sdk(false);
}

PBL_TEST_TEARDOWN(menu_layer) {
  fake_app_timer_deinit();
}

static void prv_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                         void *callback_context) {
}

static uint16_t prv_get_num_rows(struct MenuLayer *menu_layer, uint16_t section_index,
                                 void *callback_context) {
  return s_num_rows;
}

PBL_TEST(menu_layer, test_set_selected_classic) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(10, 10, 180, 180));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                           });
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);
  pbl_test_assert_eq(0, scroll_layer_get_content_offset(&l.scroll_layer).y);

  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignTop, false);
  pbl_test_assert_eq(1, menu_layer_get_selected_index(&l).row);
  const int16_t basic_cell_height = menu_cell_basic_cell_height();
  pbl_test_assert_eq(basic_cell_height, l.selection.y);
  pbl_test_assert_eq(-basic_cell_height, scroll_layer_get_content_offset(&l.scroll_layer).y);
}

PBL_TEST(menu_layer, test_set_selected_center_focused) {
  MenuLayer l;
  const int height = 180;
  menu_layer_init(&l, &GRect(10, 10, height, 180));
  menu_layer_set_center_focused(&l, true);
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                           });
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);
  const int16_t basic_cell_height = menu_cell_basic_cell_height();
  const int row0_vertically_centered = (height - basic_cell_height) / 2;
  pbl_test_assert_eq(row0_vertically_centered, scroll_layer_get_content_offset(&l.scroll_layer).y);

  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignTop, false);
  pbl_test_assert_eq(1, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(basic_cell_height, l.selection.y);

  const int y_center_of_row_1 = basic_cell_height + basic_cell_height / 2;
  const int row1_vertically_centered = height / 2 - y_center_of_row_1;
  pbl_test_assert_eq(row1_vertically_centered, scroll_layer_get_content_offset(&l.scroll_layer).y);
}

PBL_TEST(menu_layer, test_set_selection_animation) {
  MenuLayer l;
  const int height = 180;
  menu_layer_init(&l, &GRect(10, 10, height, 180));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                           });
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);

  // Test disabled first
  l.selection_animation_disabled = true;
  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignTop, true);
  pbl_test_assert_eq(1, menu_layer_get_selected_index(&l).row);
  pbl_test_assert(!l.animation.animation);

  // Test enabled
  l.selection_animation_disabled = false;
  menu_layer_set_selected_index(&l, MenuIndex(0, 0), MenuRowAlignTop, true);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert(l.animation.animation);
}

int16_t prv_get_row_height_depending_on_selection_state(struct MenuLayer *menu_layer,
                                                        MenuIndex *cell_index,
                                                        void *callback_context) {
  MenuIndex selected_index = menu_layer_get_selected_index(menu_layer);
  bool is_selected = menu_index_compare(&selected_index, cell_index) == 0;
  return is_selected ? MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT : menu_cell_basic_cell_height();
}

PBL_TEST(menu_layer, default_ignores_row_height_for_selection) {
  MenuLayer l;
  const int height = 180;
  menu_layer_init(&l, &GRect(10, 10, height, 180));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .get_cell_height = prv_get_row_height_depending_on_selection_state,
                           });
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);
  pbl_test_assert_eq(0, scroll_layer_get_content_offset(&l.scroll_layer).y);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  const int FOCUSED = MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT;
  const int NORMAL = menu_cell_basic_cell_height();

  pbl_test_assert_eq(FOCUSED, l.selection.h);

  menu_layer_set_selected_index(&l, MenuIndex(0, 2), MenuRowAlignNone, false);

  pbl_test_assert(menu_layer_get_center_focused(&l) == false);
  // non-center-focus behavior: don't ask adjust for changed height of row(0,0)
  pbl_test_assert_eq(FOCUSED + 1 * NORMAL, l.selection.y);
  // also non-center-focus behavior: don't update selected_index before asking row (0,1) for height
  pbl_test_assert_eq(NORMAL, l.selection.h);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  // in general, the default behavior does not handle changes in row height correctly
  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, false);
  pbl_test_assert_eq(2 * FOCUSED + NORMAL, l.selection.y);
  pbl_test_assert_eq(NORMAL, l.selection.h);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  // totally wrong
  menu_layer_set_selected_next(&l, true, MenuRowAlignNone, false);
  pbl_test_assert_eq(2 * FOCUSED, l.selection.y);
  pbl_test_assert_eq(NORMAL, l.selection.h);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  // WTF?!
  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignNone, false);
  pbl_test_assert_eq(2 * FOCUSED - NORMAL, l.selection.y);
  pbl_test_assert_eq(NORMAL, l.selection.h);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);
}

PBL_TEST(menu_layer, center_focused_respects_row_height_for_selection) {
  MenuLayer l;
  const int height = 180;
  menu_layer_init(&l, &GRect(10, 10, height, 180));
  menu_layer_set_center_focused(&l, true);
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .get_cell_height = prv_get_row_height_depending_on_selection_state,
                           });

  const int FOCUSED = MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT;
  const int NORMAL = menu_cell_basic_cell_height();

  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);
  const int row0_vertically_centered = (height - FOCUSED) / 2;
  pbl_test_assert_eq(row0_vertically_centered, scroll_layer_get_content_offset(&l.scroll_layer).y);
  pbl_test_assert_eq(FOCUSED, l.selection.h);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  menu_layer_set_selected_index(&l, MenuIndex(0, 2), MenuRowAlignNone, false);
  // new center-focus behavior: adjust for changed row sizes depending on focused row
  pbl_test_assert(menu_layer_get_center_focused(&l) == true);
  pbl_test_assert_eq(2 * NORMAL, l.selection.y);
  pbl_test_assert_eq(NORMAL - FOCUSED, scroll_layer_get_content_offset(&l.scroll_layer).y);
  pbl_test_assert_eq(FOCUSED, l.selection.h);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, false);
  pbl_test_assert_eq(3 * NORMAL, l.selection.y);
  pbl_test_assert_eq(-FOCUSED, scroll_layer_get_content_offset(&l.scroll_layer).y);
  pbl_test_assert_eq(FOCUSED, l.selection.h);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  menu_layer_set_selected_next(&l, true, MenuRowAlignNone, false);
  pbl_test_assert_eq(2 * NORMAL, l.selection.y);
  pbl_test_assert_eq(NORMAL - FOCUSED, scroll_layer_get_content_offset(&l.scroll_layer).y);
  pbl_test_assert_eq(FOCUSED, l.selection.h);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);

  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignNone, false);
  pbl_test_assert_eq(1 * NORMAL, l.selection.y);
  pbl_test_assert_eq(2 * NORMAL - FOCUSED, scroll_layer_get_content_offset(&l.scroll_layer).y);
  pbl_test_assert_eq(FOCUSED, l.selection.h);
  pbl_test_assert(!s_content_available[ContentIndicatorDirectionUp]);
  pbl_test_assert(s_content_available[ContentIndicatorDirectionDown]);
}

static void prv_skip_odd_rows(struct MenuLayer *menu_layer, MenuIndex *new_index,
                              MenuIndex old_index, void *callback_context) {
  if (new_index->row == 1) {
    new_index->row = 2;
  }
  if (new_index->row == 3) {
    new_index->row = 4;
  }
}

PBL_TEST(menu_layer, center_focused_handles_skipped_rows) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(10, 10, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  menu_layer_set_center_focused(&l, true);
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .selection_will_change = prv_skip_odd_rows,
                           });
  menu_layer_reload_data(&l);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);

  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, false);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  pbl_test_assert_eq(2, menu_layer_get_selected_index(&l).row);
  const int16_t basic_cell_height = menu_cell_basic_cell_height();
  pbl_test_assert_eq(2 * basic_cell_height, l.selection.y);

  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, false);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  pbl_test_assert_eq(4, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(4 * basic_cell_height, l.selection.y);

  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, false);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  pbl_test_assert_eq(5, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(5 * basic_cell_height, l.selection.y);

  menu_layer_set_selected_next(&l, true, MenuRowAlignNone, false);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  pbl_test_assert_eq(4, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(4 * basic_cell_height, l.selection.y);
}

// Not declared in menu_layer.h; normally reached via the window click config
extern void menu_up_click_handler(ClickRecognizerRef recognizer, void *context);
extern void menu_down_click_handler(ClickRecognizerRef recognizer, void *context);

static void prv_redirect_off_last_row(struct MenuLayer *menu_layer, MenuIndex *new_index,
                                      MenuIndex old_index, void *callback_context) {
  if (new_index->row == s_num_rows - 1) {
    new_index->row = s_num_rows - 2;
  }
}

PBL_TEST(menu_layer, wrap_around_honors_selection_will_change) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(10, 10, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .selection_will_change = prv_redirect_off_last_row,
                           });
  menu_layer_set_scroll_wrap_around(&l, true);
  menu_layer_reload_data(&l);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);

  // Wrapping up from the first row must honor the redirect away from the
  // non-selectable last row
  menu_up_click_handler(nullptr, &l);
  pbl_test_assert_eq(s_num_rows - 2, menu_layer_get_selected_index(&l).row);

  // Scrolling down from there stays put: not at the true last index, so no
  // wrap, and normal scrolling is redirected back
  menu_down_click_handler(nullptr, &l);
  pbl_test_assert_eq(s_num_rows - 2, menu_layer_get_selected_index(&l).row);
}

static void prv_lock_selection(struct MenuLayer *menu_layer, MenuIndex *new_index,
                               MenuIndex old_index, void *callback_context) {
  *new_index = old_index;
}

PBL_TEST(menu_layer, wrap_around_cancelled_when_selection_locked) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(10, 10, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .selection_will_change = prv_lock_selection,
                           });
  menu_layer_set_scroll_wrap_around(&l, true);
  menu_layer_reload_data(&l);

  menu_up_click_handler(nullptr, &l);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
}

PBL_TEST(menu_layer, center_focused_handles_skipped_rows_animated) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(10, 10, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT));
  menu_layer_set_center_focused(&l, true);
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .selection_will_change = prv_skip_odd_rows,
                           });
  menu_layer_reload_data(&l);
  const int16_t basic_cell_height = menu_cell_basic_cell_height();
  const int initial_scroll_offset = (PBL_DISPLAY_HEIGHT - basic_cell_height) / 2;
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0, l.selection.y);
  pbl_test_assert_eq(initial_scroll_offset, l.scroll_layer.content_sublayer.bounds.origin.y);

  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, true);
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).section);
  // these values are unchanged until the animation updates them
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0 * basic_cell_height, l.selection.y);
  pbl_test_assert_eq(initial_scroll_offset, l.scroll_layer.content_sublayer.bounds.origin.y);

  // in this test setup, we can directly cast an animation to AnimationPrivate
  AnimationPrivate *ap = (AnimationPrivate *)l.animation.animation;
  const AnimationImplementation *const impl = ap->implementation;
  impl->update(l.animation.animation, ANIMATION_NORMALIZED_MAX / 10);
  // still unchanged
  pbl_test_assert_eq(0, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(0 * basic_cell_height, l.selection.y);
  pbl_test_assert_eq(initial_scroll_offset, l.scroll_layer.content_sublayer.bounds.origin.y);

  // and updated
  impl->update(l.animation.animation, ANIMATION_NORMALIZED_MAX * 9 / 10);
  pbl_test_assert_eq(2, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(2 * basic_cell_height, l.selection.y);
  pbl_test_assert_eq(initial_scroll_offset - 2 * basic_cell_height,
                     l.scroll_layer.content_sublayer.bounds.origin.y);

  animation_unschedule(l.animation.animation);
  menu_layer_set_selected_next(&l, false, MenuRowAlignNone, true);
  // these values are unchanged until the animation updates them
  pbl_test_assert_eq(2, menu_layer_get_selected_index(&l).row);
  pbl_test_assert_eq(2 * basic_cell_height, l.selection.y);
  pbl_test_assert_eq(initial_scroll_offset - 2 * basic_cell_height,
                     l.scroll_layer.content_sublayer.bounds.origin.y);
}

static MenuLayer s_menu_layer_hierarchy;

static void prv_menu_cell_is_part_of_hierarchy_draw_row(GContext *ctx, const Layer *cell_layer,
                                                        MenuIndex *cell_index,
                                                        void *callback_context) {
  pbl_test_assert_ptr_eq(cell_layer->window, s_menu_layer_hierarchy.scroll_layer.layer.window);
  pbl_test_assert_ptr_eq(cell_layer->parent, &s_menu_layer_hierarchy.scroll_layer.content_sublayer);
  const GPoint actual = layer_convert_point_to_screen(cell_layer, GPointZero);
  const GPoint expected = layer_convert_point_to_screen(&s_menu_layer_hierarchy.scroll_layer.layer,
                                                        GPoint(0, cell_index->row * 44));
  pbl_test_assert_gpoint_eq(actual, expected);
}

int prv_num_sublayers(const Layer *l) {
  int result = 0;
  for (const Layer *child = l->first_child; child; child = child->next_sibling) {
    result++;
  }
  return result;
}

PBL_TEST(menu_layer, menu_cell_is_part_of_hierarchy) {
  menu_layer_init(&s_menu_layer_hierarchy, &GRect(10, 10, 100, 180));
  Layer *layer = &s_menu_layer_hierarchy.scroll_layer.content_sublayer;
  // just the inverter
  pbl_test_assert_eq(1, prv_num_sublayers(layer));
  menu_layer_set_callbacks(&s_menu_layer_hierarchy, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_menu_cell_is_part_of_hierarchy_draw_row,
                             .get_num_rows = prv_get_num_rows,
                           });
  menu_layer_reload_data(&s_menu_layer_hierarchy);
  GContext ctx = {};
  pbl_test_assert_eq(1, prv_num_sublayers(layer));
  layer->update_proc(layer, &ctx);
  pbl_test_assert_eq(1, prv_num_sublayers(layer));
}

PBL_TEST(menu_layer, center_focused_updates_height_on_reload) {
  MenuLayer l;
  const int height = PBL_DISPLAY_HEIGHT;
  menu_layer_init(&l, &GRect(10, 10, height, PBL_DISPLAY_WIDTH));
  menu_layer_set_center_focused(&l, true);
  s_num_rows = 3;
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .get_cell_height = prv_get_row_height_depending_on_selection_state,
                           });
  menu_layer_set_center_focused(&l, true);
  menu_layer_reload_data(&l);
  const int focused_height = MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT;

  // focus last row
  menu_layer_set_selected_index(&l, MenuIndex(0, s_num_rows - 1), MenuRowAlignNone, false);
  pbl_test_assert_eq(focused_height, l.selection.h);

  s_num_rows--;
  pbl_test_assert_eq(2, s_num_rows);
  menu_layer_reload_data(&l);
  pbl_test_assert_eq(s_num_rows - 1, l.selection.index.row);
  pbl_test_assert_eq(focused_height, l.selection.h);

  s_num_rows--;
  pbl_test_assert_eq(1, s_num_rows);
  menu_layer_reload_data(&l);
  pbl_test_assert_eq(s_num_rows - 1, l.selection.index.row);
  pbl_test_assert_eq(focused_height, l.selection.h);
}

// =============================================================================================
// Tier-1 touch navigation
// =============================================================================================

// ---- Shared callbacks / observation for the touch handlers ----

typedef enum {
  WillChange_Passthrough,
  WillChange_Veto,
  WillChange_Redirect,
} WillChangeMode;

static int s_will_change_count;
static MenuIndex s_will_change_candidate; // value of *new_index observed on entry
static MenuIndex s_will_change_old;
static int s_selection_changed_count;
static int s_select_click_count;
static MenuIndex s_select_click_index;
static WillChangeMode s_will_change_mode;
static MenuIndex s_will_change_redirect;

static void prv_reset_touch_counters(void) {
  s_will_change_count = 0;
  s_selection_changed_count = 0;
  s_select_click_count = 0;
  s_will_change_mode = WillChange_Passthrough;
}

static void prv_touch_will_change(struct MenuLayer *m, MenuIndex *new_index, MenuIndex old_index,
                                  void *ctx) {
  s_will_change_count++;
  s_will_change_candidate = *new_index;
  s_will_change_old = old_index;
  switch (s_will_change_mode) {
    case WillChange_Veto:
      *new_index = old_index;
      break;
    case WillChange_Redirect:
      *new_index = s_will_change_redirect;
      break;
    case WillChange_Passthrough:
      break;
  }
}

static void prv_touch_selection_changed(struct MenuLayer *m, MenuIndex new_index,
                                        MenuIndex old_index, void *ctx) {
  s_selection_changed_count++;
}

static void prv_touch_select_click(struct MenuLayer *m, MenuIndex *index, void *ctx) {
  s_select_click_count++;
  s_select_click_index = *index;
}

static void prv_set_touch_callbacks(MenuLayer *l) {
  menu_layer_set_callbacks(l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .selection_will_change = prv_touch_will_change,
                             .selection_changed = prv_touch_selection_changed,
                             .select_click = prv_touch_select_click,
                           });
}

// A pan of a plain menu by \a dy, from where it rests
static void prv_follow_pan(MenuLayer *l, int16_t dy) {
  menu_layer_touch_handle_pan_started(l);
  menu_layer_touch_handle_pan_update(l, scroll_layer_get_content_offset(&l->scroll_layer),
                                     GPoint(0, dy));
}

// A frame of the coast of the selection of a plain menu
static void prv_follow_coast_frame(MenuLayer *l, AnimationProgress progress) {
  Animation *animation = l->touch_follow_animation;
  pbl_test_assert(animation != nullptr);
  pbl_test_assert(animation_is_scheduled(animation));
  ((AnimationPrivate *)animation)->implementation->update(animation, progress);
}

// The coast runs to its end, as the animation service would have it
static void prv_follow_coast_end(MenuLayer *l) {
  Animation *animation = l->touch_follow_animation;
  prv_follow_coast_frame(l, ANIMATION_NORMALIZED_MAX);
  animation_unschedule(animation);
  s_anim_handlers.stopped(animation, true /* finished */, s_anim_handlers_context);
}

// A tap on a plain menu opens its row once the row has been drawn selected
static void prv_open_tapped_row(MenuLayer *l) {
  pbl_test_assert(l->touch_press_pending);
  pbl_test_assert(app_timer_trigger((AppTimer *)l->touch_press_timer));
  pbl_test_assert(!l->touch_press_pending);
}

static uint16_t prv_two_sections(struct MenuLayer *m, void *ctx) {
  return 2;
}
static uint16_t prv_five_rows(struct MenuLayer *m, uint16_t s, void *ctx) {
  return 5;
}
static int16_t prv_header_20(struct MenuLayer *m, uint16_t s, void *ctx) {
  return 20;
}
static int16_t prv_sep_0(struct MenuLayer *m, MenuIndex *i, void *ctx) {
  return 0;
}

typedef struct {
  int rows;
  int headers;
} MenuDrawCounts;

static void prv_count_row(GContext *ctx, const Layer *cell, MenuIndex *index, void *context) {
  pbl_test_assert_eq(0, index->row);
  ((MenuDrawCounts *)context)->rows++;
}

static void prv_count_header(GContext *ctx, const Layer *cell, uint16_t section, void *context) {
  ((MenuDrawCounts *)context)->headers++;
}

PBL_TEST(menu_layer, draws_cells_spanning_frame) {
  MenuLayer l;
  MenuDrawCounts counts = {};
  menu_layer_init(&l, &GRect(0, 0, 144, 10));
  menu_layer_set_callbacks(&l, &counts,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_get_num_rows,
                             .get_header_height = prv_header_20,
                             .get_separator_height = prv_sep_0,
                             .draw_row = prv_count_row,
                             .draw_header = prv_count_header,
                           });
  menu_layer_reload_data(&l);
  Layer *content = &l.scroll_layer.content_sublayer;
  GContext ctx = {};

  // The frame lies strictly inside the first row (20..64), then the header (0..20).
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -30), false);
  pbl_test_assert_eq(-30, scroll_layer_get_content_offset(&l.scroll_layer).y);
  content->update_proc(content, &ctx);
  pbl_test_assert_eq(1, counts.rows);
  pbl_test_assert_eq(0, counts.headers);

  counts = (MenuDrawCounts){};
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -5), false);
  pbl_test_assert_eq(-5, scroll_layer_get_content_offset(&l.scroll_layer).y);
  content->update_proc(content, &ctx);
  pbl_test_assert_eq(0, counts.rows);
  pbl_test_assert_eq(1, counts.headers);
}

static int16_t prv_header_600(struct MenuLayer *m, uint16_t section, void *ctx) {
  return 600;
}

static void prv_check_header_at_top(GContext *ctx, const Layer *cell, uint16_t section,
                                    void *context) {
  pbl_test_assert_eq(0, cell->frame.origin.y);
  ((MenuDrawCounts *)context)->headers++;
}

PBL_TEST(menu_layer, redraws_header_taller_than_frame) {
  MenuLayer l;
  MenuDrawCounts counts = {};
  menu_layer_init(&l, &GRect(0, 0, 200, 228));
  menu_layer_set_callbacks(&l, &counts,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_get_num_rows,
                             .get_header_height = prv_header_600,
                             .get_separator_height = prv_sep_0,
                             .draw_row = prv_count_row,
                             .draw_header = prv_check_header_at_top,
                           });
  menu_layer_reload_data(&l);
  Layer *content = &l.scroll_layer.content_sublayer;
  GContext ctx = {};

  // Only the header is visible at these offsets, draw each of them twice.
  const int16_t offsets[] = {0, 0, -100, -100, -300, -300};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(offsets); i++) {
    counts = (MenuDrawCounts){};
    scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, offsets[i]), false);
    pbl_test_assert_eq(offsets[i], scroll_layer_get_content_offset(&l.scroll_layer).y);
    content->update_proc(content, &ctx);
    pbl_test_assert_eq(0, counts.rows);
    pbl_test_assert_eq(1, counts.headers);
  }
}

// ---- Criterion 1: hit-test with section headers ----

PBL_TEST(menu_layer, touch_hit_test_with_headers) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 168));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_five_rows,
                             .get_num_sections = prv_two_sections,
                             .get_header_height = prv_header_20,
                             .draw_header = (MenuLayerDrawHeaderCallback)prv_draw_row,
                             .get_separator_height = prv_sep_0,
                           });
  menu_layer_reload_data(&l);

  // Use the real per-row geometry: focus a row in section 1 (past a header) and hit-test its
  // centre.
  menu_layer_set_selected_index(&l, MenuIndex(1, 2), MenuRowAlignNone, false);
  const int16_t row_y = l.selection.y + l.selection.h / 2;
  MenuIndex hit;
  pbl_test_assert(menu_layer_touch_find_row_at_content_y(&l, row_y, &hit));
  pbl_test_assert_eq(hit.section, 1);
  pbl_test_assert_eq(hit.row, 2);

  // A y inside the section-1 header (just above the first row of section 1) is not a selectable
  // row.
  menu_layer_set_selected_index(&l, MenuIndex(1, 0), MenuRowAlignNone, false);
  const int16_t header_y = l.selection.y - 10; // within the 20px header above row (1, 0)
  MenuIndex miss;
  pbl_test_assert(!menu_layer_touch_find_row_at_content_y(&l, header_y, &miss));

  // The row boundary is half-open [top, bottom): a hit exactly on a row's bottom edge belongs to
  // the NEXT row, not the current one (pins the < vs <= at the boundary).
  menu_layer_set_selected_index(&l, MenuIndex(1, 2), MenuRowAlignNone, false);
  const int16_t edge_y =
      l.selection.y + l.selection.h; // exact bottom of row (1, 2) == top of (1, 3)
  MenuIndex edge;
  pbl_test_assert(menu_layer_touch_find_row_at_content_y(&l, edge_y, &edge));
  pbl_test_assert_eq(edge.section, 1);
  pbl_test_assert_eq(edge.row, 3);
}

// The screen->content conversion accounts for the scroll offset (as under a status bar).
PBL_TEST(menu_layer, touch_tap_accounts_for_scroll_offset) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  // Scroll down two rows, then tap near the top of the frame: content_y = 22 - (-88) = 110 =>
  // row 2.
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -88), false);
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 22));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
}

// A menu inset below the status bar: the tap point is in screen space, so it must be mapped through
// the scroll layer's global frame. A tap at screen y = 56 on a menu whose frame starts at y = 16 is
// frame-relative y = 40 -> row 0 (44px rows). Without the global-frame conversion content_y would
// be 56 -> row 1, i.e. the bottom of every row would activate the next row down.
PBL_TEST(menu_layer, touch_tap_below_status_bar) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 16, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 56));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0);
}

// ---- Criterion 2: on a plain menu the selection follows the finger, as held button steps would
// move it, and rests on a row once the finger is up. Geometry: 10 rows x 44px + 20px bottom
// padding = 460 content, 180 frame -> clamp range [-280, 0], row r centred at 44r + 22, the
// selection between 22 and 418 ----

// A pan takes the selection to the row the finger reached, through the selection contract; off the
// finger it glides onto that row, which is left as a button step leaves it.
PBL_TEST(menu_layer, touch_pan_moves_selection_then_rests) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignNone, false);
  prv_reset_touch_counters();

  // From the centre of row 1, at 66, to 166: in row 3 (132..176)
  prv_follow_pan(&l, -100);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(s_selection_changed_count, 1);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 90 - 166);
  // The highlight is around where the finger has the selection, not on the row
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 166 - 22);

  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -100), GPointZero);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert_eq(l.touch_follow_to, 3 * 44 + 22);
  prv_follow_coast_end(&l);
  pbl_test_assert(l.touch_follow_animation == nullptr);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 90 - (3 * 44 + 22));
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 3 * 44);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, 44);
  pbl_test_assert_eq(s_select_click_count, 0); // no activation
}

// The same for an upward pan (scroll back toward the top): selection is still frozen.
PBL_TEST(menu_layer, touch_snap_up_leaves_selection_unchanged) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 4), MenuRowAlignCenter, false);
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -176), false);
  const MenuIndex before = menu_layer_get_selected_index(&l);
  prv_reset_touch_counters();
  menu_layer_touch_handle_snap(&l, GPoint(0, -176), GPoint(0, 88),
                               GPointZero); // pan up two rows, Liftoff
  const MenuIndex after = menu_layer_get_selected_index(&l);
  pbl_test_assert_eq(after.row, before.row); // selection unchanged
  pbl_test_assert_eq(s_will_change_count, 0);
  pbl_test_assert_eq(s_select_click_count, 0);
}

// ---- Center-focused (carousel): the focus stays pinned at the viewport centre ----

// A pan on a center-focused menu moves the row crossing the centre into the selection, live,
// through the will_change contract. The offset keeps following the finger — no re-centring
// happens until liftoff.
PBL_TEST(menu_layer, touch_pan_center_focused_tracks_center_row) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t base = scroll_layer_get_content_offset(&l.scroll_layer).y; // row 0 centred
  prv_reset_touch_counters();
  // Drag up two (uniform 44px) rows: row 2 crosses the centre.
  menu_layer_touch_handle_pan_update(&l, GPoint(0, base), GPoint(0, -88));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2); // focus tracked the centre
  pbl_test_assert_eq(s_will_change_count, 1);                   // through the contract
  pbl_test_assert_eq(s_selection_changed_count, 1);
  pbl_test_assert_eq(s_select_click_count, 0); // a pan never activates
  // The finger owns the offset: no re-centring mid-pan.
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, base - 88);
}

// A veto keeps the old row focused; the content still scrolls under it.
PBL_TEST(menu_layer, touch_pan_center_focused_veto_keeps_selection) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t base = scroll_layer_get_content_offset(&l.scroll_layer).y;
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Veto;
  menu_layer_touch_handle_pan_update(&l, GPoint(0, base), GPoint(0, -88));
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0); // vetoed: focus stays
  pbl_test_assert_eq(s_selection_changed_count, 0);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y,
                     base - 88); // still scrolled
}

// Liftoff adopts the row under the centre and glides it to the exact centre (this replaces the
// former "#27 free scroll everywhere" behaviour for center-focused menus).
PBL_TEST(menu_layer, touch_snap_center_focused_settles_center_row) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t base = scroll_layer_get_content_offset(&l.scroll_layer).y;
  prv_reset_touch_counters();
  // -100 leaves the centre inside row 2 but off its exact centre, so a settle is required (a
  // two-row drag of -88 would land dead-centre and hide a missing settle).
  menu_layer_touch_handle_snap(&l, GPoint(0, base), GPoint(0, -100), GPointZero);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2); // nearest row adopted
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(s_select_click_count, 0); // snapping never activates
  // The settle glide is animated. The stubbed property animation cannot be driven to its target
  // here, so assert it was scheduled; the exact-centre target math is pinned by the cancel test,
  // which runs the same settle synchronously.
  Animation *settle = property_animation_get_animation(l.scroll_layer.animation);
  pbl_test_assert(settle != nullptr);
  pbl_test_assert(animation_is_scheduled(settle));
}

// A cancelled pan on a carousel re-centres synchronously (no animation to outlive the handover).
PBL_TEST(menu_layer, touch_cancel_center_focused_recenters) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t base = scroll_layer_get_content_offset(&l.scroll_layer).y;
  prv_reset_touch_counters();
  menu_layer_touch_handle_pan_update(&l, GPoint(0, base), GPoint(0, -100)); // row 2, off-grid
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
  menu_layer_touch_handle_cancel(&l);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y,
                     90 - l.selection.y - l.selection.h / 2); // immediately centred
  pbl_test_assert_eq(s_select_click_count, 0);
}

// Selection-dependent cell heights (the round launcher configuration): crossing a boundary
// reflows the rows — the newly focused row inflates toward the centre — and the selection span
// must reflect the new layout while the offset keeps following the finger.
PBL_TEST(menu_layer, touch_pan_center_focused_tracks_with_focus_heights) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                             .get_cell_height = prv_get_row_height_depending_on_selection_state,
                             .selection_will_change = prv_touch_will_change,
                             .selection_changed = prv_touch_selection_changed,
                             .select_click = prv_touch_select_click,
                           });
  menu_layer_reload_data(&l);
  const int FOCUSED = MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT;
  const int NORMAL = menu_cell_basic_cell_height();
  const int16_t base = scroll_layer_get_content_offset(&l.scroll_layer).y;
  prv_reset_touch_counters();
  // Aim the centre at the exact middle of row 1 under the OLD layout (row 1 spans
  // [FOCUSED, FOCUSED + NORMAL) while row 0 is still focused), robust to the constants' parity.
  const int16_t target_offset = (int16_t)(90 - FOCUSED - NORMAL / 2);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, base), GPoint(0, target_offset - base));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
  pbl_test_assert_eq(l.selection.y, NORMAL);  // row 0 deflated above it
  pbl_test_assert_eq(l.selection.h, FOCUSED); // the focused row inflated
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, target_offset);
}

// ---- Criterion 3: a tap on a plain menu selects AND activates in one gesture (phone model);
// a carousel keeps the two-step (tap centres, tap on the centred row activates) ----

// A tap on a row that is NOT the current selection selects it (through the will_change contract)
// and activates it in the same gesture — the "scroll, then tap the item you want" flow opens in
// ONE tap. The commit does not scroll: the row stays exactly where the finger touched it.
PBL_TEST(menu_layer, touch_tap_unselected_selects_and_activates) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Passthrough;
  // Default selection is row 0; tap row 2 (unselected).
  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22));     // row 2, offset 0
  pbl_test_assert_eq(s_will_change_count, 1);                   // the full contract ran
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2); // selection moved to the tapped row
  pbl_test_assert_eq(s_select_click_count, 0); // opened once it has been drawn selected
  prv_open_tapped_row(&l);
  pbl_test_assert_eq(s_select_click_count, 1); // and it activated in the same tap
  pbl_test_assert_eq(s_select_click_index.row, 2);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0); // no re-centre scroll
}

// A tap on the row that IS the current selection activates it, without re-running the contract.
PBL_TEST(menu_layer, touch_tap_selected_activates) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 2), MenuRowAlignNone, false); // select, no scroll
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22)); // tap the already-selected row 2
  prv_open_tapped_row(&l);
  pbl_test_assert_eq(s_select_click_count, 1); // activated
  pbl_test_assert_eq(s_select_click_index.row, 2);
  pbl_test_assert_eq(s_will_change_count, 0); // no reselection contract on the selected row
}

// The "tapped == selection" check keys off the committed selection INDEX, not the on-screen
// position: a selection committed off-centre (button nav, MenuRowAlignNone commits) must still
// activate when tapped.
PBL_TEST(menu_layer, touch_tap_selected_offcenter_activates) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  // Commit selection to row 3 but leave it OFF-CENTRE (screen centre is 90; row 3 sits at ~154).
  menu_layer_set_selected_index(&l, MenuIndex(0, 3), MenuRowAlignNone, false);
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 3 * 44 + 22)); // tap where row 3 currently sits
  prv_open_tapped_row(&l);
  pbl_test_assert_eq(s_select_click_count, 1); // activated despite not being centred
  pbl_test_assert_eq(s_select_click_index.row, 3);
  pbl_test_assert_eq(s_will_change_count, 0);
}

PBL_TEST(menu_layer, touch_tap_veto_no_select_no_activate) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Veto;
  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22)); // taps row 2, but veto keeps row 0
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0); // no selection change
  pbl_test_assert_eq(s_select_click_count, 0);                  // no activation
}

PBL_TEST(menu_layer, touch_tap_redirect_selects_without_activating) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Redirect;
  s_will_change_redirect = MenuIndex(0, 5);
  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22));     // taps row 2, redirected to row 5
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 5); // selected the third row
  pbl_test_assert_eq(s_select_click_count, 0);                  // but did NOT activate
}

// A tap-select on a center-focused menu plays the button-style jump animation instead of
// re-centring synchronously: the index commit is deferred to the jump's half-way point, while the
// double-tap window records the jump's target immediately.
PBL_TEST(menu_layer, touch_tap_center_focused_schedules_jump) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignCenter, false); // offset 24
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 154 + 24)); // row 3 (content_y 154), on-screen at 178
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(s_select_click_count, 0); // select, not activate
  // The jump is in flight: index not yet committed, target recorded for the double-tap window.
  pbl_test_assert(l.animation.animation != nullptr);
  pbl_test_assert(animation_is_scheduled(l.animation.animation));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
  pbl_test_assert_eq(l.animation.new_selection.index.row, 3);
  pbl_test_assert_eq(l.last_selected_index.row, 3);
  // Driving the jump to its end commits the selection and centres the target row.
  AnimationPrivate *jump = (AnimationPrivate *)l.animation.animation;
  jump->implementation->update(l.animation.animation, ANIMATION_NORMALIZED_MAX);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  pbl_test_assert_eq(s_selection_changed_count, 1);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y,
                     90 - l.selection.y - l.selection.h / 2);
}

// A fast second tap while the jump is still in flight must activate the jump's TARGET. The commit
// is still pending (the index is the old row), so this pins that the double-tap window records
// animation.new_selection and not the stale selection.index.
PBL_TEST(menu_layer, touch_double_tap_during_center_focused_jump) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 110 + 68)); // row 2 (content_y 110), row 0 centred
  pbl_test_assert_eq(s_select_click_count, 0);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0); // commit still pending
  fake_rtc_increment_ticks((uint64_t)100 * PBL_TICK_HZ / 1000); // within the 300ms window
  menu_layer_touch_handle_tap(&l, GPoint(72, 110 + 68));        // same spot, mid-jump
  pbl_test_assert_eq(s_select_click_count, 1);
  pbl_test_assert_eq(s_select_click_index.row, 2); // the jump target, not the stale row 0
}

// The finger coming down again does not lose the row a tap is still to open.
PBL_TEST(menu_layer, touch_tap_pending_opens_on_touchdown) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22));
  menu_layer_touch_handle_touchdown(&l);
  pbl_test_assert_eq(s_select_click_count, 1);
  pbl_test_assert_eq(s_select_click_index.row, 2);
  pbl_test_assert(!l.touch_press_pending);
  pbl_test_assert(l.touch_press_timer == nullptr);
}

// A button press takes over: the row is not opened behind the user's back.
PBL_TEST(menu_layer, touch_tap_pending_dropped_on_button) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22));
  menu_down_click_handler(nullptr, &l);
  pbl_test_assert(!l.touch_press_pending);
  pbl_test_assert(l.touch_press_timer == nullptr);
  pbl_test_assert_eq(s_select_click_count, 0);
}

// A menu that goes away takes the row a tap is still to open with it.
PBL_TEST(menu_layer, touch_tap_pending_dropped_on_deinit) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  menu_layer_touch_handle_tap(&l, GPoint(72, 2 * 44 + 22));
  AppTimer *timer = (AppTimer *)l.touch_press_timer;
  pbl_test_assert(fake_app_timer_is_scheduled(timer));
  menu_layer_deinit(&l);
  pbl_test_assert(!fake_app_timer_is_scheduled(timer));
  pbl_test_assert_eq(s_select_click_count, 0);
}

// ---- Criterion 3a: plain menus have no double-tap special case — every tap activates ----

// Two taps on the same row activate it twice (e.g. toggling a checkbox row on and then off). The
// first tap selects + activates in one gesture; the second lands on the now-selected row and
// activates again. No double-tap window is ever armed on a plain menu.
PBL_TEST(menu_layer, touch_tap_each_tap_activates) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Passthrough;

  menu_layer_touch_handle_tap(&l, GPoint(72, 3 * 44 + 22)); // row 3: select + activate
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  prv_open_tapped_row(&l);
  pbl_test_assert_eq(s_select_click_count, 1);
  pbl_test_assert_eq(s_select_click_index.row, 3);
  pbl_test_assert(!l.double_tap_armed); // plain taps never arm the window

  fake_rtc_increment_ticks((uint64_t)100 * PBL_TICK_HZ / 1000); // a fast second tap...
  menu_layer_touch_handle_tap(&l, GPoint(72, 3 * 44 + 22)); // ...same spot (the row never moved)
  prv_open_tapped_row(&l);
  pbl_test_assert_eq(s_select_click_count, 2); // ...simply activates again
  pbl_test_assert_eq(s_select_click_index.row, 3);
}

// Carousel: the recorded double-tap index is the committed (range-clamped) jump target, never the
// raw will_change output — a redirect to an out-of-range row must not hand select_click an OOB
// index on the fast second tap.
PBL_TEST(menu_layer, touch_double_tap_records_clamped_selection) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  // Tap 1: taps row 2 (row 0 centred at offset 68); will_change redirects out of range, and
  // menu_layer_set_selected_index clamps the jump target to the last valid row.
  s_will_change_mode = WillChange_Redirect;
  s_will_change_redirect = MenuIndex(0, 999);
  menu_layer_touch_handle_tap(&l, GPoint(72, 110 + 68));
  pbl_test_assert_eq(s_select_click_count, 0);                      // selected, not activated
  const uint16_t clamped_row = l.animation.new_selection.index.row; // the jump's committed target
  pbl_test_assert(clamped_row < 999);                               // proved clamped to a valid row

  // Tap 2 inside the window: priority 1 activates the RECORDED index, which must be the clamped
  // row, never the out-of-range 999 the client redirect asked for.
  fake_rtc_increment_ticks((uint64_t)100 * PBL_TICK_HZ / 1000); // +100ms < 300ms
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 110 + 68));
  pbl_test_assert_eq(s_select_click_count, 1);
  pbl_test_assert_eq(s_select_click_index.row, clamped_row); // clamped, NOT the out-of-range 999
}

// Fix B: a vetoed tap must change NOTHING — in particular it must not re-centre the (off-centre)
// old selection. A vetoed tap on a visible other row must not call set_selected_index at all, so
// the scroll offset stays exactly where it was and nothing activates.
//
// A center_focused menu is used so a (buggy) re-centre would be observable synchronously: even the
// animated jump applies the scroll position at schedule time (only the content-offset trick
// animates), so a wrong set_selected_index call would move the offset before this test's assert.
// The veto early-return branch exercised here is the same one used by ordinary menus.
PBL_TEST(menu_layer, touch_tap_veto_does_not_recenter) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  // Commit selection to row 3 (centred), then a free scroll pushes it off-centre.
  menu_layer_set_selected_index(&l, MenuIndex(0, 3), MenuRowAlignCenter, false);
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -20), false);
  const int16_t offset_before = scroll_layer_get_content_offset(&l.scroll_layer).y;
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Veto;
  // Tap at screen y 22 => content_y 42 => row 0 (a visible row that is not the selected row 3).
  menu_layer_touch_handle_tap(&l, GPoint(72, 22));
  pbl_test_assert_eq(s_will_change_count, 1);                   // the contract ran
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3); // veto kept the old selection
  pbl_test_assert_eq(s_select_click_count, 0);                  // no activation
  // Offset unchanged: a re-centre would have snapped row 3 back to the middle (a different offset).
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, offset_before);
}

// A2: a non-tap selection move (button nav) between two carousel taps disarms the double-tap
// window, so the second in-window tap goes through the normal tap path instead of activating the
// stale recorded row. Without the disarm at the selection choke point, this would wrongly fire.
PBL_TEST(menu_layer, touch_button_nav_disarms_double_tap) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Passthrough;

  // Tap row 2 (row 0 centred at offset 68): schedules the jump and arms the window.
  menu_layer_touch_handle_tap(&l, GPoint(72, 110 + 68));
  pbl_test_assert(l.double_tap_armed);
  pbl_test_assert_eq(s_select_click_count, 0);

  // Button nav moves the selection through the non-tap choke point -> must disarm the window.
  menu_layer_set_selected_next(&l, false /* down */, MenuRowAlignCenter, false);
  pbl_test_assert(!l.double_tap_armed);

  // A tap within the 300ms window on a not-selected row: with the arm gone it is an ordinary
  // carousel tap-select (no activation). A stale arm would have activated the recorded row here.
  fake_rtc_increment_ticks((uint64_t)100 * PBL_TICK_HZ / 1000); // +100ms < 300ms
  prv_reset_touch_counters();
  const int16_t off = scroll_layer_get_content_offset(&l.scroll_layer).y;
  menu_layer_touch_handle_tap(&l, GPoint(72, 154 + off)); // row 3 (content_y 154)
  pbl_test_assert_eq(s_select_click_count, 0);            // selected, not activated
  pbl_test_assert_eq(s_will_change_count, 1);             // the normal tap contract ran
}

// A2: menu_layer_reload_data disarms the window, so a reload that deletes the recorded row cannot
// let a follow-up in-window tap activate a now out-of-range index (client OOB on select_click).
PBL_TEST(menu_layer, touch_reload_disarms_double_tap) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Passthrough;

  // Tap row 2 (row 0 centred at offset 68): schedules the jump and arms the window.
  menu_layer_touch_handle_tap(&l, GPoint(72, 110 + 68));
  pbl_test_assert(l.double_tap_armed);
  pbl_test_assert_eq(s_select_click_count, 0);

  // Reload shrinking the list so the recorded row 2 no longer exists must disarm the window.
  s_num_rows = 2;
  menu_layer_reload_data(&l);
  pbl_test_assert(!l.double_tap_armed);

  // A tap within the window must NOT activate the stale (now out-of-range) row 2.
  fake_rtc_increment_ticks((uint64_t)100 * PBL_TICK_HZ / 1000); // +100ms < 300ms
  prv_reset_touch_counters();
  const int16_t off = scroll_layer_get_content_offset(&l.scroll_layer).y;
  menu_layer_touch_handle_tap(&l, GPoint(72, 66 + off)); // row 1 (content_y 66)
  pbl_test_assert_eq(s_select_click_count, 0);           // no stale activation
}

// ---- Criterion 4: the highlight slides over the rows near the ends of the list, where the
// content cannot scroll, and stays at the centre of the view in between ----

PBL_TEST(menu_layer, touch_pan_slides_highlight_near_the_top) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  prv_follow_pan(&l, -30);
  // The content stays put and the highlight is 30 down, across rows 0 and 1
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 30);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1); // its centre, at 52, is in row 1
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(s_select_click_count, 0);

  menu_layer_touch_handle_pan_update(&l, GPointZero, GPoint(0, -44));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 44);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
  pbl_test_assert_eq(s_will_change_count, 1);
}

PBL_TEST(menu_layer, touch_pan_keeps_highlight_centred_mid_list) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  // To 222, in row 5 (220..264): the content scrolls and the rows slide through the highlight
  prv_follow_pan(&l, -200);
  const int16_t offset_y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert_eq(offset_y, 90 - 222);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 5);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y + offset_y, (180 - 44) / 2);
}

PBL_TEST(menu_layer, touch_pan_slides_highlight_near_the_bottom) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();

  // To 400, in the last row (396..440): the content is at its end and the highlight goes on
  prv_follow_pan(&l, -378);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, -280);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 9);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 400 - 22);
}

// ---- Criterion 5: offset stays within coarse bounds (short content + center_focused widening)
// ----

PBL_TEST(menu_layer, touch_clamp_content_shorter_than_viewport) {
  MenuLayer l;
  s_num_rows = 1; // content shorter than the 180px viewport => lower bound is 0 via min()
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -100));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 100));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
}

PBL_TEST(menu_layer, touch_clamp_center_focused_widens) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t frame_h = l.scroll_layer.layer.frame.size.h;
  const int16_t content_h = scroll_layer_get_content_size(&l.scroll_layer).h;
  // With the first row selected the top bound is its exact centred rest offset; the selection is
  // not the last row, so the bottom bound keeps the coarse half-frame widen.
  const int16_t widened_max = (int16_t)((frame_h - 44) / 2);
  const int16_t widened_min =
      PBL_MIN((int16_t)(frame_h - content_h), (int16_t)0) - (int16_t)(frame_h / 2);

  // center_focused widens the bounds so the terminal rows can reach the centre; past the widened
  // edge the pan rubber-bands by the shared damp mapping instead of hard-clamping.
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 300));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y,
                     scroll_layer_touch_overscroll_damp(300, widened_min, widened_max, frame_h));
  pbl_test_assert(scroll_layer_get_content_offset(&l.scroll_layer).y > widened_max);

  // The widen is symmetric: the min bound is lowered by frame_h/2 too, and the rubber band hangs
  // off the widened min; dropping the min_y widen would damp from the un-widened min instead.
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, 0), false);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -3000));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y,
                     scroll_layer_touch_overscroll_damp(-3000, widened_min, widened_max, frame_h));
  pbl_test_assert(scroll_layer_get_content_offset(&l.scroll_layer).y < widened_min);
}

// ---- Criterion 6: a cancelled pan leaves the selection alone and fires no client callback ----

PBL_TEST(menu_layer, touch_cancel_leaves_selection_unchanged) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 1), MenuRowAlignNone, false);
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -20), false); // centre over row 2
  prv_reset_touch_counters();
  menu_layer_touch_handle_cancel(&l);
  pbl_test_assert_eq(s_will_change_count, 0);                   // no contract call
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1); // selection untouched by the cancel
  pbl_test_assert_eq(s_selection_changed_count, 0);
  pbl_test_assert_eq(s_select_click_count, 0);
}

// ---- Swipes: swapped horizontal convention (right = BACK, left = no-op) ----

PBL_TEST(menu_layer, touch_swipe_right_emits_back) {
  prv_touch_nav_setup();
  s_bridge.overrides_back = false; // no back handler => the bridge pops the window
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  menu_layer_touch_handle_swipe(&l, SwipeDirection_Right);
  pbl_test_assert_eq(s_bridge.pop_count, 1); // right emits BACK
  pbl_test_assert_eq(s_bridge.emit_count, 0);
  pbl_test_assert_eq(s_select_click_count, 0); // and does NOT activate
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, touch_swipe_left_does_nothing) {
  prv_touch_nav_setup();
  s_bridge.overrides_back = false;
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 3), MenuRowAlignNone, false);
  prv_reset_touch_counters();
  menu_layer_touch_handle_swipe(&l, SwipeDirection_Left);
  pbl_test_assert_eq(s_select_click_count, 0); // left no longer activates
  pbl_test_assert_eq(s_bridge.emit_count, 0);  // and emits nothing
  pbl_test_assert_eq(s_bridge.pop_count, 0);   // and does NOT pop / go BACK
  menu_layer_deinit(&l);
}

// ---- Criterion 8: legacy-2.x menus are not registered; normal menus are ----

PBL_TEST(menu_layer, touch_legacy2_not_registered) {
  prv_touch_nav_setup();
  process_manager_set_compiled_with_legacy2_sdk(true);
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  pbl_test_assert(s_touch_nav_state.menu_head ==
                  nullptr); // not a Tier-1 widget => falls back to the bridge
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, touch_registered_and_deregistered) {
  prv_touch_nav_setup();
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  pbl_test_assert(s_touch_nav_state.menu_head != nullptr);
  menu_layer_deinit(&l);
  pbl_test_assert(s_touch_nav_state.menu_head == nullptr);
}

// ---- Criterion 8a: init->init without deinit routes; double deinit is a no-op ----

PBL_TEST(menu_layer, touch_double_init_and_double_deinit) {
  prv_touch_nav_setup();
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  // Re-init the same menu without deinit: the registry stays a single entry (dedupe by address).
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  pbl_test_assert(s_touch_nav_state.menu_head != nullptr);
  pbl_test_assert(s_touch_nav_state.menu_head->next == nullptr);
  // The re-init zeroed the node while it was still registered; the registry must restore its layer
  // so a gesture still ROUTES to this menu (routing matches by node->layer, which the earlier
  // direct-handler assertion never exercised).
  pbl_test_assert_ptr_eq(s_touch_nav_state.menu_head->layer, menu_layer_get_layer(&l));
  // And the handlers still drive the menu.
  prv_follow_pan(&l, -44);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
  // First deinit removes it from the registry and drains the shared recognizer set; the second
  // touch-nav deregistration is a safe no-op (no animation is pending, so the base deinit is too).
  menu_layer_deinit(&l);
  pbl_test_assert(s_touch_nav_state.menu_head == nullptr);
  menu_layer_deinit(&l);
  pbl_test_assert(s_touch_nav_state.menu_head == nullptr);
}

// ---- Criterion 7: deinit mid-gesture cancels with no callbacks; the next gesture still works ----

typedef struct {
  TouchEventType type;
  int16_t x;
  int16_t y;
} DriveEvent;

static void prv_drive(TouchEventType type, int16_t x, int16_t y) {
  const TouchEvent e = {.type = type, .x = x, .y = y, .non_navigational = false};
  touch_nav_dispatch(&e, &s_touch_nav_state);
}

static void prv_advance_ms(uint32_t ms) {
  fake_rtc_increment_ticks((uint64_t)ms * PBL_TICK_HZ / 1000);
}

PBL_TEST(menu_layer, touch_deinit_mid_gesture_cancels) {
  prv_touch_nav_setup();
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 200, 300));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  layer_add_child(&s_root_layer, menu_layer_get_layer(&l));

  // Drive a vertical pan to Started through the dispatcher so the Tier-1 route latches and the menu
  // becomes the gesture target.
  prv_drive(TouchEvent_Touchdown, 100, 150);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 110);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 70);
  pbl_test_assert(menu_layer_touch_is_gesture_target(&l));

  // Destroy the widget under a live window: the gesture is cancelled with NO client callbacks.
  prv_reset_touch_counters();
  menu_layer_deinit(&l);
  pbl_test_assert_eq(s_will_change_count, 0);
  pbl_test_assert_eq(s_selection_changed_count, 0);
  pbl_test_assert(!menu_layer_touch_is_gesture_target(&l));

  // The next menu + touch still works (routing recovered).
  MenuLayer l2;
  menu_layer_init(&l2, &GRect(0, 0, 200, 300));
  prv_set_touch_callbacks(&l2);
  menu_layer_reload_data(&l2);
  layer_add_child(&s_root_layer, menu_layer_get_layer(&l2));
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Passthrough;
  // A tap on the unselected row 2 selects and activates it (routing recovered).
  menu_layer_touch_handle_tap(&l2, GPoint(100, 2 * 44 + 22));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l2).row, 2);
  pbl_test_assert_eq(s_will_change_count, 1);
  menu_layer_deinit(&l2);
}

// ---- Recognizer-set arbitration: the per-type touch filter scopes each set to its type ----
//
// A MenuLayer and an independent ScrollLayer registered on the SAME task share one global
// recognizer
// list, so their pan recognizers would otherwise compete: whichever crosses the pan threshold first
// triggers and FAILS the other, regardless of which widget the finger is on. Registering the menu
// first puts its pan ahead of the scroll pan on the list, the ordering under which the pre-fix bug
// has the menu pan win a scroll gesture (resolving no menu target, a no-op) while the scroll pan is
// failed -> the ScrollLayer scrolls by NEITHER finger nor the old bridge. The per-type touch filter
// fixes this by gating each set on the gesture's latched active layer.

// Bring up a menu (registered first) and an independent scroll layer on disjoint regions of one
// root,
// so the recognizer manager's active-layer hit-test resolves a touch to exactly one of them.
static void prv_make_menu_and_scroll(MenuLayer *menu, ScrollLayer *scroll) {
  menu_layer_init(menu, &GRect(0, 0, 200, 180));
  prv_set_touch_callbacks(menu);
  menu_layer_reload_data(menu);
  layer_add_child(&s_root_layer, menu_layer_get_layer(menu));

  scroll_layer_init(scroll, &GRect(0, 200, 200, 180));
  scroll_layer_set_content_size(scroll, GSize(200, 600));
  layer_add_child(&s_root_layer, scroll_layer_get_layer(scroll));

  pbl_test_assert(s_touch_nav_state.menu_head != nullptr);
  pbl_test_assert(s_touch_nav_state.scroll_head != nullptr);
}

// The key regression: a pan whose active layer is the ScrollLayer scrolls it 1:1 and is NOT
// eaten by
// the menu set. (Fails on the pre-filter code; passes with the filter.)
PBL_TEST(menu_layer, scroll_gesture_not_eaten_by_menu) {
  prv_touch_nav_setup();
  MenuLayer menu;
  ScrollLayer scroll;
  prv_make_menu_and_scroll(&menu, &scroll);

  prv_drive(TouchEvent_Touchdown, 100, 300); // active layer -> the standalone ScrollLayer
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 260); // 40px up -> pan Started on the scroll set
  pbl_test_assert(scroll_layer_touch_is_gesture_target(&scroll));
  pbl_test_assert(!menu_layer_touch_is_gesture_target(&menu));
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 230); // Updated -> live scroll
  prv_drive(TouchEvent_Liftoff, 100, 230);        // Completed -> final commit

  pbl_test_assert(scroll_layer_get_content_offset(&scroll).y < 0); // scrolled by finger
  pbl_test_assert_eq(scroll_layer_get_content_offset(&menu.scroll_layer).y, 0); // menu inert

  scroll_layer_deinit(&scroll);
  menu_layer_deinit(&menu);
}

// Symmetric: a pan whose active layer is the MenuLayer scrolls the menu; the scroll set bows out.
PBL_TEST(menu_layer, menu_gesture_not_eaten_by_scroll) {
  prv_touch_nav_setup();
  MenuLayer menu;
  ScrollLayer scroll;
  prv_make_menu_and_scroll(&menu, &scroll);

  prv_drive(TouchEvent_Touchdown, 100, 90); // active layer -> the MenuLayer
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 50); // 40px up -> pan Started on the menu set
  pbl_test_assert(menu_layer_touch_is_gesture_target(&menu));
  pbl_test_assert(!scroll_layer_touch_is_gesture_target(&scroll));
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 20); // Updated -> live scroll
  prv_drive(TouchEvent_Liftoff, 100, 20);        // Completed -> final commit

  pbl_test_assert_eq(menu_layer_get_selected_index(&menu).row, 1);   // the menu took the pan
  pbl_test_assert_eq(scroll_layer_get_content_offset(&scroll).y, 0); // scroll set inert

  scroll_layer_deinit(&scroll);
  menu_layer_deinit(&menu);
}

// ---- П4: UP/DOWN reconciliation after a free pixel scroll ----

// After a free scroll pushes the selection OFF-screen, DOWN must step from the row nearest the
// viewport centre (what the user actually sees), not from the off-screen selection. Otherwise the
// selection teleports across the list.
PBL_TEST(menu_layer, step_reconciles_offscreen_selection) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180)); // 10 rows * 44 = 440 content, max scroll -260
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 0), MenuRowAlignNone, false);
  prv_reset_touch_counters();

  // Free-scroll to the bottom: selection row 0 (content 0..44) is now well above the viewport.
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -260), false);
  // Viewport-centre content_y = 90 - (-260) = 350 => row 7 (308..352).
  MenuIndex center;
  pbl_test_assert(menu_layer_touch_find_row_at_content_y(&l, 350, &center));
  pbl_test_assert_eq(center.row, 7);

  menu_down_click_handler(nullptr, &l);
  // Stepped from the CENTRE row 7 -> row 8, NOT selection+1 (row 1) of the off-screen row 0.
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 8);
  pbl_test_assert(menu_layer_get_selected_index(&l).row != 1);
  pbl_test_assert_eq(s_select_click_count, 0); // reselect never activates
}

// The mandatory gate: when the selection is VISIBLE, UP/DOWN behaves exactly as a non-touch build
// (steps from the real selection). No reconcile, no pull-to-centre.
PBL_TEST(menu_layer, step_visible_selection_unchanged) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 0), MenuRowAlignNone, false);
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, 0), false);
  prv_reset_touch_counters();

  // Selection row 0 is on screen; the viewport centre is row 2 (88..132). If the gate wrongly fired
  // it would reselect row 2 and step to row 3. With the gate, DOWN simply steps 0 -> 1.
  menu_down_click_handler(nullptr, &l);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
  pbl_test_assert_eq(s_select_click_count, 0);
}

// Off-screen selection but the viewport centre lands on a section header/gap: reconcile must fall
// back gracefully (step from the current selection as today), with no crash.
PBL_TEST(menu_layer, step_offscreen_center_on_header_falls_back) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 168));
  menu_layer_set_callbacks(&l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_five_rows,
                             .get_num_sections = prv_two_sections,
                             .get_header_height = prv_header_20,
                             .draw_header = (MenuLayerDrawHeaderCallback)prv_draw_row,
                             .get_separator_height = prv_sep_0,
                             .select_click = prv_touch_select_click,
                           });
  menu_layer_reload_data(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 0), MenuRowAlignNone, false);
  prv_reset_touch_counters();

  // Section-1 header spans content [240, 260). Offset -160 puts the viewport centre at
  // content_y = 84 - (-160) = 244 (inside that header) while selection (0,0) at content [20,64) is
  // off-screen (viewport shows content [160, 328]).
  scroll_layer_set_content_offset(&l.scroll_layer, GPoint(0, -160), false);
  MenuIndex miss;
  pbl_test_assert(!menu_layer_touch_find_row_at_content_y(&l, 244, &miss)); // centre is a header

  menu_down_click_handler(nullptr, &l);
  // No reconcile (centre was a header): step from the current selection (0,0) -> (0,1).
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).section, 0);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
  pbl_test_assert_eq(s_select_click_count, 0);
}

// =============================================================================================
// Unified widget set: gestures driven THROUGH touch_nav_dispatch (not the apply functions).
// These exercise the Ф1 vtable path end to end: Touchdown latches the menu as the migrated widget
// target, and the unified (tap, pan, swipe) set drives it via s_menu_touch_nav_ops.

// A quick, stationary tap through the dispatcher (Touchdown then Liftoff, no movement).
static void prv_menu_dispatch_tap(int16_t x, int16_t y) {
  prv_drive(TouchEvent_Touchdown, x, y);
  prv_advance_ms(30);
  prv_drive(TouchEvent_Liftoff, x, y);
}

static MenuLayer *prv_dispatch_menu_setup(MenuLayer *l) {
  menu_layer_init(l, &GRect(0, 0, 200, 300));
  prv_set_touch_callbacks(l);
  menu_layer_reload_data(l);
  layer_add_child(&s_root_layer, menu_layer_get_layer(l));
  return l;
}

// ---- Tap through the dispatcher honours the full selection_will_change contract ----

// (a) Passthrough: a tap on an unselected row runs the contract, selects it, and activates it in
// the same gesture (plain menus open on a single tap).
PBL_TEST(menu_layer, dispatch_tap_passthrough_selects) {
  prv_touch_nav_setup();
  MenuLayer l;
  prv_dispatch_menu_setup(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Passthrough;
  prv_menu_dispatch_tap(100, 2 * 44 + 22);                      // row 2 (offset 0)
  pbl_test_assert_eq(s_will_change_count, 1);                   // the contract ran through dispatch
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2); // selection moved to the tapped row
  prv_open_tapped_row(&l);
  pbl_test_assert_eq(s_select_click_count, 1); // and it activated
  pbl_test_assert_eq(s_select_click_index.row, 2);
  menu_layer_deinit(&l);
}

// (b) Veto: a tap the client vetoes changes nothing (selection stays, no activate).
PBL_TEST(menu_layer, dispatch_tap_veto_changes_nothing) {
  prv_touch_nav_setup();
  MenuLayer l;
  prv_dispatch_menu_setup(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Veto;
  prv_menu_dispatch_tap(100, 2 * 44 + 22); // taps row 2, veto keeps the default row 0
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0); // veto kept the old selection
  pbl_test_assert_eq(s_select_click_count, 0);
  menu_layer_deinit(&l);
}

// (c) Redirect: a tap the client redirects selects the redirected row, without activating.
PBL_TEST(menu_layer, dispatch_tap_redirect_selects_target) {
  prv_touch_nav_setup();
  MenuLayer l;
  prv_dispatch_menu_setup(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Redirect;
  s_will_change_redirect = MenuIndex(0, 5);
  prv_menu_dispatch_tap(100, 2 * 44 + 22);                      // taps row 2, redirected to row 5
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 5); // selected the redirect target
  pbl_test_assert_eq(s_select_click_count, 0);
  menu_layer_deinit(&l);
}

// ---- Pan through the dispatcher moves the selection, which rests on a row on liftoff ----

PBL_TEST(menu_layer, dispatch_pan_moves_selection_and_rests) {
  prv_touch_nav_setup();
  MenuLayer l;
  prv_dispatch_menu_setup(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 2), MenuRowAlignNone, false);
  prv_reset_touch_counters();

  // Touchdown, then a first update 40px up crosses the pan threshold: the pan Starts and only
  // latches where the selection is. delta_since_start is re-anchored to (0,0) at Start.
  prv_drive(TouchEvent_Touchdown, 100, 200);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 160); // pan Started at y=160
  pbl_test_assert(menu_layer_touch_is_gesture_target(&l));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
  pbl_test_assert_eq(s_will_change_count, 0);

  // A second update 30px further up takes the selection from 110 to 140, in row 3 (132..176).
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 130);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  pbl_test_assert_eq(s_will_change_count, 1);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 140 - 22);

  // Liftoff lets the selection go on, then rest on a row.
  prv_drive(TouchEvent_Liftoff, 100, 130);
  pbl_test_assert(!menu_layer_touch_is_gesture_target(&l)); // latch cleared on completion
  prv_follow_coast_end(&l);
  pbl_test_assert(menu_layer_get_selected_index(&l).row >= 3);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, l.selection.y);
  pbl_test_assert_eq(s_select_click_count, 0);
  menu_layer_deinit(&l);
}

// A pan pre-empted mid-gesture (a fresh navigational Touchdown) is dropped cleanly: the selection
// rests where the pan had it and no client callback fires. (The pan recognizer delivers no
// Cancelled event on a reset -- see pan.c prv_cancel -- so the widget's cancel handler does not
// run: the Touchdown itself puts the highlight back on its row.)
PBL_TEST(menu_layer, dispatch_pan_cancel_is_clean) {
  prv_touch_nav_setup();
  MenuLayer l;
  prv_dispatch_menu_setup(&l);
  menu_layer_set_selected_index(&l, MenuIndex(0, 2), MenuRowAlignNone, false);

  prv_drive(TouchEvent_Touchdown, 100, 200);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 160); // pan Started
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 130); // the selection goes to row 3
  pbl_test_assert(menu_layer_touch_is_gesture_target(&l));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  pbl_test_assert(l.inverter.layer.frame.origin.y != l.selection.y);
  prv_reset_touch_counters();

  // A new navigational Touchdown pre-empts the in-flight pan: the manager resets and unwinds the
  // pan with no snap. The selection rests on its row and no client callback fires.
  prv_drive(TouchEvent_Touchdown, 100, 200);
  pbl_test_assert_eq(s_will_change_count, 0);
  pbl_test_assert_eq(s_selection_changed_count, 0);
  pbl_test_assert_eq(s_select_click_count, 0);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, l.selection.y);
  menu_layer_deinit(&l);
}

// A fast vertical flick moves the selection of the menu: the unified swipe mask is Left|Right, so a
// vertical gesture is a pan, never a swipe, and emits no navigation button.
PBL_TEST(menu_layer, dispatch_vertical_flick_scrolls_not_swipe) {
  prv_touch_nav_setup();
  s_bridge.overrides_back = false;
  MenuLayer l;
  prv_dispatch_menu_setup(&l);
  prv_reset_touch_counters();

  prv_drive(TouchEvent_Touchdown, 100, 220);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 140); // fast upward move -> pan Started
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 80); // the selection follows
  prv_drive(TouchEvent_Liftoff, 100, 80);
  pbl_test_assert(menu_layer_get_selected_index(&l).row >= 1); // moved by the flick
  pbl_test_assert_eq(s_bridge.emit_count, 0);                  // NOT emitted as a swipe
  pbl_test_assert_eq(s_bridge.pop_count, 0);
  pbl_test_assert_eq(s_select_click_count, 0);
  menu_layer_deinit(&l);
}

// A no-trigger gesture (a dead-zone Touchdown with no widget under the finger) leaves the manager
// idle: the unified set is failed at the latch, so no filtered-out recognizer lingers Possible.
PBL_TEST(menu_layer, dispatch_no_trigger_leaves_manager_idle) {
  prv_touch_nav_setup();
  // Status-bar dead zone, no registered widget -> route Dropped: the bridge set is failed AND the
  // unified set is failed at latch (the resolver found no migrated widget).
  prv_drive(TouchEvent_Touchdown, 100, 4);
  pbl_test_assert_eq(s_touch_nav_state.route, TouchNavRoute_Dropped);
  pbl_test_assert_eq(recognizer_get_state(s_touch_nav_state.widget_tap), RecognizerState_Failed);
  pbl_test_assert_eq(recognizer_get_state(s_touch_nav_state.widget_pan), RecognizerState_Failed);
  pbl_test_assert_eq(recognizer_get_state(s_touch_nav_state.widget_swipe), RecognizerState_Failed);

  // Liftoff with nothing triggered returns the manager to idle: no stuck Possible recognizer
  // (wart).
  prv_drive(TouchEvent_Liftoff, 100, 4);
  pbl_test_assert_eq(s_recognizer_manager.state, RecognizerManagerState_WaitForTouchdown);
}

// =============================================================================================
// Flick (plain menus): off the finger the selection goes on at the finger's speed, through every
// row on the way, and rests on a row. Same geometry as above. The stubbed animation never runs,
// so the frames are driven by hand.

PBL_TEST(menu_layer, touch_flick_coasts_selection) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  // The drag left the selection at 110; projection = 110 + 500 * 240 / 1000 = 230, in row 5
  // (220..264), whose centre is at 242 -> the full 3*TAU duration.
  prv_follow_pan(&l, -88);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -88), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);
  Animation *anim = l.touch_follow_animation;
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(l.touch_follow_y, 110);
  pbl_test_assert_eq(l.touch_follow_to, 242);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), TOUCH_FLING_MAX_DURATION_MS);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2); // no liftoff jump

  // Three quarters of the way, at 209: row 4 (176..220) is the selection
  prv_follow_coast_frame(&l, (ANIMATION_NORMALIZED_MAX / 4) * 3);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 4);

  prv_follow_coast_end(&l);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(l.touch_follow_animation == nullptr);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 5);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 90 - 242);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 220);
  pbl_test_assert_eq(s_select_click_count, 0);
}

// The coast ends on the first or last row at most; the truncated distance shortens the duration
// (with the floor applied), so the coast does not crawl into the end.
PBL_TEST(menu_layer, touch_flick_stops_at_the_first_row) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  // The drag left the selection at 110; upward projection = 110 - 720 -> the centre of row 0;
  // d = 88 -> raw T = 3000*88/3000 = 88 -> floored.
  prv_follow_pan(&l, -88);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -88), GPoint(0, 3000));
  pbl_test_assert(l.touch_fling_active);
  pbl_test_assert_eq(l.touch_follow_to, 22);
  pbl_test_assert(animation_get_duration(l.touch_follow_animation, false, false) <
                  TOUCH_FLING_MAX_DURATION_MS);
  prv_follow_coast_end(&l);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
}

// Below the flick threshold the selection only glides onto the row it is in.
PBL_TEST(menu_layer, touch_slow_liftoff_glides_onto_row) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  // To 122, in row 2 (88..132), whose centre is at 110
  prv_follow_pan(&l, -100);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -100),
                               GPoint(0, -(TOUCH_FLING_MIN_VELOCITY_PX_S - 1)));
  pbl_test_assert(!l.touch_fling_active); // a tap right after it is a tap
  pbl_test_assert_eq(l.touch_follow_to, 110);
  prv_follow_coast_end(&l);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 90 - 110);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 88);
}

// A coast that is stopped half way leaves no state behind; whoever stopped it has the selection.
PBL_TEST(menu_layer, touch_flick_stopped_clears_state) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_follow_pan(&l, -88);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -88), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);
  Animation *anim = l.touch_follow_animation;
  pbl_test_assert(s_anim_handlers.stopped != nullptr);
  pbl_test_assert_ptr_eq(s_anim_handlers_context, &l);
  animation_unschedule(anim);
  s_anim_handlers.stopped(anim, false /* finished */, s_anim_handlers_context);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(l.touch_follow_animation == nullptr);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
}

// A button press ends a coast on the row it is in, then acts from there.
PBL_TEST(menu_layer, touch_flick_ended_by_button) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_follow_pan(&l, -88);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -88), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);

  menu_down_click_handler(nullptr, &l);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(l.touch_follow_animation == nullptr);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 3); // one step from row 2
}

// =============================================================================================
// Inertial fling (center-focused carousels): the coast tracks the row crossing the centre live,
// then the stopped handler settles the final row to the exact centre. Geometry: 10 rows x 44px,
// frame 180 -> row r centres at offset 68 - 44r; widened clamp [-370, 90]. Coast frames are
// simulated through the animation's actual setter (the PBL_T_STATIC internal offset setter), NOT
// scroll_layer_set_content_offset: the public call unschedules the running animation, which a
// real animation frame never does, and would mask a tracking path that kills the coast.

void prv_scroll_layer_set_content_offset_internal(ScrollLayer *scroll_layer, GPoint offset);

PBL_TEST(menu_layer, touch_fling_center_tracks_rows_and_settles) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 68); // row 0 centred
  prv_reset_touch_counters();

  // The drag lands at -32 (centre inside row 2, tracked live by the pan); the fast liftoff then
  // schedules the coast toward -32 + (-800 * 240 / 1000) = -224, starting from the current offset
  // (no jump).
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 68), GPoint(0, -100));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
  pbl_test_assert_eq(s_will_change_count, 1);
  menu_layer_touch_handle_snap(&l, GPoint(0, 68), GPoint(0, -100), GPoint(0, -800));
  pbl_test_assert(l.touch_fling_active);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, -32); // no liftoff jump
  Animation *anim = property_animation_get_animation(l.scroll_layer.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -224);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), TOUCH_FLING_MAX_DURATION_MS);

  // A coast frame at -120 puts the centre (content y 210) inside row 4: the offset-changed
  // handler steps the selection there through the will_change contract.
  prv_scroll_layer_set_content_offset_internal(&l.scroll_layer, GPoint(0, -120));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 4);
  pbl_test_assert_eq(s_will_change_count, 2);
  pbl_test_assert_eq(s_selection_changed_count, 2);
  pbl_test_assert_eq(s_select_click_count, 0); // a coast never activates
  // Regression: the reselect on a row crossing must NOT unschedule the coast (the selection
  // highlight update's change_ongoing_animation path once killed the fling on the first crossing).
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert(l.touch_fling_active);

  // The final coast frame lands at the target: centre (content y 314) is inside row 7.
  prv_scroll_layer_set_content_offset_internal(&l.scroll_layer, GPoint(0, -224));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 7);

  // Coast end: the stopped handler clears the flag, restores defaults, and glides row 7 to its
  // exact centre (offset 68 - 44*7 = -240).
  animation_unschedule(anim);
  s_anim_handlers.stopped(anim, true /* finished */, s_anim_handlers_context);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(animation_is_scheduled(anim)); // the settle glide was scheduled
  pbl_test_assert_eq(s_anim_to.y, -240);
  // (Defaults restoration is asserted in the unscheduled_no_settle test: the stubbed
  // property_animation_init zeroes the duration on the settle's re-init, unlike the real one.)
}

// A veto mid-coast keeps the old focus; the end-of-coast reconcile settles back to the vetoed
// row's centre instead of the row the content stopped under.
PBL_TEST(menu_layer, touch_fling_center_veto_reconciles) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  s_will_change_mode = WillChange_Veto;

  menu_layer_touch_handle_pan_update(&l, GPoint(0, 68), GPoint(0, -100));
  menu_layer_touch_handle_snap(&l, GPoint(0, 68), GPoint(0, -100), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0); // vetoed: focus stays
  Animation *anim = property_animation_get_animation(l.scroll_layer.animation);
  prv_scroll_layer_set_content_offset_internal(&l.scroll_layer, GPoint(0, -152));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0); // still vetoed mid-coast
  pbl_test_assert_eq(s_selection_changed_count, 0);

  animation_unschedule(anim);
  s_anim_handlers.stopped(anim, true /* finished */, s_anim_handlers_context);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, 68); // settle back to the vetoed row 0's centre
}

// A not-finished stop (caught, or something else took the offset) only clears state: whoever
// unscheduled the coast owns the settle, so none is scheduled here.
PBL_TEST(menu_layer, touch_fling_center_unscheduled_no_settle) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  menu_layer_touch_handle_snap(&l, GPoint(0, 68), GPoint(0, -100), GPoint(0, -500));
  Animation *anim = property_animation_get_animation(l.scroll_layer.animation);
  pbl_test_assert(l.touch_fling_active);
  animation_unschedule(anim);
  s_anim_handlers.stopped(anim, false /* finished */, s_anim_handlers_context);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(!animation_is_scheduled(anim));
  pbl_test_assert_eq(animation_get_duration(anim, false, false), ANIMATION_DEFAULT_DURATION_MS);
}

// =============================================================================================
// Catch-to-stop: a Touchdown during a coast stops it, the selection gliding onto the nearest row,
// and the tap that gesture may become is swallowed (a catch is a stop, not a select).

PBL_TEST(menu_layer, touch_catch_stops_fling_and_swallows_tap) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_follow_pan(&l, -88);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -88), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);
  pbl_test_assert_eq(l.touch_follow_to, 242);

  // Finger down mid-coast: the selection, still at 110, glides onto its row, and the gesture is
  // marked as a catch.
  menu_layer_touch_handle_touchdown(&l);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(l.touch_tap_swallow);
  pbl_test_assert_eq(l.touch_follow_to, 110);
  prv_reset_touch_counters();

  // The catch's tap is swallowed: no selection contract, no activation; the flag is consumed.
  menu_layer_touch_handle_tap(&l, GPoint(72, 22));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 2);
  pbl_test_assert_eq(s_will_change_count, 0);
  pbl_test_assert_eq(s_select_click_count, 0);
  pbl_test_assert(!l.touch_tap_swallow);

  // A following gesture with no coast to catch taps normally. The menu rests on row 2, offset
  // -20: screen y 66 is in row 1.
  menu_layer_touch_handle_touchdown(&l);
  pbl_test_assert(!l.touch_tap_swallow);
  pbl_test_assert(l.touch_follow_animation == nullptr);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, -20);
  menu_layer_touch_handle_tap(&l, GPoint(72, 66));
  pbl_test_assert_eq(s_will_change_count, 1); // tap-select ran the contract this time
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 1);
}

// A caught-then-abandoned gesture (the catch became a pan, not a tap) leaves a stale swallow mark;
// the next Touchdown reassigns it, so a later legitimate tap is never eaten.
PBL_TEST(menu_layer, touch_catch_abandoned_swallow_reassigned) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_follow_pan(&l, -88);
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, -88), GPoint(0, -500));
  menu_layer_touch_handle_touchdown(&l); // catch
  pbl_test_assert(l.touch_tap_swallow);
  // ...the gesture becomes a pan (no tap consumes the flag), from where the selection was...
  menu_layer_touch_handle_pan_started(&l);
  pbl_test_assert_eq(l.touch_follow_y, 110);
  menu_layer_touch_handle_pan_update(&l, GPointZero, GPoint(0, 20));
  menu_layer_touch_handle_snap(&l, GPointZero, GPoint(0, 20), GPointZero);
  // The next Touchdown has nothing to catch: the flag is assigned false, and the tap selects.
  menu_layer_touch_handle_touchdown(&l);
  pbl_test_assert(!l.touch_tap_swallow);
  prv_reset_touch_counters();
  menu_layer_touch_handle_tap(&l, GPoint(72, 22));
  pbl_test_assert_eq(s_will_change_count, 1);
}

// Catching a coasting carousel does not dead-stop off-grid: the catch glides the nearest row to
// the centre (a catch-and-hold past the tap window would otherwise freeze the carousel misaligned).
PBL_TEST(menu_layer, touch_catch_center_focused_settles_to_row) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  prv_reset_touch_counters();
  menu_layer_touch_handle_snap(&l, GPoint(0, 68), GPoint(0, -100), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);
  // A coast frame lands at -120: the centre is inside row 4 (tracked live).
  prv_scroll_layer_set_content_offset_internal(&l.scroll_layer, GPoint(0, -120));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 4);

  menu_layer_touch_handle_touchdown(&l);
  pbl_test_assert(!l.touch_fling_active);
  pbl_test_assert(l.touch_tap_swallow);
  // The catch scheduled a settle toward row 4's exact centre: 68 - 44*4 = -108.
  Animation *anim = property_animation_get_animation(l.scroll_layer.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -108);
}

// Scrollbar overlay
//////////////////////

GRect prv_scrollbar_thumb_rect(MenuLayer *menu_layer, int16_t content_top_y);

static void prv_init_scrollbar_menu(MenuLayer *l) {
  menu_layer_init(l, &GRect(0, 0, 144, 168));
  menu_layer_set_callbacks(l, nullptr,
                           &(MenuLayerCallbacks){
                             .draw_row = prv_draw_row,
                             .get_num_rows = prv_get_num_rows,
                           });
}

PBL_TEST(menu_layer, scrollbar_shows_on_touch_pan_and_times_out) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  pbl_test_assert(!l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer == nullptr);

  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -40));
  pbl_test_assert(l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer != nullptr);
  pbl_test_assert(fake_app_timer_is_scheduled((AppTimer *)l.scrollbar_hide_timer));

  pbl_test_assert(app_timer_trigger((AppTimer *)l.scrollbar_hide_timer));
  pbl_test_assert(!l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer == nullptr);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, scrollbar_not_shown_on_button_scroll) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  // Button scrolling moves the offset through the selection, not a touch gesture
  menu_layer_set_selected_index(&l, MenuIndex(0, 5), MenuRowAlignTop, false);
  pbl_test_assert(scroll_layer_get_content_offset(&l.scroll_layer).y < 0);
  pbl_test_assert(!l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer == nullptr);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, scrollbar_not_shown_when_content_fits) {
  s_num_rows = 2;
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -40));
  pbl_test_assert(!l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer == nullptr);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, scrollbar_rearms_timer_while_scrolling) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -40));
  AppTimer *timer = (AppTimer *)l.scrollbar_hide_timer;
  pbl_test_assert(timer != nullptr);
  // A further pan movement reschedules the same timer instead of registering a new one
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -60));
  pbl_test_assert((AppTimer *)l.scrollbar_hide_timer == timer);
  pbl_test_assert(l.scrollbar_visible);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, scrollbar_kept_alive_by_fling_coast) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  // Fast liftoff schedules an inertial coast and shows the scrollbar
  menu_layer_touch_handle_snap(&l, GPoint(0, -40), GPoint(0, -60), GPoint(0, -500));
  pbl_test_assert(l.touch_fling_active);
  pbl_test_assert(l.scrollbar_visible);

  // Even if the hide timer fires mid-coast, the next coast frame re-shows and re-arms it
  pbl_test_assert(app_timer_trigger((AppTimer *)l.scrollbar_hide_timer));
  pbl_test_assert(!l.scrollbar_visible);
  prv_scroll_layer_set_content_offset_internal(&l.scroll_layer, GPoint(0, -120));
  pbl_test_assert(l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer != nullptr);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, scrollbar_set_hidden) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  menu_layer_set_scrollbar_hidden(&l, true);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -40));
  pbl_test_assert(!l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer == nullptr);

  // Re-enabling shows it on the next touch scroll; hiding while visible clears it immediately
  menu_layer_set_scrollbar_hidden(&l, false);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, -40), GPoint(0, -20));
  pbl_test_assert(l.scrollbar_visible);
  AppTimer *timer = (AppTimer *)l.scrollbar_hide_timer;
  pbl_test_assert(timer != nullptr);
  menu_layer_set_scrollbar_hidden(&l, true);
  pbl_test_assert(!l.scrollbar_visible);
  pbl_test_assert(l.scrollbar_hide_timer == nullptr);
  pbl_test_assert(!fake_app_timer_is_scheduled(timer));
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, scrollbar_thumb_rect_geometry) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t frame_w = 144;
  const int16_t frame_h = 168;
  const int16_t content_h = scroll_layer_get_content_size(&l.scroll_layer).h;
  pbl_test_assert(content_h > frame_h);
  const int16_t scrollable_h = content_h - frame_h;
  const int16_t track_h = frame_h - 2; // 1px margin at each end
  const int16_t thumb_h = (int16_t)(((int32_t)track_h * frame_h) / content_h);

  // Top of the list: thumb rests at the top track margin
  GRect r = prv_scrollbar_thumb_rect(&l, 0);
  pbl_test_assert_eq(r.origin.x, frame_w - 4); // 1px margin + 3px thumb
  pbl_test_assert_eq(r.size.w, 3);
  pbl_test_assert_eq(r.origin.y, 1);
  pbl_test_assert_eq(r.size.h, thumb_h);

  // Bottom of the list: thumb ends at the bottom track margin (content-space coordinates)
  r = prv_scrollbar_thumb_rect(&l, scrollable_h);
  pbl_test_assert_eq(r.origin.y + r.size.h, scrollable_h + frame_h - 1);

  // Center-focused over-scroll past the top clamps the thumb to the track
  r = prv_scrollbar_thumb_rect(&l, -40);
  pbl_test_assert_eq(r.origin.y, -40 + 1);
  menu_layer_deinit(&l);
}

// Overscroll (rubber band)
//////////////////////

PBL_TEST(menu_layer, overscroll_pan_rubber_bands_past_top) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t frame_h = 168;
  const int16_t content_h = scroll_layer_get_content_size(&l.scroll_layer).h;
  pbl_test_assert(content_h > frame_h);
  const int16_t min_y = (int16_t)(frame_h - content_h);

  // A pull past the top follows the shared damp mapping: some movement, but less than the finger.
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 50));
  const int16_t y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert_eq(y, scroll_layer_touch_overscroll_damp(50, min_y, 0, frame_h));
  pbl_test_assert(y > 0);
  pbl_test_assert(y < 50);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, overscroll_snap_springs_back_to_edge) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 50));
  const int16_t overscrolled_y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert(overscrolled_y > 0);

  // Liftoff (even a fast one) glides back to the edge instead of coasting or snapping.
  menu_layer_touch_handle_snap(&l, GPoint(0, 0), GPoint(0, 50), GPoint(0, 2000));
  Animation *anim = property_animation_get_animation(l.scroll_layer.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, 0);
  pbl_test_assert(!l.touch_fling_active); // a spring-back is not a coast
  // The glide starts from the rubber-banded offset; nothing snapped yet.
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, overscrolled_y);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, overscroll_cancel_restores_instantly) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 50));
  pbl_test_assert(scroll_layer_get_content_offset(&l.scroll_layer).y > 0);

  menu_layer_touch_handle_cancel(&l);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
  Animation *anim = property_animation_get_animation(l.scroll_layer.animation);
  pbl_test_assert(!anim || !animation_is_scheduled(anim));
  menu_layer_deinit(&l);
}

// Overscroll highlight stretch
//////////////////////

PBL_TEST(menu_layer, overscroll_stretch_fills_gap_at_top) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t cell_h = l.selection.h;
  pbl_test_assert_eq(l.selection.y, 0); // first row selected

  // Pulling past the top rubber-bands the offset; the selection background extends up to the
  // viewport top so the exposed gap reads as the selected cell stretching.
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 50));
  const int16_t offset_y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert(offset_y > 0);
  pbl_test_assert(l.overscroll_stretched);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, -offset_y);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, cell_h + offset_y);

  // Tracking the finger back into range restores the natural height and clears the flag; the
  // highlight is where the finger has it.
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, -10));
  pbl_test_assert(!l.overscroll_stretched);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 10);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, cell_h);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, overscroll_pull_from_mid_list_reaches_first_row) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t cell_h = l.selection.h;
  menu_layer_set_selected_index(&l, MenuIndex(0, 5), MenuRowAlignCenter, false);

  // The selection goes up through the rows to the first one, and only then is the list pulled.
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPointZero, GPoint(0, 5 * cell_h));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
  pbl_test_assert(!l.overscroll_stretched);

  menu_layer_touch_handle_pan_update(&l, GPointZero, GPoint(0, 5 * cell_h + 50));
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0);
  pbl_test_assert(scroll_layer_get_content_offset(&l.scroll_layer).y > 0);
  pbl_test_assert(l.overscroll_stretched);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, overscroll_stretch_fills_gap_at_bottom) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t frame_h = 168;
  const int16_t min_y = (int16_t)(frame_h - scroll_layer_get_content_size(&l.scroll_layer).h);
  menu_layer_set_selected_index(&l, MenuIndex(0, 9), MenuRowAlignCenter, false);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, min_y);

  // Pulling past the bottom: the highlight extends down to the viewport bottom (covering the
  // bottom padding on the way), anchored at the cell's top.
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, min_y), GPoint(0, -50));
  const int16_t offset_y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert(offset_y < min_y);
  pbl_test_assert(l.overscroll_stretched);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, l.selection.y);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y + l.inverter.layer.frame.size.h,
                     frame_h - offset_y); // content-space viewport bottom
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, overscroll_stretch_follows_spring_back) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t cell_h = l.selection.h;
  menu_layer_touch_handle_pan_started(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 50));
  pbl_test_assert(l.overscroll_stretched);

  // Liftoff schedules the offset spring-back toward the edge; the stretch is offset-derived, so
  // each animation frame shrinks it, and reaching the edge restores the natural frame.
  menu_layer_touch_handle_snap(&l, GPoint(0, 0), GPoint(0, 50), GPoint(0, 0));
  pbl_test_assert(
      animation_is_scheduled(property_animation_get_animation(l.scroll_layer.animation)));
  pbl_test_assert_eq(s_anim_to.y, 0);
  scroll_layer_touch_set_content_offset_overscrolled(&l.scroll_layer, 5); // a mid-glide frame
  pbl_test_assert(l.overscroll_stretched);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, -5);
  scroll_layer_touch_set_content_offset_overscrolled(&l.scroll_layer,
                                                     0); // the glide lands on the edge
  pbl_test_assert(!l.overscroll_stretched);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, 0);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, cell_h);
  menu_layer_deinit(&l);
}

PBL_TEST(menu_layer, overscroll_stretch_resets_on_cancel) {
  MenuLayer l;
  prv_init_scrollbar_menu(&l);
  const int16_t cell_h = l.selection.h;
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 0), GPoint(0, 50));
  pbl_test_assert(l.overscroll_stretched);

  // A cancelled gesture restores the offset instantly, and the stretch follows.
  menu_layer_touch_handle_cancel(&l);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&l.scroll_layer).y, 0);
  pbl_test_assert(!l.overscroll_stretched);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, cell_h);
  menu_layer_deinit(&l);
}

// Center-focused highlight pin during touch scrolling
//////////////////////

PBL_TEST(menu_layer, touch_center_pin_holds_highlight_during_pan) {
  MenuLayer l;
  const int16_t frame_h = 180;
  menu_layer_init(&l, &GRect(0, 0, 144, frame_h));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t centered_pad = (frame_h - 44) / 2; // 68: row 0 centred offset

  // Mid-pan the highlight is pinned to the viewport centre, not to the selected row.
  menu_layer_touch_handle_pan_update(&l, GPoint(0, centered_pad), GPoint(0, -30));
  const int16_t offset_y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert_eq(offset_y, centered_pad - 30);
  pbl_test_assert(l.touch_center_pin);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, -offset_y + centered_pad);
  pbl_test_assert(l.inverter.layer.frame.origin.y != l.selection.y); // row 0 is mid-transit

  // A centre crossing re-selects the row underneath but the box does not move with it.
  menu_layer_touch_handle_pan_update(&l, GPoint(0, centered_pad), GPoint(0, -188));
  const int16_t offset2_y = scroll_layer_get_content_offset(&l.scroll_layer).y;
  pbl_test_assert(menu_layer_get_selected_index(&l).row > 0);
  pbl_test_assert(l.touch_center_pin);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, -offset2_y + centered_pad);
}

PBL_TEST(menu_layer, touch_center_pin_releases_when_row_lands) {
  MenuLayer l;
  const int16_t frame_h = 180;
  menu_layer_init(&l, &GRect(0, 0, 144, frame_h));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t centered_pad = (frame_h - 44) / 2;

  menu_layer_touch_handle_pan_update(&l, GPoint(0, centered_pad), GPoint(0, -188));
  pbl_test_assert(l.touch_center_pin);
  const uint16_t row = menu_layer_get_selected_index(&l).row;

  // The settle glide's final frame centres the selected row exactly: the pin releases and the
  // highlight is back on the row's own frame.
  const int16_t settled_y = (int16_t)(centered_pad - (44 * row));
  prv_scroll_layer_set_content_offset_internal(&l.scroll_layer, GPoint(0, settled_y));
  pbl_test_assert(!l.touch_center_pin);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, l.selection.y);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, l.selection.h);
}

PBL_TEST(menu_layer, touch_center_pin_cleared_by_button_step) {
  MenuLayer l;
  menu_layer_init(&l, &GRect(0, 0, 144, 180));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  menu_layer_touch_handle_pan_update(&l, GPoint(0, 68), GPoint(0, -30));
  pbl_test_assert(l.touch_center_pin);

  // A button step hands the highlight back to the selection and its own animations.
  menu_down_click_handler(nullptr, &l);
  pbl_test_assert(!l.touch_center_pin);
}

PBL_TEST(menu_layer, touch_center_pin_moves_with_row_past_the_edge) {
  MenuLayer l;
  const int16_t frame_h = 180;
  menu_layer_init(&l, &GRect(0, 0, 144, frame_h));
  menu_layer_set_center_focused(&l, true);
  prv_set_touch_callbacks(&l);
  menu_layer_reload_data(&l);
  const int16_t rest_y = (frame_h - 44) / 2; // row 0 centred

  // Pulling past the first row's centred rest rubber-bands the offset; the box has no next row
  // to transit to, so it glues to the row and moves together with the pull.
  menu_layer_touch_handle_pan_update(&l, GPoint(0, rest_y), GPoint(0, 50));
  pbl_test_assert(scroll_layer_get_content_offset(&l.scroll_layer).y > rest_y);
  pbl_test_assert_eq(menu_layer_get_selected_index(&l).row, 0);
  pbl_test_assert_eq(l.inverter.layer.frame.origin.y, l.selection.y);
  pbl_test_assert_eq(l.inverter.layer.frame.size.h, l.selection.h);
}
