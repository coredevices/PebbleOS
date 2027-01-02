/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/units.h>

#include <font_resource_keys.auto.h>
#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/preferred_content_size.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/clock.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/sports_layout.h>
#include <pebble/services/timeline/timeline_layout.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/ui.h>

static_assert(AttributeIdRankAway + 1 == AttributeIdRankHome,
              "Sports layout requires that all Home attributes are directly after Away");
static_assert(AttributeIdNameAway + 1 == AttributeIdNameHome,
              "Sports layout requires that all Home attributes are directly after Away");
static_assert(AttributeIdRecordAway + 1 == AttributeIdRecordHome,
              "Sports layout requires that all Home attributes are directly after Away");
static_assert(AttributeIdScoreAway + 1 == AttributeIdScoreHome,
              "Sports layout requires that all Home attributes are directly after Away");

//////////////////////////////////////////
//  Card Mode
//////////////////////////////////////////

//! Small is the same as Medium and ExtraLarge the same as Large until they are designed
#define SPORTS_SIZE_SWITCH(medium, large) \
  PREFERRED_CONTENT_SIZE_SWITCH(PreferredContentSizeDefault, (medium), (medium), (large), (large))

// Round centers the first page vertically
#define CARD_MARGIN_TOP    SPORTS_SIZE_SWITCH(3, PBL_IF_RECT_ELSE(10, 18))
#define CARD_MARGIN_BOTTOM PBL_IF_RECT_ELSE(7, 0)
#define CARD_LINE_DELTA    -2

// Round has more room for the first page, so it goes one content size up
#define CARD_TOP_CONTENT_SIZE                  \
  SPORTS_SIZE_SWITCH(LayoutContentSizeDefault, \
                     PBL_IF_RECT_ELSE(LayoutContentSize_Large, LayoutContentSize_ExtraLarge))

#define TEAM_MARGIN_TOP    SPORTS_SIZE_SWITCH(3, 0)
#define TEAM_MARGIN_BOTTOM SPORTS_SIZE_SWITCH(CARD_MARGIN_BOTTOM, 0)

static GTextNode *prv_create_team_node(const LayoutLayer *layout, int team_offset);

static void prv_get_until_time(const LayoutLayer *layout, char *buffer, int buffer_size,
                               time_t timestamp) {
  const int max_relative_hrs = 24;
  const time_t now = pbl_realtime();
  const time_t difference = timestamp - now;
  size_t starts_len = 0;
  if (difference <= PBL_SEC_PER_HOUR * max_relative_hrs &&
      time_util_get_midnight_of(now) == time_util_get_midnight_of(timestamp)) {
    const char *starts = pbl_i18n_get("STARTS ", layout); // Freed by `timeline_layout_deinit`
    starts_len = strlen(starts);
    strncpy(buffer, starts, buffer_size);
#if PBL_ROUND
    // Round's large header fits "STARTS" and the time until on separate lines
    if ((starts_len > 0) && (starts_len < (size_t)buffer_size) && (buffer[starts_len - 1] == ' ')) {
      buffer[starts_len - 1] = '\n';
    }
#endif
  }
  clock_get_until_time_capitalized(buffer + starts_len, buffer_size - starts_len, timestamp,
                                   max_relative_hrs);
}

static void prv_time_until_update(const LayoutLayer *layout_ref,
                                  const LayoutNodeTextDynamicConfig *config, char *buffer,
                                  bool render) {
  const TimelineLayout *layout = (TimelineLayout *)layout_ref;
  prv_get_until_time(layout_ref, buffer, config->buffer_size, layout->info->timestamp);
}

static GTextNode *prv_subtitle_constructor(const LayoutLayer *layout_ref,
                                           const LayoutNodeConstructorConfig *config) {
  const SportsLayout *layout = (const SportsLayout *)layout_ref;
  static const LayoutNodeTextDynamicConfig s_time_until_config = {
    .text.extent.node.type = LayoutNodeType_TextDynamic,
    .update = prv_time_until_update,
    .buffer_size = TIME_STRING_REQUIRED_LENGTH,
    .text.style = CARD_TOP_CONTENT_SIZE,
    .text.style_font = TextStyleFont_Header,
    .text.fixed_lines = PBL_IF_ROUND_ELSE(2, 1),
    .text.alignment = LayoutTextAlignment_Center,
    .text.extent.offset.y = PBL_IF_ROUND_ELSE(-10, 0),
    .text.extent.margin.h = SPORTS_SIZE_SWITCH(-1, PBL_IF_RECT_ELSE(10, -6)),
  };
  static const LayoutNodeTextAttributeConfig s_term_config = {
    .attr_id = AttributeIdSubtitle,
    .text.style = CARD_TOP_CONTENT_SIZE,
    .text.style_font = TextStyleFont_Header,
    .text.fixed_lines = 1,
    .text.alignment = LayoutTextAlignment_Center,
    .text.extent.margin.h = SPORTS_SIZE_SWITCH(1, PBL_IF_RECT_ELSE(14, 13)),
  };
  return layout_create_text_node_from_config(
      layout_ref, (layout->state == GameStatePreGame ? &s_time_until_config.text.extent.node
                                                     : &s_term_config.text.extent.node));
}

static void prv_game_line_node_callback(GContext *ctx, const GRect *box,
                                        const GTextNodeDrawConfig *config, bool render,
                                        GSize *size_out, void *user_data) {
  const SportsLayout *layout = user_data;
  const int16_t offset_top =
      (layout->state == GameStatePreGame) ? 11 : SPORTS_SIZE_SWITCH(9, PBL_IF_RECT_ELSE(7, 8));
  const int16_t offset_bottom = SPORTS_SIZE_SWITCH(PBL_IF_RECT_ELSE(-2, 0), 7);
  const int16_t min_y = box->origin.y + offset_top;
  const int16_t max_y = box->origin.y + box->size.h + offset_bottom;
  const int16_t offset_x = box->origin.x + box->size.w / 2;
  graphics_context_set_stroke_color(
      ctx, PBL_IF_BW_ELSE(system_theme_is_dark_mode() ? layout->timeline_layout.colors.primary_color
                                                      : GColorBlack,
                          GColorBlack));
  graphics_draw_line(ctx, GPoint(offset_x, min_y), GPoint(offset_x, max_y));
  *size_out = GSizeZero;
}

static GTextNode *prv_game_constructor(const LayoutLayer *layout_ref,
                                       const LayoutNodeConstructorConfig *config) {
  const SportsLayout *layout = (SportsLayout *)layout_ref;
  const int num_teams = 2;
  const int num_nodes = num_teams + 1; // two team nodes and one line node
  GTextNodeHorizontal *game_node = graphics_text_node_create_horizontal(num_nodes);
  graphics_text_node_container_add_child(
      &game_node->container,
      &graphics_text_node_create_custom(prv_game_line_node_callback, (void *)layout)->node);
  for (int i = 0; i < num_teams; i++) {
    GTextNode *team_node = prv_create_team_node(layout_ref, i);
    graphics_text_node_container_add_child(&game_node->container, team_node);
  }
  return &game_node->container.node;
}

static GTextNode *prv_broadcaster_header_constructor(const LayoutLayer *layout_ref,
                                                     const LayoutNodeConstructorConfig *config) {
  const char *broadcaster =
      attribute_get_string(layout_ref->attributes, AttributeIdBroadcaster, "");
  if (PBL_IS_EMPTY_STRING(broadcaster)) {
    return nullptr;
  }
  static const LayoutNodeTextBufferConfig s_broadcaster_header_config = {
    .text.extent.node.type = LayoutNodeType_TextBuffer,
    .str = pbl_i18n_noop("Broadcaster"),
    .use_i18n = true,
    .text.style = LayoutContentSize_Auto,
    .text.style_font = TextStyleFont_ParagraphHeader,
    .text.line_spacing_delta = CARD_LINE_DELTA,
    .text.extent.margin.h = SPORTS_SIZE_SWITCH(0, 4),
  };
  return layout_create_text_node_from_config(layout_ref,
                                             &s_broadcaster_header_config.text.extent.node);
}

static GTextNode *prv_card_view_constructor(TimelineLayout *timeline_layout) {
  SportsLayout *layout = (SportsLayout *)timeline_layout;
  AttributeList *attributes = layout->timeline_layout.layout_layer.attributes;
  layout->state = attribute_get_uint8(attributes, AttributeIdSportsGameState, GameStatePreGame);

  static const LayoutNodeConstructorConfig s_subtitle_config = {
    .extent.node.type = LayoutNodeType_Constructor,
    .constructor = prv_subtitle_constructor,
  };
  static const LayoutNodeConstructorConfig s_game_config = {
    .extent.node.type = LayoutNodeType_Constructor,
    .constructor = prv_game_constructor,
  };
  static const LayoutNodeExtentConfig s_icon_config = {
    .node.type = LayoutNodeType_TimelineIcon,
    .offset.y = SPORTS_SIZE_SWITCH(PBL_IF_RECT_ELSE(5, 11), 22), // icon offset y
    .margin.h = SPORTS_SIZE_SWITCH(PBL_IF_RECT_ELSE(5, 11), 22), // icon margin height
  };
  static const LayoutNodeConfig s_page_break_config = {
    .type = LayoutNodeType_TimelinePageBreak,
  };
  static const LayoutNodeTextAttributeConfig s_body_config = {
    .attr_id = AttributeIdBody,
    .text.style = LayoutContentSize_Auto,
    .text.style_font = TextStyleFont_Body,
    .text.line_spacing_delta = CARD_LINE_DELTA,
    .text.extent.margin.h = SPORTS_SIZE_SWITCH(14, 22), // body margin height
  };
  static const LayoutNodeConstructorConfig s_broadcaster_header_config = {
    .extent.node.type = LayoutNodeType_Constructor,
    .constructor = prv_broadcaster_header_constructor,
  };
  static const LayoutNodeTextAttributeConfig s_broadcaster_config = {
    .attr_id = AttributeIdBroadcaster,
    .text.style = LayoutContentSize_Auto,
    .text.style_font = TextStyleFont_Body,
    .text.line_spacing_delta = CARD_LINE_DELTA,
    .text.extent.margin.h = SPORTS_SIZE_SWITCH(8, 17), // broadcaster margin height
  };
  static const LayoutNodeConfig *const s_vertical_config_nodes[] = {
    &s_subtitle_config.extent.node,
    &s_game_config.extent.node,
    &s_icon_config.node,
    &s_page_break_config,
    &s_body_config.text.extent.node,
    &s_broadcaster_header_config.extent.node,
    &s_broadcaster_config.text.extent.node,
  };
  static const LayoutNodeVerticalConfig s_vertical_config = {
    .container.extent.node.type = LayoutNodeType_Vertical,
    .container.num_nodes = PBL_ARRAY_SIZE(s_vertical_config_nodes),
    .container.nodes = (LayoutNodeConfig **)&s_vertical_config_nodes,
    .container.extent.offset.y = CARD_MARGIN_TOP,
    .container.extent.margin.h = CARD_MARGIN_TOP + CARD_MARGIN_BOTTOM,
  };

  return timeline_layout_create_card_view_from_config(timeline_layout,
                                                      &s_vertical_config.container.extent.node);
}

static GTextNode *prv_create_team_node(const LayoutLayer *layout_ref, int team_offset) {
  const SportsLayout *layout = (const SportsLayout *)layout_ref;
  AttributeList *attributes = layout->timeline_layout.layout_layer.attributes;

  const bool is_pregame = (layout->state == GameStatePreGame);
  const bool has_record =
      (attribute_find(attributes, AttributeIdRecordAway + team_offset) != nullptr);

  const AttributeId large_attr = !is_pregame ? AttributeIdScoreAway : AttributeIdNameAway;
  const AttributeId small_attr = !is_pregame  ? AttributeIdNameAway
                                 : has_record ? AttributeIdRecordAway
                                              : AttributeIdRankAway;
  const char *large_font =
      is_pregame ? SPORTS_SIZE_SWITCH(FONT_KEY_GOTHIC_28_BOLD, FONT_KEY_GOTHIC_36_BOLD)
                 : SPORTS_SIZE_SWITCH(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM,
                                      PBL_IF_RECT_ELSE(FONT_KEY_LECO_32_BOLD_NUMBERS,
                                                       FONT_KEY_LECO_36_BOLD_NUMBERS));
  const char *small_font = SPORTS_SIZE_SWITCH(
      FONT_KEY_GOTHIC_18_BOLD, PBL_IF_RECT_ELSE(FONT_KEY_GOTHIC_24_BOLD, FONT_KEY_GOTHIC_28_BOLD));

  const LayoutNodeTextAttributeConfig large_config = {
    .attr_id = large_attr + team_offset,
    .text.font_key = large_font,
#if PBL_COLOR
    .text.color = LayoutColor_Secondary,
#endif
    .text.fixed_lines = 1, // large fixed lines
    .text.alignment = LayoutTextAlignment_Center,
    .text.extent.margin.h = -2, // large margin height
  };
  const LayoutNodeTextAttributeConfig small_config = {
    .attr_id = small_attr + team_offset,
    .text.font_key = small_font,
#if PBL_COLOR
    .text.color = LayoutColor_Secondary,
#endif
    .text.fixed_lines = 1, // small fixed lines
    .text.alignment = LayoutTextAlignment_Center,
  };
  const LayoutNodeConfig *const vertical_config_nodes[] = {
    &large_config.text.extent.node,
    &small_config.text.extent.node,
  };
  const LayoutNodeVerticalConfig vertical_config = {
    .container.extent.node.type = LayoutNodeType_Vertical,
    .container.num_nodes = PBL_ARRAY_SIZE(vertical_config_nodes),
    .container.nodes = (LayoutNodeConfig **)&vertical_config_nodes,
    .container.extent.offset.y = TEAM_MARGIN_TOP,
    .container.extent.margin.h = TEAM_MARGIN_TOP + TEAM_MARGIN_BOTTOM,
  };

  GTextNodeVertical *vertical_node = (GTextNodeVertical *)layout_create_text_node_from_config(
      layout_ref, &vertical_config.container.extent.node);
  const GRect *bounds = &((Layer *)layout)->bounds;
  const int16_t midwidth = bounds->size.w / 2 - TIMELINE_CARD_MARGIN;
  vertical_node->container.size.w = midwidth;
  return &vertical_node->container.node;
}

//////////////////////////////////////////
// LayoutLayer API
//////////////////////////////////////////

bool sports_layout_verify(bool existing_attributes[]) {
  return existing_attributes[AttributeIdTitle];
}

LayoutLayer *sports_layout_create(const LayoutLayerConfig *config) {
  SportsLayout *layout = applib_zalloc(sizeof(SportsLayout));

  static const TimelineLayoutImpl s_timeline_layout_impl = {
    .attributes = {AttributeIdTitle, AttributeIdSubtitle},
    .default_colors =
        {{.argb = GColorBlackARGB8},
         {.argb = GColorWhiteARGB8},
         {.argb = GColorVividCeruleanARGB8}},
    .default_icon = TIMELINE_RESOURCE_TIMELINE_SPORTS,
    .card_icon_align = GAlignCenter,
    .card_icon_size = TimelineResourceSizeSmall,
    .card_view_constructor = prv_card_view_constructor,
  };

  timeline_layout_init((TimelineLayout *)layout, config, &s_timeline_layout_impl);

  return (LayoutLayer *)layout;
}
