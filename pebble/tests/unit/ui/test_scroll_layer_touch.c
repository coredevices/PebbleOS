/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>

#include <applib/ui/scroll_layer_private.h>
#include <fake_rtc.h>
#include <pbl_test.h>
#include <pebble/applib/ui/animation_private.h>
#include <pebble/applib/ui/property_animation_private.h>
#include <pebble/applib/ui/recognizer/recognizer.h>
#include <pebble/applib/ui/recognizer/recognizer_list.h>
#include <pebble/applib/ui/recognizer/recognizer_manager.h>
#include <pebble/applib/ui/recognizer/swipe.h>
#include <pebble/applib/ui/recognizer/touch_nav.h>
#include <pebble/applib/ui/scroll_layer.h>
#include <pebble_asserts.h>
#include <stubs_app_state.h>

// Stubs
/////////////////////

// ---------------------------------------------------------------------------------------------
// Touch-navigation harness (CONFIG_TOUCH). scroll_layer.c resolves the per-task touch-nav state
// through these accessors; the recognizer manager needs a few window/layer collaborators to link.

static bool s_nav_enabled = true;
bool sys_touch_nav_enabled(void) {
  return s_nav_enabled;
}
bool sys_touch_app_nav_active(void) {
  return false;
}

static TouchNavState s_touch_nav_state;
struct TouchNavState *app_state_get_touch_nav_state(void) {
  return &s_touch_nav_state;
}
struct TouchNavState *modal_manager_get_touch_nav_state(void) {
  return &s_touch_nav_state;
}

static Layer s_root_layer; // window root, holds the scroll layer while driving pans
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

// Fake bridge ops so swipe-right BACK / swipe-left SELECT are observable.
typedef struct FakeBridgeOps {
  bool overrides_back;
  bool animating;
  int pop_count;
  int emit_count;
  ButtonId last_emit;
} FakeBridgeOps;
static FakeBridgeOps s_bridge;
static bool prv_bridge_is_animating(void *ctx) {
  return ((FakeBridgeOps *)ctx)->animating;
}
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

// Bring up a real per-task touch-nav state so scroll_layer_init() registers into a live registry.
static void prv_touch_nav_setup(void) {
  s_bridge = (FakeBridgeOps){};
  s_bridge_ops = (TouchNavOps){
    .is_animating = prv_bridge_is_animating,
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
////////////////////
void graphics_context_set_compositing_mode(GContext *ctx, GCompOp mode) {
}
void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bitmap, const GRect *rect) {
}
GDrawState graphics_context_get_drawing_state(GContext *ctx) {
  return (GDrawState){};
}
void graphics_context_set_drawing_state(GContext *ctx, GDrawState draw_state) {
}

bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  return false;
}
void window_set_click_config_provider_with_context(struct Window *window,
                                                   ClickConfigProvider click_config_provider,
                                                   void *context) {
}
void window_set_click_context(ButtonId button_id, void *context) {
}
void window_schedule_render(struct Window *window) {
}
void window_single_repeating_click_subscribe(ButtonId button_id, uint16_t repeat_interval_ms,
                                             ClickHandler handler) {
}

// ---------------------------------------------------------------------------------------------
// Strong overrides of the PBL_WEAK animation stubs: capture the animation's to-target and stopped
// handler so the fling physics are observable and the coast end can be simulated by the test.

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

// ---------------------------------------------------------------------------------------------
// Test lifecycle

PBL_TEST_SETUP(scroll_layer_touch) {
  fake_rtc_init(0, 0);
  s_anim_to = GPointZero;
  s_anim_handlers = (AnimationHandlers){};
  s_anim_handlers_context = nullptr;
  s_nav_enabled = true;
  // A zeroed state has a NULL manager, so scroll_layer_init() registration is inert for tests that
  // do not opt into the touch-nav harness (prv_touch_nav_setup()).
  s_touch_nav_state = (TouchNavState){};
  scroll_layer_touch_nav_reset_all();
}

PBL_TEST_TEARDOWN(scroll_layer_touch) {
}

// Build a scroll layer with content taller than its frame so there is room to drag.
static void prv_make_tall_scroll(ScrollLayer *sl, GRect frame, int16_t content_h) {
  scroll_layer_init(sl, &frame);
  scroll_layer_set_content_size(sl, GSize(frame.size.w, content_h));
}

static void prv_drive(TouchEventType type, int16_t x, int16_t y) {
  const TouchEvent e = {.type = type, .x = x, .y = y, .non_navigational = false};
  touch_nav_dispatch(&e, &s_touch_nav_state);
}

static void prv_advance_ms(uint32_t ms) {
  fake_rtc_increment_ticks((uint64_t)ms * PBL_TICK_HZ / 1000);
}

// ---------------------------------------------------------------------------------------------
// Registration

PBL_TEST(scroll_layer_touch, registered_and_deregistered) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  pbl_test_assert(s_touch_nav_state.scroll_head != nullptr); // Tier-1 Scroll widget
  pbl_test_assert_ptr_eq(s_touch_nav_state.scroll_head->layer, scroll_layer_get_layer(&sl));
  scroll_layer_deinit(&sl);
  pbl_test_assert(s_touch_nav_state.scroll_head == nullptr);
}

// Init->init without deinit stays a single entry (dedupe by address); double deinit is a no-op.
PBL_TEST(scroll_layer_touch, double_init_and_double_deinit) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_init(&sl, &GRect(0, 0, 200, 300)); // re-init without deinit
  scroll_layer_set_content_size(&sl, GSize(200, 900));
  pbl_test_assert(s_touch_nav_state.scroll_head != nullptr);
  pbl_test_assert(s_touch_nav_state.scroll_head->next == nullptr);
  pbl_test_assert_ptr_eq(s_touch_nav_state.scroll_head->layer, scroll_layer_get_layer(&sl));
  scroll_layer_deinit(&sl);
  pbl_test_assert(s_touch_nav_state.scroll_head == nullptr);
  scroll_layer_deinit(&sl); // safe no-op
  pbl_test_assert(s_touch_nav_state.scroll_head == nullptr);
}

// ---------------------------------------------------------------------------------------------
// Criterion (a): a pan drags the content 1:1 and clamps at both ends.

PBL_TEST(scroll_layer_touch, pan_drags_content_1to1_and_clamps) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900); // min offset = 300 - 900 = -600

  // A downward-content pan of -120 moves the offset exactly -120 (1:1).
  scroll_layer_set_content_offset(&sl, GPoint(0, 0), false);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -120));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -120);

  // A further pan continues from the passed base 1:1.
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, -120), GPoint(0, -80));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -200);

  // Past the bottom edge (min(frame_h - content_h, 0) = -600) a huge delta only rubber-bands a
  // damped amount beyond it, matching the shared damp mapping.
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -5000));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y,
                     scroll_layer_touch_overscroll_damp(-5000, -600, 0, 300));
  pbl_test_assert(scroll_layer_get_content_offset(&sl).y < -600);
  pbl_test_assert(scroll_layer_get_content_offset(&sl).y >= -600 - (300 / 6));

  // Same at the top: a positive delta rubber-bands past 0 instead of pulling the content freely.
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, -100), GPoint(0, 5000));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y,
                     scroll_layer_touch_overscroll_damp(4900, -600, 0, 300));
  pbl_test_assert(scroll_layer_get_content_offset(&sl).y > 0);
  pbl_test_assert(scroll_layer_get_content_offset(&sl).y <= 300 / 6);

  scroll_layer_deinit(&sl);
}

// Content shorter than the frame cannot be dragged off its top (lower bound collapses to 0).
PBL_TEST(scroll_layer_touch, short_content_does_not_scroll) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 120); // content shorter than frame
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -300));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, 0);
  scroll_layer_deinit(&sl);
}

// ---------------------------------------------------------------------------------------------
// Criterion (b): a sub-threshold pan (finger barely moves) does not scroll; a real pan does.

PBL_TEST(scroll_layer_touch, subthreshold_pan_does_not_scroll) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // Touchdown then a 3px move: below PAN_START_THRESHOLD_PX (10) so the pan never Starts. The
  // Touchdown latches the scroll layer as the unified target (routing is fixed for the gesture),
  // but with the pan never Starting no content moves.
  prv_drive(TouchEvent_Touchdown, 100, 150);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 147);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, 0); // no scroll
  prv_drive(TouchEvent_Liftoff, 100, 147);

  // A real pan (well past threshold) does scroll, confirming the widget is otherwise live. The pan
  // Starts on the first update (latch only) and live-scrolls on the second (Updated) event.
  prv_drive(TouchEvent_Touchdown, 100, 150);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 110); // 40px up -> pan Started
  pbl_test_assert(scroll_layer_touch_is_gesture_target(&sl));
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 90);               // -> Updated -> live scroll
  pbl_test_assert(scroll_layer_get_content_offset(&sl).y < 0); // content scrolled

  scroll_layer_deinit(&sl);
}

// ---------------------------------------------------------------------------------------------
// Criterion (c): touchdown/pan-start cancels a running scroll animation so the finger takes over.

PBL_TEST(scroll_layer_touch, pan_start_cancels_running_animation) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // Kick off an animated scroll; the animation is now scheduled.
  scroll_layer_set_content_offset(&sl, GPoint(0, -400), true);
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));

  // A pan grabs the content: on pan Start the running animation is unscheduled.
  prv_drive(TouchEvent_Touchdown, 100, 150);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 100); // 50px -> pan Started
  pbl_test_assert(scroll_layer_touch_is_gesture_target(&sl));
  pbl_test_assert(!animation_is_scheduled(anim)); // finger cancelled the fling

  scroll_layer_deinit(&sl);
}

// ---------------------------------------------------------------------------------------------
// Criterion (d): a non-participating third-party app is inert even with the master pref ON.
//
// The opt-in gate is inherited: the app-task twin installs the system touch handler (and thus the
// dispatcher that routes to the Scroll registry) only when the pref is on AND the app participates.
// A non-participating app never reaches the dispatcher, so its registered ScrollLayer never
// scrolls.

// Drive a full pan through the dispatcher only if the app twin would be subscribed. The pan Starts
// on the first update (latch) and live-scrolls on the second (Updated) before liftoff.
static void prv_twin_pan(bool participating, int16_t sy, int16_t my, int16_t ey) {
  if (!touch_nav_app_twin_active(s_nav_enabled, false /* master */, participating,
                                 false /* opted_in */)) {
    return; // twin not subscribed: the dispatcher is never wired, registry stays inert
  }
  prv_drive(TouchEvent_Touchdown, 100, sy);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, my);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, ey);
  prv_advance_ms(20);
  prv_drive(TouchEvent_Liftoff, 100, ey);
}

PBL_TEST(scroll_layer_touch, third_party_inert_with_pref_on) {
  prv_touch_nav_setup();
  s_nav_enabled = true; // master pref ON
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // Third-party app, no opt-in: the twin is inactive despite the pref, so the pan never routes.
  const bool participating = false;
  pbl_test_assert(!touch_nav_app_twin_active(s_nav_enabled, false, participating, false));
  prv_twin_pan(participating, 150, 110, 60);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, 0); // inert
  pbl_test_assert_eq(s_bridge.emit_count, 0);
  pbl_test_assert_eq(s_bridge.pop_count, 0);

  // A participating (system / opted-in) app on the very same registry does scroll.
  const bool sys = true;
  pbl_test_assert(touch_nav_app_twin_active(s_nav_enabled, false, sys, false));
  prv_twin_pan(sys, 150, 110, 60);
  pbl_test_assert(scroll_layer_get_content_offset(&sl).y < 0);

  scroll_layer_deinit(&sl);
}

// ---------------------------------------------------------------------------------------------
// Criterion (e): deinit while this scroll layer is the active gesture target cancels cleanly and
// the next gesture still works.

PBL_TEST(scroll_layer_touch, deinit_mid_gesture_cancels) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // Drive a vertical pan to Started so this scroll layer becomes the gesture target.
  prv_drive(TouchEvent_Touchdown, 100, 150);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 110);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 70);
  pbl_test_assert(scroll_layer_touch_is_gesture_target(&sl));

  // Destroy the widget under a live window: the gesture is cancelled and the target cleared.
  scroll_layer_deinit(&sl);
  pbl_test_assert(!scroll_layer_touch_is_gesture_target(&sl));
  pbl_test_assert(s_touch_nav_state.scroll_head == nullptr);

  // A fresh scroll layer + touch still works (routing recovered).
  ScrollLayer sl2;
  prv_make_tall_scroll(&sl2, GRect(0, 0, 200, 300), 900);
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl2));
  prv_drive(TouchEvent_Touchdown, 100, 150);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 110); // pan Started
  pbl_test_assert(scroll_layer_touch_is_gesture_target(&sl2));
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 80); // Updated -> scroll
  pbl_test_assert(scroll_layer_get_content_offset(&sl2).y < 0);

  scroll_layer_deinit(&sl2);
}

// ---------------------------------------------------------------------------------------------
// Horizontal swipe navigation: right = BACK (pop), left = SELECT.

PBL_TEST(scroll_layer_touch, swipe_right_emits_back) {
  prv_touch_nav_setup();
  s_bridge.overrides_back = false; // no back handler => the bridge pops the window
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_swipe(&sl, SwipeDirection_Right);
  pbl_test_assert_eq(s_bridge.pop_count, 1);
  pbl_test_assert_eq(s_bridge.emit_count, 0);
  scroll_layer_deinit(&sl);
}

PBL_TEST(scroll_layer_touch, swipe_left_emits_select) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_swipe(&sl, SwipeDirection_Left);
  pbl_test_assert_eq(s_bridge.emit_count, 1);
  pbl_test_assert_eq(s_bridge.last_emit, BUTTON_ID_SELECT);
  pbl_test_assert_eq(s_bridge.pop_count, 0);
  scroll_layer_deinit(&sl);
}

// A swipe mid window-transition is dropped (guarded against a double action).
PBL_TEST(scroll_layer_touch, swipe_dropped_while_animating) {
  prv_touch_nav_setup();
  s_bridge.animating = true;
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_swipe(&sl, SwipeDirection_Right);
  scroll_layer_touch_handle_swipe(&sl, SwipeDirection_Left);
  pbl_test_assert_eq(s_bridge.pop_count, 0);
  pbl_test_assert_eq(s_bridge.emit_count, 0);
  scroll_layer_deinit(&sl);
}

// =============================================================================================
// Unified widget set: gestures driven THROUGH touch_nav_dispatch (not the apply functions).
// These exercise the Ф2 vtable path end to end: Touchdown latches the ScrollLayer as the migrated
// widget target, and the unified (tap, pan, swipe) set drives it via s_scroll_touch_nav_ops.

// A quick, stationary tap through the dispatcher (Touchdown then Liftoff, no movement).
static void prv_scroll_dispatch_tap(int16_t x, int16_t y) {
  prv_drive(TouchEvent_Touchdown, x, y);
  prv_advance_ms(30);
  prv_drive(TouchEvent_Liftoff, x, y);
}

// ---- A bare pan through the dispatcher scrolls 1:1 and settles on liftoff ----

PBL_TEST(scroll_layer_touch, dispatch_pan_scrolls_1to1_and_snaps) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900); // min offset = 300 - 900 = -600
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // Touchdown, then a first update 40px up crosses the pan threshold: the pan Starts and only
  // latches the base (offset unchanged). delta_since_start is re-anchored to (0,0) at Start.
  prv_drive(TouchEvent_Touchdown, 100, 200);
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 160); // pan Started at y=160, base latched
  pbl_test_assert(scroll_layer_touch_is_gesture_target(&sl));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, 0);

  // A second update 30px further up live-scrolls the content 1:1 (base 0 + delta -30).
  prv_advance_ms(20);
  prv_drive(TouchEvent_PositionUpdate, 100, 130);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -30);

  // Liftoff settles to the final (unthrottled) offset, still -30, and clears the latch.
  prv_drive(TouchEvent_Liftoff, 100, 130);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -30);
  pbl_test_assert(!scroll_layer_touch_is_gesture_target(&sl));
  pbl_test_assert_eq(s_bridge.emit_count, 0); // a pan is never a bridge button
  pbl_test_assert_eq(s_bridge.pop_count, 0);

  scroll_layer_deinit(&sl);
}

// ---- A tap on a bare ScrollLayer does NOTHING (tap op is NULL, no bridge SELECT) ----

PBL_TEST(scroll_layer_touch, dispatch_tap_does_nothing) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // A stationary tap on the scroll routes to the unified set (the bridge set is failed on the
  // Tier-1 route). ScrollLayer's tap op is NULL, so the tap is dropped: no scroll, and crucially NO
  // bridge SELECT (the tap must not fall through to the Tier-2 bridge).
  prv_scroll_dispatch_tap(100, 150);
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, 0); // no scroll
  pbl_test_assert_eq(s_bridge.emit_count, 0);                    // no SELECT emitted
  pbl_test_assert_eq(s_bridge.pop_count, 0);
  pbl_test_assert(!scroll_layer_touch_is_gesture_target(&sl)); // latch cleared on completion
  // The manager returns to idle after the dropped tap.
  pbl_test_assert_eq(s_recognizer_manager.state, RecognizerManagerState_WaitForTouchdown);

  scroll_layer_deinit(&sl);
}

// ---- A no-trigger gesture on a scroll-only route leaves the manager idle ----
//
// The app's only widget is a ScrollLayer, but the finger lands off it: the resolver finds no
// migrated widget under the active layer, so the unified set is failed at the Touchdown latch
// (symmetric to the bridge exclusion). A gesture that then triggers nothing leaves no recognizer
// stuck Possible -- the manager is idle by construction after liftoff.
PBL_TEST(scroll_layer_touch, dispatch_no_trigger_leaves_manager_idle) {
  prv_touch_nav_setup();
  ScrollLayer sl;
  // Register the scroll away from the top status-bar dead zone so a dead-zone Touchdown does not
  // get routed to it as the sole widget.
  scroll_layer_init(&sl, &GRect(0, 100, 200, 200));
  scroll_layer_set_content_size(&sl, GSize(200, 600));
  layer_add_child(&s_root_layer, scroll_layer_get_layer(&sl));

  // A Touchdown in the top dead zone resolves no widget under the active layer: the unified set is
  // failed at the latch.
  prv_drive(TouchEvent_Touchdown, 100, 4);
  pbl_test_assert(!scroll_layer_touch_is_gesture_target(&sl));
  pbl_test_assert_eq(recognizer_get_state(s_touch_nav_state.widget_tap), RecognizerState_Failed);
  pbl_test_assert_eq(recognizer_get_state(s_touch_nav_state.widget_pan), RecognizerState_Failed);
  pbl_test_assert_eq(recognizer_get_state(s_touch_nav_state.widget_swipe), RecognizerState_Failed);

  // Liftoff with nothing triggered returns the manager to idle: no stuck Possible recognizer.
  prv_drive(TouchEvent_Liftoff, 100, 4);
  pbl_test_assert_eq(s_recognizer_manager.state, RecognizerManagerState_WaitForTouchdown);

  scroll_layer_deinit(&sl);
}

// =============================================================================================
// Inertial fling on liftoff. All physics run through scroll_layer_touch_handle_snap: the released
// offset settles instantly (as before), then the coast animation is scheduled toward the clamped
// projection target = released + v * TAU / 1000 with duration = PBL_CLAMP(2000 * |d| / |v|, MIN,
// MAX). The stubbed animation never moves the content, so the offset assertions see the released
// value while the target/duration assertions pin the physics.

// Below the fling threshold a liftoff settles the offset and schedules nothing (today's behavior).
PBL_TEST(scroll_layer_touch, snap_below_threshold_settles_only) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900); // range [-600, 0]
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -100),
                                 GPoint(0, -(TOUCH_FLING_MIN_VELOCITY_PX_S - 1)));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -100);
  pbl_test_assert(sl.animation == nullptr); // never animated: no coast was scheduled
  scroll_layer_deinit(&sl);
}

// Above the threshold the coast runs toward the unclamped projection with the full 3*TAU duration.
PBL_TEST(scroll_layer_touch, snap_flings_toward_projection) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  // The drag left the content at -100 (last throttled update == released offset here).
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -100));
  // Projection = -100 + (-1000 * 240 / 1000) = -340, inside [-600, 0].
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -100), GPoint(0, -1000));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -100); // no liftoff jump
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -340);
  // Unclamped distance: duration is exactly 3 * TAU (velocity continuity at liftoff).
  pbl_test_assert_eq(animation_get_duration(anim, false, false), TOUCH_FLING_MAX_DURATION_MS);
  scroll_layer_deinit(&sl);
}

// The unthrottled residual between the last throttled pan update and the liftoff is absorbed into
// the coast (the animation starts from the current offset) instead of jumping instantly.
PBL_TEST(scroll_layer_touch, snap_absorbs_unthrottled_residual) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  // Last throttled update left the content at -60; the unthrottled final delta says -100.
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -60));
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -100), GPoint(0, -1000));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -60); // no teleport to -100
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -340); // target still projects from the released offset
  scroll_layer_deinit(&sl);
}

// An edge-truncated target shortens the duration proportionally (T = 3000 * |d| / |v|), so the
// coast keeps the finger's launch speed instead of crawling into the clamp.
PBL_TEST(scroll_layer_touch, snap_clamped_target_shortens_duration) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -500));
  // released = -500; projection = -740 -> clamped to -600; d = -100 -> T = 3000*100/1000 = 300.
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -500), GPoint(0, -1000));
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -600);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), 300);
  scroll_layer_deinit(&sl);
}

// The duration floor: a tiny clamped distance at a high velocity clips to MIN_DURATION.
PBL_TEST(scroll_layer_touch, snap_duration_floor) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -595));
  // released = -595; projection clamps to -600; d = -5 -> raw T = 3000*5/3000 = 5 -> floor 100.
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -595), GPoint(0, -3000));
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -600);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), TOUCH_FLING_MIN_DURATION_MS);
  scroll_layer_deinit(&sl);
}

// The velocity clamp: an absurd velocity is capped at MAX before the projection, pinned through
// the duration (v = -30000 capped to -3600: d = 600 full range -> T = 3000*600/3600 = 500; the
// uncapped velocity would floor the duration at 100 instead).
PBL_TEST(scroll_layer_touch, snap_velocity_clamped) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, 0), GPoint(0, -30000));
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -600); // projection -864 clamped to the content range
  pbl_test_assert_eq(animation_get_duration(anim, false, false), 500);
  scroll_layer_deinit(&sl);
}

// Released at the edge with the velocity pointing further out: the clamped distance collapses to
// zero, so no degenerate coast is scheduled and the liftoff settles as before.
PBL_TEST(scroll_layer_touch, snap_at_edge_schedules_nothing) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -600));
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -600), GPoint(0, -2000));
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -600);
  pbl_test_assert(sl.animation == nullptr);
  scroll_layer_deinit(&sl);
}

// Paging scroll layers never coast: a liftoff settles on a whole page instead. A drag of a quarter
// page or more moves on to the next page.
PBL_TEST(scroll_layer_touch, snap_paging_far_drag_turns_page) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_set_paging(&sl, true);
  pbl_test_assert(scroll_layer_get_paging(&sl));
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, -100));
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -100), GPoint(0, 0));
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, -300);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), TOUCH_PAGE_SNAP_MS);
  scroll_layer_deinit(&sl);
}

// A short, slow drag springs back to the page it started from.
PBL_TEST(scroll_layer_touch, snap_paging_short_drag_springs_back) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_set_paging(&sl, true);
  scroll_layer_set_content_offset(&sl, GPoint(0, -300), false);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, -300), GPoint(0, 40));
  scroll_layer_touch_handle_snap(&sl, GPoint(0, -300), GPoint(0, 40), GPoint(0, 100));
  pbl_test_assert(animation_is_scheduled(property_animation_get_animation(sl.animation)));
  pbl_test_assert_eq(s_anim_to.y, -300);
  scroll_layer_deinit(&sl);
}

// A short flick turns the page too, but never past the last page.
PBL_TEST(scroll_layer_touch, snap_paging_flick_turns_page_within_bounds) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_set_paging(&sl, true);
  scroll_layer_set_content_offset(&sl, GPoint(0, -300), false);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, -300), GPoint(0, 20));
  scroll_layer_touch_handle_snap(&sl, GPoint(0, -300), GPoint(0, 20), GPoint(0, 1000));
  pbl_test_assert_eq(s_anim_to.y, 0);
  scroll_layer_deinit(&sl);

  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_set_paging(&sl, true);
  scroll_layer_set_content_offset(&sl, GPoint(0, -600), false);
  scroll_layer_touch_handle_snap(&sl, GPoint(0, -600), GPoint(0, -20), GPoint(0, -1000));
  // Already on the last page: nothing to settle
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, -600);
  pbl_test_assert(sl.animation == nullptr);
  scroll_layer_deinit(&sl);
}

// The coast's stopped handler restores the shared animation's defaults so a later programmatic
// scroll does not inherit the fling duration/curve/handlers.
PBL_TEST(scroll_layer_touch, fling_stopped_restores_defaults) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -100), GPoint(0, -1000));
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(s_anim_handlers.stopped != nullptr);
  pbl_test_assert_ptr_eq(s_anim_handlers_context, &sl);
  // Simulate the coast ending: the real animation service unschedules, then fires stopped.
  animation_unschedule(anim);
  s_anim_handlers.stopped(anim, true /* finished */, s_anim_handlers_context);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), ANIMATION_DEFAULT_DURATION_MS);
  pbl_test_assert(s_anim_handlers.stopped ==
                  nullptr); // handlers cleared for the next (plain) scroll
  scroll_layer_deinit(&sl);
}

// Catch-before-first-frame: a fling unscheduled without its stopped handler ever firing leaves
// stale parameters; the pan-start path restores them explicitly through the cleanup helper.
PBL_TEST(scroll_layer_touch, fling_cleanup_is_idempotent) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, -100), GPoint(0, -1000));
  Animation *anim = property_animation_get_animation(sl.animation);
  animation_unschedule(anim); // caught: no stopped handler ran
  scroll_layer_touch_fling_cleanup(&sl);
  pbl_test_assert_eq(animation_get_duration(anim, false, false), ANIMATION_DEFAULT_DURATION_MS);
  scroll_layer_touch_fling_cleanup(&sl); // safe to repeat
  pbl_test_assert_eq(animation_get_duration(anim, false, false), ANIMATION_DEFAULT_DURATION_MS);
  scroll_layer_deinit(&sl);
}

// ---------------------------------------------------------------------------------------------
// Rubber-band overscroll: the shared damp mapping is well-behaved, liftoff springs back, and a
// catch mid-spring-back restarts the glide instead of freezing out of bounds.

PBL_TEST(scroll_layer_touch, overscroll_damp_mapping) {
  // In range: identity, edges included.
  pbl_test_assert_eq(scroll_layer_touch_overscroll_damp(-100, -600, 0, 300), -100);
  pbl_test_assert_eq(scroll_layer_touch_overscroll_damp(0, -600, 0, 300), 0);
  pbl_test_assert_eq(scroll_layer_touch_overscroll_damp(-600, -600, 0, 300), -600);

  // Past an edge: strictly beyond it, monotonic, saturating at ~frame_h/6.
  const int16_t max_over = 300 / 6;
  const int16_t small = scroll_layer_touch_overscroll_damp(40, -600, 0, 300);
  const int16_t large = scroll_layer_touch_overscroll_damp(4000, -600, 0, 300);
  pbl_test_assert(small > 0);
  pbl_test_assert(large > small);
  pbl_test_assert(large <= max_over);

  // Symmetric on the bottom edge.
  pbl_test_assert_eq(scroll_layer_touch_overscroll_damp(-600 - 40, -600, 0, 300),
                     (int16_t)(-600 - small));
}

PBL_TEST(scroll_layer_touch, snap_from_overscroll_springs_back) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  // Drag past the top edge: rubber-banded positive offset.
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, 200));
  const int16_t overscrolled_y = scroll_layer_get_content_offset(&sl).y;
  pbl_test_assert(overscrolled_y > 0);
  pbl_test_assert_eq(overscrolled_y, scroll_layer_touch_overscroll_damp(200, -600, 0, 300));

  // Liftoff (even a fast one) glides back to the edge instead of coasting or snapping.
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, 200), GPoint(0, 2000));
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, 0);
  // The glide starts from the rubber-banded offset; nothing snapped yet.
  pbl_test_assert_eq(scroll_layer_get_content_offset(&sl).y, overscrolled_y);
  scroll_layer_deinit(&sl);
}

PBL_TEST(scroll_layer_touch, touchdown_mid_spring_back_restarts_glide) {
  ScrollLayer sl;
  prv_make_tall_scroll(&sl, GRect(0, 0, 200, 300), 900);
  scroll_layer_touch_handle_pan_update(&sl, GPoint(0, 0), GPoint(0, 200));
  scroll_layer_touch_handle_snap(&sl, GPoint(0, 0), GPoint(0, 200), GPoint(0, 0));

  // A finger down catches (stops) the glide; the content must not freeze out of bounds, so a
  // new glide toward the edge is scheduled immediately.
  scroll_layer_touch_handle_touchdown(&sl);
  Animation *anim = property_animation_get_animation(sl.animation);
  pbl_test_assert(anim != nullptr);
  pbl_test_assert(animation_is_scheduled(anim));
  pbl_test_assert_eq(s_anim_to.y, 0);
  scroll_layer_deinit(&sl);
}
