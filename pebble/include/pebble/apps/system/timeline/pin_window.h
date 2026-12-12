/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/event_service_client.h>
#include <pebble/applib/ui/ui.h>
#include <pebble/observers/observers.h>
#include <pebble/popups/timeline/timeline_item_layer.h>

typedef struct TimelinePinWindow TimelinePinWindow;

struct TimelinePinWindow {
  Window window;
  Layer layer; //!< Used to perform a bounds animation of the window
  Layer action_button_layer;
  StatusBarLayer status_layer;
  TimelineItemLayer item_detail_layer;
  TimelineLayoutInfo info;
  Animation *pop_animation;
  struct observer blob_db_observer; //!< Used for pin events when in modal window
};

void timeline_pin_window_set_item(TimelinePinWindow *pin_window, TimelineItem *item,
                                  time_t current_day);

//! Pop the timeline pin window
void timeline_pin_window_pop(TimelinePinWindow *pin_window);

void timeline_pin_window_init(TimelinePinWindow *pin_window, TimelineItem *item,
                              time_t current_day);

void timeline_pin_window_push_modal(TimelineItem *item);
