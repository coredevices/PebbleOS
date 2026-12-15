/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/testing.h>

#include <pebble/applib/graphics/context.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/animation_service.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/ui/system_ui.h>

static GTextContext s_graphics_context;

PBL_T_STATIC ContentIndicatorsBuffer s_content_indicators_buffer;

static TimelineItemActionSource s_current_timeline_item_action_source;

void system_ui_init(void) {
  graphics_text_context_init(&s_graphics_context, compositor_get_framebuffer(),
                             GContextInitializationMode_System);
  animation_private_state_init(system_applib_get_animation_state(),
                               PebbleTask_Main * ANIMATION_HANDLES_PER_TASK);
  content_indicator_init_buffer(&s_content_indicators_buffer);
  s_current_timeline_item_action_source = TimelineItemActionSourceModalNotification;
}

GContext *system_ui_get_graphics_context(void) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  return &s_graphics_context.gcontext;
}

GContext *graphics_context_get_current_context(void) {
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_state_get_graphics_context();
  } else {
    return system_ui_get_graphics_context();
  }
}

ContentIndicatorsBuffer *system_ui_get_content_indicators_buffer(void) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  return &s_content_indicators_buffer;
}

ContentIndicatorsBuffer *content_indicator_get_current_buffer(void) {
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_state_get_content_indicators_buffer();
  } else {
    return system_ui_get_content_indicators_buffer();
  }
}

TimelineItemActionSource system_ui_get_current_timeline_item_action_source(void) {
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_state_get_current_timeline_item_action_source();
  } else {
    return s_current_timeline_item_action_source;
  }
}

void system_ui_set_current_timeline_item_action_source(TimelineItemActionSource current_source) {
  if (pebble_task_get_current() == PebbleTask_App) {
    app_state_set_current_timeline_item_action_source(current_source);
  } else {
    s_current_timeline_item_action_source = current_source;
  }
}
