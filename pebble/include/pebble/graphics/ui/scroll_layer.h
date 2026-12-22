/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/scroll_layer.h>
#include <pebble/graphics/animation/property_animation.h>
#include <pebble/graphics/ui/click.h>
#include <pebble/graphics/ui/content_indicator.h>
#include <pebble/graphics/ui/layer.h>

//! @file scroll_layer.h
//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup ScrollLayer
//! \brief Layer that scrolls its contents, animated.
//!
//! ![](scroll_layer.png)
//! <h3>Key Points</h3>
//! * Facilitates vertical scrolling of a layer sub-hierarchy zero or more
//! arbitrary layers. The example image shows a scroll layer containing one
//! large TextLayer.
//! * Shadows to indicate that there is more content are automatically drawn
//! on top of the content. When the end of the scroll layer is reached, the
//! shadow will automatically be retracted.
//! * Scrolling from one offset to another is animated implicitly by default.
//! * The scroll layer contains a "content" sub-layer, which is the layer that
//! is actually moved up an down. Any layer that is a child of this "content"
//! sub-layer, will be moved as well. Effectively, an entire layout of layers
//! can be scrolled this way. Use the convenience function
//! \ref scroll_layer_add_child() to add child layers to the "content" sub-layer.
//! * The scroll layer needs to be informed of the total size of the contents,
//! in order to calculate from and to what point it should be able to scroll.
//! Use \ref scroll_layer_set_content_size() to set the size of the contents.
//! * The button behavior is set up, using the convenience function
//! \ref scroll_layer_set_click_config_onto_window(). This will associate the
//! UP and DOWN buttons with scrolling up and down.
//! * The SELECT button can be configured by installing a click configuration
//! provider using \ref scroll_layer_set_callbacks().
//! * To scroll programmatically to a certain offset, use
//! \ref scroll_layer_set_content_offset().
//! * It is possible to get called back for each scrolling increment, by
//! installing the `.content_offset_changed_handler` callback using
//! \ref scroll_layer_set_callbacks().
//! * Only vertical scrolling is supported at the moment.
//!     @{

struct Window;
struct ScrollLayer;

//! Data structure of a scroll layer.
//! @note a `ScrollLayer *` can safely be casted to a `Layer *` and can thus be
//! used with all other functions that take a `Layer *` as an argument.
//! <br/>For example, the following is legal:
//! \code{.c}
//! ScrollLayer scroll_layer;
//! ...
//! layer_set_hidden((Layer *)&scroll_layer, true);
//! \endcode
//! @note However, there are a few caveats:
//! * To add content layers, you must use \ref scroll_layer_add_child().
//! * To change the frame of a scroll layer, use \ref scroll_layer_set_frame().
//! * Do not try to change to bounds of a scroll layer.
typedef struct ScrollLayer {
  //! @internal
  //! Empty container layer that is parent to the content & shadow sublayers.
  Layer layer;

  //! @internal
  //! The layer that is actually scrolled. Use scroll_layer_add_child() to add
  //! your content.
  Layer content_sublayer;

  union {
    //! @internal
    //! Layer that draws "more content" shadows when appropriate.
    Layer shadow_sublayer; // deprecated
    //! @internal
    //! Paging data aligned with shadow_sublayer struct to save bytes
    //! Do not change the position or size of these items
    struct ScrollPaging {
      uint8_t padding[16]; // padding to align paging data with shadow_sublayer
      union {
        uint8_t flags;
        struct {
          // Do not move these bit-fields!
          bool paging_disabled : 1; // mutually exclusive of shadow clips
          bool shadow_hidden : 1;   // shadow_hidden in same position as layer hidden
        };
      };
    } paging;
  };

  //! @internal
  //! Scrolling animation state. Configured automatically.
  PropertyAnimation *animation;

  //! @internal
  //! Application supplied callbacks.
  //! Use \ref scroll_layer_set_callbacks() to assign the callbacks.
  ScrollLayerCallbacks callbacks;

  //! @internal
  //! Application supplied callback context.
  //! Use \ref scroll_layer_set_context() to assign the callback context.
  void *context;

  //! @internal
  //! Intrusive Tier-1 touch-navigation registry node (layout-compatible with
  //! \ref TouchNavWidgetNode: four pointers — \c next, \c layer, \c ops, \c widget). Embedding it
  //! here lets a bare ScrollLayer be registered as a Tier-1 touch widget so a finger pan scrolls
  //! its content 1:1. Declared unconditionally (not under \c CONFIG_TOUCH) so the struct layout —
  //! and therefore \c sizeof(ScrollLayer) — is identical on every board and the applib-malloc
  //! budget is board-independent. It sits at the pointer-aligned tail, introducing no alignment
  //! padding of its own. A build-time assert in scroll_layer.c keeps this node's layout in sync
  //! with
  //! \ref TouchNavWidgetNode; the applib_malloc size check pins the (grown) \c sizeof(ScrollLayer).
  struct {
    void *next;
    void *layer;
    void *ops;
    void *widget;
  } touch_nav_node;
} ScrollLayer;

#ifndef __clang__
static_assert(offsetof(struct ScrollPaging, flags) == offsetof(Layer, flags),
              "ScrollPaging struct alignment with shadow_sublayer broken");
#endif

//! @internal
//! Initializes the given scroller, sets its frame and bounds and resets it
//! to the defaults:
//! * Clips: `true`
//! * Hidden: `false`
//! * Content size: `frame.size`
//! * Content offset: \ref GPointZero
//! * Callbacks: None (`NULL` for each one)
//! * Callback context: `NULL`
//! The layer is marked dirty automatically.
//! @param scroll_layer The ScrollLayer to initialize
//! @param frame The frame with which to initialize the ScrollLayer
void scroll_layer_init(ScrollLayer *scroll_layer, const GRect *frame);

void scroll_layer_deinit(ScrollLayer *scroll_layer);

//! Gets the "root" Layer of the scroll layer, which is the parent for the sub-
//! layers used for its implementation.
//! @param scroll_layer Pointer to the ScrollLayer for which to get the "root" Layer
//! @return The "root" Layer of the scroll layer.
//! @internal
//! @note The result is always equal to `(Layer *) scroll_layer`.
Layer *scroll_layer_get_layer(const ScrollLayer *scroll_layer);

//! @internal
void scroll_layer_scroll(ScrollLayer *scroll_layer, ScrollDirection direction, bool animated);

//! @internal
//! Updates the ContentIndicator for a ScrollLayer.
//! @param scroll_layer The ScrollLayer for which to update the ContentIndicator
void scroll_layer_update_content_indicator(ScrollLayer *scroll_layer);

//! @internal
//! Controls if the ScrollLayer respects its content_size when scrolling (default: true).
//! If set to false, any value for content_offset will be accepted.
//! @see \ref scroll_layer_get_clips_content_offset
//! @see \ref scroll_layer_set_content_offset
void scroll_layer_set_clips_content_offset(ScrollLayer *scroll_layer, bool clips);

//! @internal
//! True, if the ScrollLayer respects the content_size when scrolling; otherwise, false.
//! @see \ref scroll_layer_get_clips_content_offset
bool scroll_layer_get_clips_content_offset(ScrollLayer *scroll_layer);

//! @internal
//! True, if the passed layer is a scroll_layer; false otherwise.
bool scroll_layer_is_instance(const Layer *layer);

//!     @} // end addtogroup ScrollLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
