/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "style.h"

#include <pbl/util/size.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/gdraw_command_image.h>
#include <pebble/graphics/animation/gdraw_command_transforms.h>
#include <pebble/graphics/draw/gdraw_command_list.h>
#include <pebble/graphics/draw/gpath.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/text/text.h>
#include <pebble/ui/action_button.h>
#include <pebble/ui/kino/reel_pdci.h>
#include <resource/resource_ids.auto.h>

typedef struct WorkoutStyle {
  GColor color;
  GColor action_bar_color;
  uint32_t icon;
} WorkoutStyle;

static const WorkoutStyle s_styles[ActivitySessionTypeCount] = {
  [ActivitySessionType_Walk] = {GColorPictonBlue, GColorCobaltBlue, RESOURCE_ID_WORKOUT_APP_WALK},
  [ActivitySessionType_Run] = {GColorChromeYellow, GColorOrange, RESOURCE_ID_WORKOUT_APP_RUN},
  [ActivitySessionType_Open] =
      {GColorScreaminGreen, GColorIslamicGreen, RESOURCE_ID_WORKOUT_APP_WORKOUT},
  [ActivitySessionType_Cycling] =
      {GColorSunsetOrange, GColorWindsorTan, RESOURCE_ID_WORKOUT_APP_CYCLING},
  [ActivitySessionType_Strength] =
      {GColorLavenderIndigo, GColorIndigo, RESOURCE_ID_WORKOUT_APP_STRENGTH},
  [ActivitySessionType_Swimming] =
      {GColorCyan, GColorTiffanyBlue, RESOURCE_ID_WORKOUT_APP_SWIMMING},
  [ActivitySessionType_Skiing] = {GColorCeleste, GColorCadetBlue, RESOURCE_ID_WORKOUT_APP_SKIING},
  [ActivitySessionType_Pickleball] =
      {GColorYellow, GColorArmyGreen, RESOURCE_ID_WORKOUT_APP_PICKLEBALL},
  [ActivitySessionType_Tennis] =
      {GColorSpringBud, GColorKellyGreen, RESOURCE_ID_WORKOUT_APP_TENNIS},
  [ActivitySessionType_Boxing] =
      {GColorRed, GColorDarkCandyAppleRed, RESOURCE_ID_WORKOUT_APP_BOXING},
  [ActivitySessionType_Rowing] = {
    GColorBabyBlueEyes, GColorLiberty, RESOURCE_ID_WORKOUT_APP_ROWING
  },
};

GColor workout_activity_color(ActivitySessionType type) {
  return PBL_IF_COLOR_ELSE(s_styles[type].color, GColorWhite);
}

GColor workout_action_bar_color(ActivitySessionType type) {
  return PBL_IF_COLOR_ELSE(s_styles[type].action_bar_color, GColorBlack);
}

static bool prv_tint_icon_command(GDrawCommand *command, uint32_t index, void *context) {
  gdraw_command_replace_color(command, GColorWhite, GColorClear);
  gdraw_command_replace_color(command, GColorBlack, *(GColor *)context);
  return true;
}

KinoReel *workout_create_activity_icon(ActivitySessionType type) {
  GDrawCommandImage *resource = gdraw_command_image_create_with_resource(s_styles[type].icon);
  // system resources may be memory-mapped read-only, tint a copy
  GDrawCommandImage *image = gdraw_command_image_clone(resource);
  gdraw_command_image_destroy(resource);
  if (!image) {
    return nullptr;
  }

  GColor color = workout_activity_color(type);
  gdraw_command_list_iterate(gdraw_command_image_get_command_list(image), prv_tint_icon_command,
                             &color);

  KinoReel *icon = kino_reel_pdci_create(image, true);
  if (!icon) {
    gdraw_command_image_destroy(image);
  }
  return icon;
}

void workout_fill_heart(GContext *ctx, GRect box, GColor color) {
  static const GPoint shape[] = {
    {0, 16}, {0, 8}, {8, 0}, {14, 6}, {15, 6}, {21, 0}, {29, 8}, {29, 16}, {15, 30}, {14, 30},
  };
  GPoint points[PBL_ARRAY_SIZE(shape)];
  for (size_t i = 0; i < PBL_ARRAY_SIZE(shape); i++) {
    points[i] = GPoint(box.origin.x + shape[i].x * (box.size.w - 1) / 29,
                       box.origin.y + shape[i].y * (box.size.h - 1) / 30);
  }
  GPath path = {.num_points = PBL_ARRAY_SIZE(points), .points = points};
  graphics_context_set_fill_color(ctx, color);
  graphics_context_set_antialiased(ctx, true);
  gpath_draw_filled(ctx, &path);
}

void workout_draw_select_indicator(GContext *ctx, Layer *layer) {
  action_button_draw(ctx, layer, GColorWhite);
}

void workout_draw_picker_heading(GContext *ctx, int w, int y, const char *text) {
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(0, y, w, WORKOUT_PICKER_HEADER_H), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, nullptr);
  const int side = PBL_IF_ROUND_ELSE(24, 0);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, &GRect(side, y + WORKOUT_PICKER_HEADER_H - 1, w - 2 * side, 2));
}

void workout_draw_picker_name(GContext *ctx, int w, int y, const char *name) {
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, name, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                     GRect(0, y + 1, w, 34), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, nullptr);
}
