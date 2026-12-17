/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/buffer.h>

#include <pebble/graphics/timer.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/scroll_layer.h>

typedef struct {
  ContentIndicatorDirection direction : 2;
  bool content_available : 1;
  //! The arrow is drawn over the background of the layer's window, resolved when drawing so it
  //! follows dark mode flips
  bool background_follows_window : 1;
  //! The arrow uses the theme's foreground, resolved when drawing
  bool foreground_follows_theme : 1;
  GraphicsTimer *timeout_timer;
  ContentIndicatorConfig config;
  LayerUpdateProc original_update_proc;
} ContentIndicatorDirectionData;

struct ContentIndicator {
  ContentIndicatorDirectionData direction_data[NumContentIndicatorDirections];
  //! Needed to find the ContentIndicator belonging to a ScrollLayer
  //! @see \ref content_indicator_get_or_create_for_scroll_layer()
  ScrollLayer *scroll_layer;
};

//! TODO: There are no videos from design yet for this timeout, so it was arbitrarily chosen.
#define CONTENT_INDICATOR_TIMEOUT_MS 1200

//! The maximum number of ContentIndicator pointers that a ContentIndicatorsBuffer should hold.
//! This affects two separate buffers: one for kernel (i.e. all modals together) and one for the
//! currently running app. If an attempt is made to exceed this size by initializing an additional
//! ContentIndicator, then \ref content_indicator_init() will trigger an assertion. If an attempt
//! is made to exceed this size by creating an additional ContentIndicator, then
//! \ref content_indicator_create() will return `NULL`.
#define CONTENT_INDICATOR_BUFFER_SIZE 4

//! The maximum size (in Bytes) of the buffer of ContentIndicators.
#define CONTENT_INDICATOR_BUFFER_SIZE_BYTES \
  (CONTENT_INDICATOR_BUFFER_SIZE * sizeof(ContentIndicator *))

//! This union allows us to statically allocate the storage for a buffer of content indicators.
typedef union {
  struct pbl_buffer buffer;
  uint8_t buffer_storage[sizeof(struct pbl_buffer) + CONTENT_INDICATOR_BUFFER_SIZE_BYTES];
} ContentIndicatorsBuffer;

//! @internal
//! Retrieves the ContentIndicator for the given ScrollLayer.
//! @param scroll_layer The ScrollLayer for which to retrieve the ContentIndicator.
//! @return A pointer to the ContentIndicator.
//! `NULL` if the ContentIndicator could not be found.
ContentIndicator *content_indicator_get_for_scroll_layer(ScrollLayer *scroll_layer);

//! @internal
//! Retrieves the ContentIndicator for the given ScrollLayer, or creates one if none exists.
//! @param scroll_layer The ScrollLayer for which to retrieve the ContentIndicator.
//! @return A pointer to the ContentIndicator.
//! `NULL` if the ContentIndicator could not be found and could not be created.
ContentIndicator *content_indicator_get_or_create_for_scroll_layer(ScrollLayer *scroll_layer);

//! @internal
//! Destroys a ContentIndicator for the given ScrollLayer.
//! @param scroll_layer The ScrollLayer for which to destroy a ContentIndicator.
void content_indicator_destroy_for_scroll_layer(ScrollLayer *scroll_layer);

//! @internal
//! Initializes the given ContentIndicatorsBuffer.
//! @param content_indicators_buffer A pointer to the ContentIndicatorsBuffer to initialize.
void content_indicator_init_buffer(ContentIndicatorsBuffer *content_indicators_buffer);

//! The content indicators of the calling process, which the application keeps.
ContentIndicatorsBuffer *content_indicator_get_current_buffer(void);
