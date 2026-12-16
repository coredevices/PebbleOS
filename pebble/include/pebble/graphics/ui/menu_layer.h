/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/time.h>

#include <pebble/api/menu_layer.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/text/text.h>
#include <pebble/graphics/timer.h>
#include <pebble/graphics/ui/inverter_layer.h>
#include <pebble/graphics/ui/menu_cell_layer.h>
#include <pebble/graphics/ui/scroll_layer.h>

//! @file menu_layer.h
//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup MenuLayer
//! \brief Layer that displays a standard list menu. Data is provided using
//! callbacks.
//!
//! ![](menu_layer.png)
//! <h3>Key Points</h3>
//! * The familiar list-style menu widget, as used throughout the Pebble user
//! interface.
//! * Built on top of \ref ScrollLayer, inheriting all its goodness like
//! animated scrolling, automatic "more content" shadow indicators, etc.
//! * All data needed to render the menu is requested on-demand via callbacks,
//! to avoid the need to keep a lot of data in memory.
//! * Support for "sections". A section is a group of items, visually separated
//! by a header with the name at the top of the section.
//! * Variable heights: each menu item cell and each section header can have
//! its own height. The heights are provided by callbacks.
//! * Deviation from the Layer system for cell drawing: Each menu item does
//! _not_ have its own Layer (to minimize memory usage). Instead, a
//! drawing callback is set onto the \ref MenuLayer that is responsible
//! for drawing each menu item. The \ref MenuLayer will call this callback for each
//! menu item that is visible and needs to be rendered.
//! * Cell and header drawing can be customized by implementing a custom drawing
//! callback.
//! * A few "canned" menu cell drawing functions are provided for convenience,
//! which support the default menu cell layout with a title, optional subtitle
//! and icon.
//!
//! For short, static list menus, consider using \ref SimpleMenuLayer.
//!     @{

//! @internal
//! Constant to indicate that a menu item index is not found
#define MENU_INDEX_NOT_FOUND ((const uint16_t)~0)

//////////////////////
// Menu Layer

struct MenuLayer;

//! @internal
//! Data structure with geometric information of a cell at specific menu index.
//! This is used internally for caching.
typedef struct MenuCellSpan {
  int16_t y;
  int16_t h;
  int16_t sep;
  MenuIndex index;
} MenuCellSpan;

enum {
  MenuLayerColorBackground = 0,
  MenuLayerColorForeground,
  MenuLayerColor_Count,
};
#ifndef __clang__
static_assert(MenuLayerColor_Count == 2, "Bad enum MenuLayerColor");
#endif

enum {
  MenuLayerNoRepeatScrolling = 0,
  MenuLayerRepeatScrollingUp = 1,
  MenuLayerRepeatScrollingDown = 2,
};

//! Data structure of a MenuLayer.
//! @note a `MenuLayer *` can safely be casted to a `Layer *` and
//! `ScrollLayer *` and can thus be used with all other functions that take a
//! `Layer *` or `ScrollLayer *`, respectively, as an argument.
//! <br/>For example, the following is legal:
//! \code{.c}
//! MenuLayer menu_layer;
//! ...
//! layer_set_hidden((Layer *)&menu_layer, true);
//! \endcode
//! @note However there are a few caveats:
//! * Do not try to change to bounds or frame of a \ref MenuLayer, after
//! initializing it.
typedef struct MenuLayer {
  ScrollLayer scroll_layer;
  InverterLayer inverter;
  //! @internal
  struct {
    //! @internal
    //! Cell index + geometry cache of a cell that was in frame during the last redraw
    MenuCellSpan cursor;

    uint8_t button_repeat_scrolling : 2;
  } cache;
  //! @internal
  //! Selected cell index + geometry cache of the selected cell
  MenuCellSpan selection;
  MenuLayerCallbacks callbacks;
  void *callback_context;

  //! Default colors to be used for \ref MenuLayer.
  //! Use MenuLayerColorNormal and MenuLayerColorHighlight for indexing.
  GColor normal_colors[MenuLayerColor_Count];
  GColor highlight_colors[MenuLayerColor_Count];

  //! Animation used for selection, but by apps of the original behaviour.
  struct {
    Animation *animation;
    GRect target; //! The target frame of the animation
    //! cell_layer's bounds.origin will be modified by this to allow for
    //! content scrolling without scrolling the actual cells
    int16_t cell_content_origin_offset_y;
    //! used to express "bouncing" of the highlight
    int16_t selection_extend_top;
    //! same as selection_extend_top but for the bottom
    int16_t selection_extend_bottom;
    //! some animations (e.g. center focused) will use this field to postpone the update of
    //! menulayer.selection (especially for the .index)
    MenuCellSpan new_selection;
  } animation;

  //! @internal
  //! Intrusive Tier-1 touch-navigation registry node (layout-compatible with
  //! \ref TouchNavWidgetNode: four pointers — \c next, \c layer, \c ops, \c widget). Embedding it
  //! here lets a MenuLayer be registered as a Tier-1 touch widget and driven through its apply
  //! vtable. Declared unconditionally (not under \c CONFIG_TOUCH) so the struct layout — and
  //! therefore \c sizeof(MenuLayer) — is identical on every board. It sits right after the
  //! pointer-aligned \c animation struct so it introduces no alignment padding of its own. A
  //! build-time assert in menu_layer.c keeps this node's layout in sync with \ref
  //! TouchNavWidgetNode; the applib_malloc size check tracks the (grown) \c sizeof(MenuLayer).
  struct {
    void *next;
    void *layer;
    void *ops;
    void *widget;
  } touch_nav_node;

  //! @internal
  //! Tier-1 touch tap state for the center-focused "tap selects, second/double tap activates"
  //! behaviour: the last row a tap-select committed and when (pbl_uptime_ticks()). A second tap
  //! within the double-tap window activates that row without re-hit-testing (the row may have
  //! animated to the centre by then). Plain menus activate on the first tap and never arm this
  //! window. Declared unconditionally (not under \c CONFIG_TOUCH) so \c sizeof(MenuLayer) is
  //! identical on every board, and carved from \ref padding below like \ref touch_nav_node. The
  //! timestamp is split into two 32-bit halves rather than a single 8-byte \ref uint64_t on
  //! purpose: a naturally 8-byte-aligned member would raise the struct's alignment to 8 and its
  //! size past the fixed applib-malloc budget (the size check pins \c sizeof(MenuLayer)).
  //! Reassemble via the accessors in menu_layer.c. All three fields are 4-/2-byte aligned, so they
  //! introduce no alignment padding.
  uint32_t last_select_ticks_hi;
  uint32_t last_select_ticks_lo;
  MenuIndex last_selected_index;

  //! @internal
  //! Timer that hides the transient scrollbar overlay shortly after scrolling stops. Carved from
  //! \ref padding (4-byte aligned here, like \ref touch_nav_node) so \c sizeof(MenuLayer) stays
  //! within the fixed applib-malloc budget.
  GraphicsTimer *scrollbar_hide_timer;

  //! @internal
  //! If true, there will be padding after the bottom item in the menu
  //! Defaults to 'true'
  bool pad_bottom : 1;

  //! If true, the MenuLayer will generally scroll the content so that the selected row is
  //! on the center of the screen.
  bool center_focused : 1;

  //! If true, the MenuLayer will not perform the selection cell clipping animation. This is
  //! independent of the scrolling animation.
  bool selection_animation_disabled : 1;

  //! If true, the MenuLayer will be able to wrap around the first element and the last element
  //! when scrolling.
  bool scroll_wrap_around : 1;

  //! If this is true alongside \ref scroll_wrap_around, the MenuLayer will be able to wrap around
  //! even when the 'up' or 'down' button is held down.
  bool scroll_force_wrap_on_repeat : 1;

  //! If True, a vibration will occur when wrapping around.
  bool scroll_vibe_on_wrap_around : 1;

  //! If True, a vibration will occur when cursor is getting blocked at the top or bottom
  bool scroll_vibe_on_blocked : 1;

  //! @internal
  //! True once a tap has committed a selection and started the double-tap window (see
  //! \ref last_selected_index). Explicit arm flag so the window is never mistaken as open right
  //! after boot, when pbl_uptime_ticks() is still small. Packs into the byte already reserved by
  //! the flags above, so it does not change \c sizeof(MenuLayer).
  bool double_tap_armed : 1;

  //! @internal
  //! True while an inertial coast (touch fling) drives the scroll offset: set when the coast
  //! animation is scheduled, cleared by its stopped handler. The 8 flag bits above fill their
  //! byte exactly, so this bit starts a new one, carved from \ref padding to keep
  //! \c sizeof(MenuLayer) unchanged.
  bool touch_fling_active : 1;

  //! @internal
  //! True when the current touch gesture began by catching (stopping) a coasting fling: the tap it
  //! may become is a stop, not a select, and is swallowed. Assigned (never OR-ed) on every
  //! Touchdown so it always reflects the current gesture. Packs into \ref touch_fling_active's
  //! byte.
  bool touch_tap_swallow : 1;

  //! @internal
  //! True when a tap on a not-selected row of a plain (non-center-focused) menu must only select
  //! it, keeping activation a deliberate second tap, instead of the default select-and-activate.
  //! For menus whose rows hold several items (the action menu's short-item columns), where the
  //! row-granular tap hit-test cannot tell which item the finger meant. See
  //! \ref menu_layer_set_tap_select_only. Packs into \ref touch_fling_active's byte.
  bool tap_select_only : 1;

  //! If true, the transient scrollbar overlay is never shown. See
  //! \ref menu_layer_set_scrollbar_hidden. Packs into \ref touch_fling_active's byte.
  bool scrollbar_hidden : 1;

  //! @internal
  //! True while the scrollbar overlay is drawn: set while a touch gesture (pan or inertial coast)
  //! scrolls the content, cleared when \ref scrollbar_hide_timer fires. Packs into
  //! \ref touch_fling_active's byte.
  bool scrollbar_visible : 1;

  //! @internal
  //! True while a touch overscroll stretches the selection background to the viewport edge.
  //! Derived purely from the (rubber-banded) scroll offset in the offset-changed handler. Packs
  //! into \ref touch_fling_active's byte.
  bool overscroll_stretched : 1;

  //! @internal
  //! True while a touch gesture (pan, coast, or the settle that follows) pins a center-focused
  //! menu's selection highlight to the viewport centre, so rows slide through the fixed box the
  //! way button steps look. Cleared lazily when the settling row lands in the box. Packs into
  //! \ref touch_fling_active's byte.
  bool touch_center_pin : 1;

  //! @internal
  //! If true, the normal colors are the system theme's background and foreground, refreshed on
  //! every redraw so the menu follows dark mode flips. Set by default for system UI, cleared by
  //! \ref menu_layer_set_normal_colors. Starts a new byte, carved from \ref padding.
  bool normal_colors_follow_theme : 1;

  //! @internal
  //! Same as \ref normal_colors_follow_theme for the highlight colors, cleared by
  //! \ref menu_layer_set_highlight_colors.
  bool highlight_colors_follow_theme : 1;

  //! @internal
  //! True while a pan or what follows it has the selection off its resting place, see
  //! \ref touch_follow_animation.
  bool touch_follow_active : 1;

  //! @internal
  //! True while the row a tap selected is still to be opened, once it has been drawn selected.
  bool touch_press_pending : 1;

  //! @internal
  //! Opens the row a tap selected, see \ref touch_press_pending. Carved from \ref padding.
  GraphicsTimer *touch_press_timer;

  //! @internal
  //! Takes the selection of a menu that is not center focused on to where a flick sends it, once
  //! the finger is up. Carved from \ref padding.
  Animation *touch_follow_animation;

  //! @internal
  //! Where the selection was in the content when the pan, or the coast, started, and where the
  //! coast takes it. Carved from \ref padding.
  int16_t touch_follow_y;
  int16_t touch_follow_to;

  //! Add some padding to keep track of the \ref MenuLayer size budget.
  //! As long as the size stays within this budget, apps of the original behaviour can use it.
  //! The actual size check is its APPLIB_TYPE_SIZE() declaration, not asserted here.
  uint8_t padding[2];
} MenuLayer;

//! Padding used below the last item in pixels
#define MENU_LAYER_BOTTOM_PADDING 20

//! Initializes a \ref MenuLayer with given frame
//! All previous contents are erased and the following default values are set:
//! * Clips: `true`
//! * Hidden: `false`
//! * Content size: `frame.size`
//! * Content offset: \ref GPointZero
//! * Callbacks: None (`NULL` for each one)
//! * Callback context: `NULL`
//! * After the relevant callbacks are called to populate the menu, the item at MenuIndex(0, 0)
//!   will be selected initially.
//! The layer is marked dirty automatically.
//! @param menu_layer The \ref MenuLayer to initialize
//! @param frame The frame with which to initialize the \ref MenuLayer
void menu_layer_init(MenuLayer *menu_layer, const GRect *frame);

//! @internal
//! menu_layer_init() for the original behaviour: black on white, inverted when highlighted.
void menu_layer_init_original(MenuLayer *menu_layer, const GRect *frame);

void menu_layer_deinit(MenuLayer *menu_layer);

//! Gets the "root" Layer of the \ref MenuLayer, which is the parent for the sub-
//! layers used for its implementation.
//! @param menu_layer Pointer to the MenuLayer for which to get the "root" Layer
//! @return The "root" Layer of the \ref MenuLayer.
//! @internal
//! @note The result is always equal to `(Layer *) menu_layer`.
Layer *menu_layer_get_layer(const MenuLayer *menu_layer);

//! Gets the ScrollLayer of the \ref MenuLayer, which is the layer responsible for
//! the scrolling of the \ref MenuLayer.
//! @param menu_layer Pointer to the \ref MenuLayer for which to get the ScrollLayer
//! @return The ScrollLayer of the \ref MenuLayer.
//! @internal
//! @note The result is always equal to `(ScrollLayer *) menu_layer`.
ScrollLayer *menu_layer_get_scroll_layer(const MenuLayer *menu_layer);

//! @internal
//! This function replaces \ref menu_layer_set_callbacks_by_value in order to change the callbacks
//! parameter to be passed by a pointer instead of being passed by value. Callers consume much less
//! code space when passing a pointer compared to passing structs by value.
//! @see menu_layer_set_callbacks_by_value
void menu_layer_set_callbacks(MenuLayer *menu_layer, void *callback_context,
                              const MenuLayerCallbacks *callbacks);

//! Sets the callbacks for the MenuLayer.
//! @param menu_layer Pointer to the \ref MenuLayer for which to set the callbacks
//! and callback context.
//! @param callback_context The new callback context. This is passed into each
//! of the callbacks and can be set to point to application provided data.
//! @param callbacks The new callbacks for the \ref MenuLayer. The storage for this
//! data structure must be long lived. Therefore, it cannot be stack-allocated.
//! @see MenuLayerCallbacks
void menu_layer_set_callbacks_by_value(MenuLayer *menu_layer, void *callback_context,
                                       MenuLayerCallbacks callbacks);

//! @internal
//! Uses the system theme's normal and highlight colors, resolved when drawing so the menu follows
//! dark mode flips. This is the default for system UI. Undone by \ref menu_layer_set_normal_colors
//! and \ref menu_layer_set_highlight_colors.
void menu_layer_set_colors_follow_theme(MenuLayer *menu_layer);

//! Controls whether the \ref MenuLayer shows a transient scrollbar overlay while touch scrolling
//! (default: shown). The scrollbar appears while a touch gesture (pan or inertial coast) scrolls
//! content taller than the frame, and hides again shortly after the movement stops. Button
//! scrolling never shows it. On rectangular displays it is a straight bar on the right edge; on
//! round displays it is an arc hugging the display edge. Only available on touch-capable builds.
//! @param menu_layer The menu layer for which to set the scrollbar visibility.
//! @param hidden true = never show the scrollbar, false (default) = show it while scrolling.
void menu_layer_set_scrollbar_hidden(MenuLayer *menu_layer, bool hidden);

//! @internal
//! On a plain (non-center-focused) menu a touch tap on a not-selected row selects it and activates
//! it in one gesture. Setting this makes such a tap only select, keeping activation a deliberate
//! second tap — for menus whose rows hold several items (the action menu's short-item columns),
//! where the row-granular tap hit-test cannot tell which item the finger meant.
//! @param menu_layer The menu layer for which to enable or disable the behavior.
//! @param tap_select_only true = a tap only selects, false (default) = a tap selects and activates.
void menu_layer_set_tap_select_only(MenuLayer *menu_layer, bool tap_select_only);

//! True, if the \ref MenuLayer can wrap around the first and last element.
//! @see \ref menu_layer_set_scroll_wrap_around
bool menu_layer_get_scroll_wrap_around(MenuLayer *menu_layer);

//! Controls if the \ref MenuLayer can wrap around from the first element to the last when going
//! up and from the last element to the first when going down.
//! Even enabled, wrap around will stay disabled when holding down the navigation buttons (up or
//! down). Defaults to false for every platform
//! @param menu_layer The menu layer for which to enable or disable the behavior.
//! @param scroll_wrap_around true = enable the wrap around, false = disable it.
//! @see \ref menu_layer_get_scroll_wrap_around
void menu_layer_set_scroll_wrap_around(MenuLayer *menu_layer, bool scroll_wrap_around);

//! Return a number depending on scroll vibe behavior :
//! - 0 : no vibe will occur
//! - 1 : vibe will occur on wrap around
//! - 2 : vibe will occur when stuck at the top or bottom of the menu
//! @see \ref menu_layer_set_scroll_vibe_on_wrap
//! @see \ref menu_layer_set_scroll_vibe_on_blocked
uint8_t menu_layer_get_scroll_vibe_behavior(MenuLayer *menu_layer);

//! Controls if the \ref MenuLayer wil generate a vibe when wrapping around.
//! Defaults to false for every platform
//! @param menu_layer The menu layer for which to enable or disable the behavior.
//! @param scroll_vibe_on_wrap true = enable the vibe on wrap around, false = disable it.
//! @see \ref menu_layer_get_scroll_vibe_behavior
//! @see \ref menu_layer_set_scroll_vibe_on_blocked
void menu_layer_set_scroll_vibe_on_wrap(MenuLayer *menu_layer, bool scroll_vibe_on_wrap);

//! Controls if the \ref MenuLayer wil generate a vibe when blocked at the top or bottom.
//! Defaults to false for every platform
//! @param menu_layer The menu layer for which to enable or disable the behavior.
//! @param scroll_vibe_on_blocked true = enable the vibe on cursor block, false = disable it.
//! @see \ref menu_layer_get_scroll_vibe_behavior
//! @see \ref menu_layer_set_scroll_vibe_on_wrap
void menu_layer_set_scroll_vibe_on_blocked(MenuLayer *menu_layer, bool scroll_vibe_on_blocked);

//!     @} // end addtogroup MenuLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
