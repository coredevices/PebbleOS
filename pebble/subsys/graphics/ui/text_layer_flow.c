/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "text_layer_flow.h"

#include <pebble/graphics/ui/scroll_layer.h>

static bool prv_is_container_layer(const Layer *layer) {
  return scroll_layer_is_instance(layer);
}

static Layer *text_layer_find_first_paging_container(const TextLayer *text_layer) {
  Layer *layer = text_layer->layer.parent;
  while (layer) {
    if (prv_is_container_layer(layer)) {
      return layer;
    }
    layer = layer->parent;
  }
  return nullptr;
}

bool text_layer_calc_text_flow_paging_values(const TextLayer *text_layer,
                                             GPoint *content_origin_on_screen,
                                             GRect *page_rect_on_screen) {
  if (text_layer == nullptr || text_layer->layer.window == nullptr ||
      text_layer->layer.parent == nullptr) {
    return false;
  }

  if (content_origin_on_screen) {
    *content_origin_on_screen = layer_convert_point_to_screen(&text_layer->layer, GPointZero);
  }

  if (page_rect_on_screen) {
    const Layer *container =
        text_layer_find_first_paging_container(text_layer) ?: &text_layer->layer;
    layer_get_global_frame(container, page_rect_on_screen);
    if (container == &text_layer->layer) {
      page_rect_on_screen->size.h = TEXT_LAYER_FLOW_DEFAULT_PAGING_HEIGHT;
    }
  }

  return true;
}
