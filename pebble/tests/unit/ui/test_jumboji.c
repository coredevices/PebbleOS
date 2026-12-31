/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/util/size.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>
#include <pebble/services/timeline/notification_jumboji_table.h>
#include <pebble/services/timeline/notification_layout.h>

// Stubs
/////////////////////
#include <pebble/shell/system_theme.h>

// Not in stubs_graphics.h: test_bitmap_layer.c defines its own.
void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *src_bitmap, const GRect *rect) {
}

int16_t fonts_get_font_cap_offset(GFont font) {
  return 0;
}

void grect_clip(GRect *rect_to_clip, const GRect *rect_clipper) {
}

// Statics
////////////////////////////////////
static const EmojiEntry s_emoji_table[] = JUMBOJI_TABLE(EMOJI_ENTRY);

// Tests
//////////////////////

PBL_TEST(jumboji, jumboji_table) {
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(s_emoji_table); i++) {
    const EmojiEntry *emoji = &s_emoji_table[i];
    const Codepoint codepoint = pbl_utf8_peek_codepoint((uint8_t *)emoji->string, nullptr);
    if (emoji->codepoint != codepoint) {
      printf("  ENTRY(\"%s\", 0x%05x, %s)\n", emoji->string, (unsigned int)codepoint,
             emoji->resource_name);
    }
    pbl_test_check(emoji->codepoint == codepoint);
  }
}

ResourceId prv_get_emoji_icon_by_string(const EmojiEntry *table, const char *str);

PBL_TEST(jumboji, jumboji_detection) {
  // NULL is not an emoji
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, nullptr) == INVALID_RESOURCE);

  // Empty string is not an emoji
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "") == INVALID_RESOURCE);

  // Single emoji is detected
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "😀") ==
                 RESOURCE_ID_EMOJI_BIG_OPEN_SMILE_LARGE);

  // Leading whitespace is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, " 😀") ==
                 RESOURCE_ID_EMOJI_BIG_OPEN_SMILE_LARGE);

  // Trailing whitespace is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "😀 ") ==
                 RESOURCE_ID_EMOJI_BIG_OPEN_SMILE_LARGE);

  // Leading and trailing whitespace is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, " 😀 ") ==
                 RESOURCE_ID_EMOJI_BIG_OPEN_SMILE_LARGE);

  // Double emoji is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "😀😂") == INVALID_RESOURCE);

  // LTR indicator is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "\u200E😂") ==
                 RESOURCE_ID_EMOJI_LAUGHING_WITH_TEARS_LARGE);

  // Zero-width-no-break at the end is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "😂\uFEFF") ==
                 RESOURCE_ID_EMOJI_LAUGHING_WITH_TEARS_LARGE);

  // Skin tone modifier is ignored
  pbl_test_check(prv_get_emoji_icon_by_string(s_emoji_table, "👍\xf0\x9f\x8f\xbe") ==
                 RESOURCE_ID_EMOJI_THUMBS_UP_LARGE);
}

PBL_TEST(jumboji, archive_pill_action) {
  Attribute chat[] = {{.id = AttributeIdTitle, .cstring = "Archive"}, {.id = AttributeIdChatId}};
  Attribute read[] = {{.id = AttributeIdTitle, .cstring = "Mark as read"}};
  TimelineItemAction actions[] = {
    {.id = 0, .type = TimelineItemActionTypeDismiss},
    {.id = 1,
     .type = TimelineItemActionTypeGeneric,
     .attr_list = {.num_attributes = 2, .attributes = chat}},
    {.id = 2,
     .type = TimelineItemActionTypeGeneric,
     .attr_list = {.num_attributes = 1, .attributes = read}},
  };
  TimelineItem item = {.action_group = {.num_actions = 3, .actions = actions}};
  // The action that names its chat archives; the labelled pill is for the next one
  pbl_test_assert(notification_layout_archive_action(&item) == &actions[1]);
  pbl_test_assert(notification_layout_pill_action(&item, true /* is_modal */) == &actions[2]);
  // Without it "Archive" is any other action
  actions[1].attr_list.num_attributes = 1;
  pbl_test_assert(notification_layout_archive_action(&item) == nullptr);
  pbl_test_assert(notification_layout_pill_action(&item, true /* is_modal */) == &actions[1]);
}
