/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/services/timeline/timeline_actions.h>

void system_ui_init(void);

GContext *system_ui_get_graphics_context(void);

GContext *graphics_context_get_current_context(void);

ContentIndicatorsBuffer *system_ui_get_content_indicators_buffer(void);

ContentIndicatorsBuffer *content_indicator_get_current_buffer(void);

TimelineItemActionSource system_ui_get_current_timeline_item_action_source(void);
void system_ui_set_current_timeline_item_action_source(TimelineItemActionSource current_source);
