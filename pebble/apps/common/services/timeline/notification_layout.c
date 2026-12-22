/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/testing.h>
#include <pbl/util/utf8_string.h>

#include <pebble/applib/app_timer.h>
#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/clock.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/notifications/notification_image.h>
#include <pebble/services/timeline/notification_jumboji_table.h>
#include <pebble/services/timeline/notification_layout.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/system_ui.h>
#include <resource/resource_ids.auto.h>
#include <resource/timeline_resource_ids.auto.h>

// NOTIFICATION
// Title -> Sender/App
// Subtitle -> Subject (Emails)
// Body -> Body
// Footer -> Friendly Timestamp

// REMINDER
// Title -> Friendly Timestamp
// Subtitle -> NA
// Body -> Title
// Footer -> Location

#define LAYOUT_MAX_HEIGHT 2500
#define CARD_MARGIN       PBL_IF_ROUND_ELSE(12, 10)
//! Inset of the card text from the round display edge
#define CARD_TEXT_FLOW_INSET 8
// All paddings relate to padding above the object unless othersize noted
#define CARD_BOTTOM_PADDING         18
#define BOTTOM_BANNER_CIRCLE_RADIUS 8

static void prv_card_render(NotificationLayout *layout, GContext *ctx, bool render);
static const LayoutColors *prv_layout_get_colors(const LayoutLayer *layout);

static time_t prv_get_parent_timestamp(TimelineItem *reminder) {
  TimelineItem pin;
  if (pin_db_get(&reminder->header.parent_id, &pin) != 0) {
    return reminder->header.timestamp;
  }
  timeline_item_free_allocated_buffer(&pin);
  return pin.header.timestamp;
}

//////////////////////////////////////////
//  Card Mode
//////////////////////////////////////////

// Notification fonts on displays with the banner title; others keep the system theme fonts.
#define BANNER_FONT(key) NOTIFICATION_IF_BANNER_TITLE_ELSE(FONT_KEY_##key, nullptr)
// Picks the first value on displays with the banner title, the original one otherwise.
#define BT(banner, orig) NOTIFICATION_IF_BANNER_TITLE_ELSE(banner, orig)

static const NotificationStyle s_notification_styles[NumPreferredContentSizes] = {
  [PreferredContentSizeSmall] =
      {
        .banner_font_key = BANNER_FONT(GOTHIC_24_BOLD),
        .title_font_key = BANNER_FONT(GOTHIC_18_BOLD),
        .subtitle_font_key = BANNER_FONT(GOTHIC_18),
        .body_font_key = BANNER_FONT(GOTHIC_18),
        .footer_font_key = BANNER_FONT(GOTHIC_14),
        .header_padding = 3,
        .title_padding = BT(-2, 3),
        .subtitle_upper_padding = BT(-2, PBL_IF_RECT_ELSE(1, 4)),
        .subtitle_lower_padding = PBL_IF_RECT_ELSE(2, 1),
        .location_offset = PBL_IF_RECT_ELSE(3, 7),
        .location_margin = PBL_IF_RECT_ELSE(5, 9),
        .body_icon_offset = 3,
        .body_icon_margin = -5,
        .body_padding = PBL_IF_RECT_ELSE(1, 1),
        .body_offset_after_title = -2,
        .body_offset_after_subtitle = -4,
        .body_offset_first = -5,
#if PBL_ROUND
        .timestamp_upper_padding = 6,
        .timestamp_lower_padding = -3,
#else
        .timestamp_upper_padding = 3,
#endif
      },
  [PreferredContentSizeMedium] =
      {
        .banner_font_key = BANNER_FONT(GOTHIC_24_BOLD),
        .title_font_key = BANNER_FONT(GOTHIC_18_BOLD),
        .subtitle_font_key = BANNER_FONT(GOTHIC_18),
        .body_font_key = BANNER_FONT(GOTHIC_24_BOLD),
        .footer_font_key = BANNER_FONT(GOTHIC_18),
#if PBL_ROUND
        .body_padding = 3,
        .subtitle_upper_padding = 3,
#endif
        .header_padding = 3,
        .title_padding = BT(-2, 3),
        .title_line_delta = -1,
        .subtitle_lower_padding = PBL_IF_RECT_ELSE(6, 2),
        .subtitle_line_delta = -1,
        .location_offset = PBL_IF_RECT_ELSE(-2, 6),
        .location_margin = PBL_IF_RECT_ELSE(3, 10),
        .body_icon_offset = 3,
        .body_icon_margin = -5,
        .body_line_delta = -1,
        .body_offset_after_title = -8,
        .body_offset_after_subtitle = -8,
        .body_offset_first = -10,
#if PBL_ROUND
        .timestamp_upper_padding = 6,
        .timestamp_lower_padding = -3,
#else
        .timestamp_upper_padding = 3
#endif
      },
  [PreferredContentSizeLarge] =
      {
        .banner_font_key = BANNER_FONT(GOTHIC_28_BOLD),
        .title_font_key = BANNER_FONT(GOTHIC_24_BOLD),
        .subtitle_font_key = BANNER_FONT(GOTHIC_24),
        .body_font_key = BANNER_FONT(GOTHIC_28),
        .footer_font_key = BANNER_FONT(GOTHIC_24),
        .title_offset_if_body_icon = -2,
        .title_padding = BT(-2, 0),
        .subtitle_upper_padding = BT(-5, 2),
        .reminder_title_offset = 3,
        .subtitle_lower_padding = PBL_IF_RECT_ELSE(4, 2),
        .subtitle_line_delta = -2,
        .location_offset = 6,
        .location_margin = 10,
        .body_icon_margin = -10,
        .body_padding = 2,
        // Round: -3 makes the Gothic-24 body pitch 21px, fitting 10 lines per 224px page
        // (9*21 + the 29px last-line reserve = 218 <= 224) instead of 9, shrinking the
        // page-seam gap from more than a line pitch (26px) to a 14px modulo.
        .body_line_delta = PBL_IF_RECT_ELSE(-2, -3),
        .body_offset_after_title = -3,
        .body_offset_after_subtitle = -7,
        .body_offset_first = -1,
#if PBL_ROUND
        .timestamp_upper_padding = 6,
#else
        .timestamp_upper_padding = 3,
#endif
      },
  [PreferredContentSizeExtraLarge] = {
    .banner_font_key = BANNER_FONT(GOTHIC_28_BOLD),
    .title_font_key = BANNER_FONT(GOTHIC_28_BOLD),
    .subtitle_font_key = BANNER_FONT(GOTHIC_28),
    .body_font_key = BANNER_FONT(GOTHIC_36),
    .footer_font_key = BANNER_FONT(GOTHIC_24),
    .title_padding = BT(-1, 0),
    .subtitle_upper_padding = BT(-5, 2),
    .reminder_title_offset = 3,
    .subtitle_lower_padding = 4,
    .subtitle_line_delta = -2,
    .location_offset = 6,
    .location_margin = 10,
    .body_icon_offset = 6,
    .body_icon_margin = -10,
    .body_line_delta = -2,
    .body_offset_after_title = -5,
    .body_offset_after_subtitle = -8,
    .body_offset_first = -7,
    .timestamp_upper_padding = 6,
  },
};

static bool prv_is_reminder(const NotificationLayout *layout) {
  return (layout->info.item->header.type == TimelineItemTypeReminder);
}

static bool prv_is_blank(const char *str) {
  if (!str) {
    return true;
  }
  while (*str != '\0') {
    if (*str != ' ' && *str != '\t' && *str != '\n' && *str != '\r') {
      return false;
    }
    str++;
  }
  return true;
}

static const char *prv_get_string(const NotificationLayout *layout, AttributeId attr_id) {
  if (attr_id == AttributeIdUnused) {
    return nullptr;
  }
  const char *str = attribute_get_string(layout->layout.attributes, attr_id, nullptr);
  return prv_is_blank(str) ? nullptr : str;
}

static bool prv_attrs_equal(const NotificationLayout *layout, AttributeId a, AttributeId b) {
  const char *str_a = prv_get_string(layout, a);
  const char *str_b = prv_get_string(layout, b);
  return str_a && str_b && (strcmp(str_a, str_b) == 0);
}

static bool prv_is_messaging_icon(uint32_t timeline_res_id) {
  switch (timeline_res_id) {
    case TIMELINE_RESOURCE_GENERIC_SMS:
    case TIMELINE_RESOURCE_NOTIFICATION_BEEPER:
    case TIMELINE_RESOURCE_NOTIFICATION_BLACKBERRY_MESSENGER:
    case TIMELINE_RESOURCE_NOTIFICATION_DISCORD:
    case TIMELINE_RESOURCE_NOTIFICATION_ELEMENT:
    case TIMELINE_RESOURCE_NOTIFICATION_FACEBOOK_MESSENGER:
    case TIMELINE_RESOURCE_NOTIFICATION_GOOGLE_CHAT:
    case TIMELINE_RESOURCE_NOTIFICATION_GOOGLE_HANGOUTS:
    case TIMELINE_RESOURCE_NOTIFICATION_GOOGLE_MESSENGER:
    case TIMELINE_RESOURCE_NOTIFICATION_HIPCHAT:
    case TIMELINE_RESOURCE_NOTIFICATION_KAKAOTALK:
    case TIMELINE_RESOURCE_NOTIFICATION_KIK:
    case TIMELINE_RESOURCE_NOTIFICATION_LINE:
    case TIMELINE_RESOURCE_NOTIFICATION_SIGNAL:
    case TIMELINE_RESOURCE_NOTIFICATION_SKYPE:
    case TIMELINE_RESOURCE_NOTIFICATION_SLACK:
    case TIMELINE_RESOURCE_NOTIFICATION_TEAMS:
    case TIMELINE_RESOURCE_NOTIFICATION_TELEGRAM:
    case TIMELINE_RESOURCE_NOTIFICATION_VIBER:
    case TIMELINE_RESOURCE_NOTIFICATION_WECHAT:
    case TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP:
      return true;
    default:
      return false;
  }
}

static bool prv_is_email_icon(uint32_t timeline_res_id) {
  switch (timeline_res_id) {
    case TIMELINE_RESOURCE_GENERIC_EMAIL:
    case TIMELINE_RESOURCE_NOTIFICATION_AIRMAIL:
    case TIMELINE_RESOURCE_NOTIFICATION_GMAIL:
    case TIMELINE_RESOURCE_NOTIFICATION_GOOGLE_INBOX:
    case TIMELINE_RESOURCE_NOTIFICATION_MAILBOX:
    case TIMELINE_RESOURCE_NOTIFICATION_OUTLOOK:
    case TIMELINE_RESOURCE_NOTIFICATION_YAHOO_MAIL:
      return true;
    default:
      return false;
  }
}

static bool prv_is_messaging(const NotificationLayout *layout) {
  const uint32_t icon_id = attribute_get_uint32(layout->layout.attributes, AttributeIdIconTiny, 0);
  return prv_get_string(layout, AttributeIdSender) || prv_is_messaging_icon(icon_id);
}

static bool prv_is_email(const NotificationLayout *layout) {
  const uint32_t icon_id = attribute_get_uint32(layout->layout.attributes, AttributeIdIconTiny, 0);
  return prv_is_email_icon(icon_id);
}

//! Extracts the person from Android's "<conversation>: <person>" or
//! "<conversation> (N messages): <person>" EXTRA_TITLE when it starts with sender.
static const char *prv_android_group_sender(const char *title, const char *sender) {
  if (!title || !sender) {
    return nullptr;
  }
  const size_t sender_len = strlen(sender);
  if (strncmp(title, sender, sender_len) != 0) {
    return nullptr;
  }
  const char *rest = title + sender_len;
  if (strncmp(rest, ": ", 2) == 0) {
    rest += 2;
  } else if (strncmp(rest, " : ", 3) == 0) {
    rest += 3;
  } else if (strncmp(rest, " (", 2) == 0) {
    const char *sep = strstr(rest + 2, "): ");
    if (!sep) {
      return nullptr;
    }
    rest = sep + 3;
  } else {
    return nullptr;
  }
  rest = string_strip_leading_whitespace(rest);
  return prv_is_blank(rest) ? nullptr : rest;
}

//! True if title is "<sender> (<digits>...)" (e.g. "Alice (2 messages)").
static bool prv_is_android_count_suffix(const char *title, const char *sender) {
  if (!title || !sender) {
    return false;
  }
  const size_t sender_len = strlen(sender);
  if (strncmp(title, sender, sender_len) != 0) {
    return false;
  }
  const char *rest = title + sender_len;
  if (strncmp(rest, " (", 2) != 0) {
    return false;
  }
  const char *p = rest + 2;
  if (*p < '0' || *p > '9') {
    return false;
  }
  const char *close = strchr(p, ')');
  return close && (close[1] == '\0');
}

#if NOTIFICATION_LAYOUT_BANNER_TITLE
static bool prv_has_banner_title(const NotificationLayout *layout) {
  return prv_is_reminder(layout) || (prv_get_string(layout, layout->banner_attr) != nullptr);
}

static bool prv_has_body_content(const NotificationLayout *layout) {
  const AttributeList *attrs = layout->layout.attributes;
  if (prv_get_string(layout, AttributeIdBody)) {
    return true;
  }
  if (attribute_find(attrs, AttributeIdHeadings) || attribute_find(attrs, AttributeIdParagraphs)) {
    return true;
  }
#if NOTIFICATION_IMAGE_SUPPORTED
  if (attribute_get_uint8(attrs, AttributeIdImageAspectRatio, 0) != 0) {
    return true;
  }
#endif
  return false;
}
#endif

static PreferredContentSize prv_content_size(void);

//! True if text fits on the banner title line beside a tiny icon, without ellipsis or marquee; on
//! round, on one card header line.
static bool prv_fits_banner_title(const char *text) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  const NotificationStyle *style = &s_notification_styles[prv_content_size()];
  const GFont font = fonts_get_system_font(style->banner_font_key);
  const int16_t text_x =
      CARD_ICON_LEFT_PADDING + NOTIFICATION_TINY_RESOURCE_HEIGHT + BANNER_TITLE_LEFT_GAP;
  const int16_t box_w = PBL_DISPLAY_WIDTH - text_x - BANNER_TITLE_RIGHT_MARGIN;
#else
  const GFont font = system_theme_get_font_for_size(prv_content_size(), TextStyleFont_Header);
  const int16_t box_w = PBL_DISPLAY_WIDTH - 2 * (CARD_MARGIN + CARD_TEXT_FLOW_INSET);
#endif
  const GSize used =
      graphics_text_layout_get_max_used_size(graphics_context_get_current_context(), text, font,
                                             GRect(0, 0, INT16_MAX, fonts_get_font_height(font)),
                                             GTextOverflowModeFill, GTextAlignmentLeft, nullptr);
  return used.w <= box_w;
}

//! Picks banner, card title and card subtitle before checking for an empty body.
static void prv_resolve_header_fields(NotificationLayout *layout) {
  const char *title = prv_get_string(layout, AttributeIdTitle);
  const char *subtitle = prv_get_string(layout, AttributeIdSubtitle);
  const char *sender = prv_get_string(layout, AttributeIdSender);
  const char *app_name = prv_get_string(layout, AttributeIdAppName);
  layout->card_subtitle_attr = AttributeIdUnused;

  if (prv_is_reminder(layout)) {
    // The reminder banner falls back to "Reminder"; the rest of the card is unchanged.
    layout->banner_attr = app_name ? AttributeIdAppName : AttributeIdUnused;
    layout->card_title_attr = AttributeIdUnused;
    return;
  }

  if (prv_is_messaging(layout)) {
    const uint32_t icon_id =
        attribute_get_uint32(layout->layout.attributes, AttributeIdIconTiny, 0);
    if (subtitle && prv_is_messaging_icon(icon_id) &&
        prv_attrs_equal(layout, AttributeIdSender, AttributeIdTitle) &&
        !prv_attrs_equal(layout, AttributeIdSubtitle, AttributeIdTitle)) {
      // iOS group chat: the title is the sender, the subtitle is the chat name
      layout->banner_attr = AttributeIdSubtitle;
      layout->card_title_attr = AttributeIdTitle;
      return;
    }
    if (!timeline_item_is_ancs_notif(layout->info.item) && sender && !subtitle) {
      // Android MessagingStyle sends the conversation title (or DM sender) in AttributeIdSender
      layout->banner_attr = AttributeIdSender;
      if (!title || (strcmp(title, sender) == 0) || prv_is_android_count_suffix(title, sender)) {
        layout->card_title_attr = AttributeIdUnused;
      } else {
        const char *person = prv_android_group_sender(title, sender);
        if (person) {
          layout->card_title_attr = AttributeIdUnused;
          layout->card_title_text = person;
        } else {
          layout->card_title_attr = AttributeIdTitle;
        }
      }
      return;
    }
    layout->banner_attr = title    ? AttributeIdTitle
                          : sender ? AttributeIdSender
                                   : AttributeIdAppName;
    // Group chat: the banner has the chat name, the card names who wrote
    if (subtitle && !prv_attrs_equal(layout, AttributeIdSubtitle, layout->banner_attr)) {
      layout->card_title_attr = AttributeIdSubtitle;
    } else if (sender && !prv_attrs_equal(layout, AttributeIdSender, layout->banner_attr)) {
      layout->card_title_attr = AttributeIdSender;
    } else {
      layout->card_title_attr = AttributeIdUnused;
    }
    return;
  }

  if (prv_is_email(layout)) {
    layout->banner_attr = title ? AttributeIdTitle : AttributeIdAppName;
    layout->card_title_attr =
        (subtitle && !prv_attrs_equal(layout, AttributeIdSubtitle, layout->banner_attr))
            ? AttributeIdSubtitle
            : AttributeIdUnused;
    return;
  }

  if (app_name) {
    layout->banner_attr = AttributeIdAppName;
    const bool distinct_title =
        title && !prv_attrs_equal(layout, AttributeIdTitle, AttributeIdAppName);
    const bool distinct_subtitle =
        subtitle && !prv_attrs_equal(layout, AttributeIdSubtitle, AttributeIdTitle) &&
        !prv_attrs_equal(layout, AttributeIdSubtitle, AttributeIdAppName);
    if (distinct_title) {
      layout->card_title_attr = AttributeIdTitle;
      layout->card_subtitle_attr = distinct_subtitle ? AttributeIdSubtitle : AttributeIdUnused;
    } else {
      layout->card_title_attr = distinct_subtitle ? AttributeIdSubtitle : AttributeIdUnused;
    }
    return;
  }

  const bool distinct_subtitle =
      subtitle && !prv_attrs_equal(layout, AttributeIdSubtitle, AttributeIdTitle);
  if (title && !prv_fits_banner_title(title)) {
    // Without an app name the title is the message, so keep a long one whole in the card
    layout->banner_attr = AttributeIdUnused;
    layout->card_title_attr = AttributeIdTitle;
    layout->card_subtitle_attr = distinct_subtitle ? AttributeIdSubtitle : AttributeIdUnused;
    return;
  }
  layout->banner_attr = AttributeIdTitle;
  layout->card_title_attr = distinct_subtitle ? AttributeIdSubtitle : AttributeIdUnused;
}

#if NOTIFICATION_LAYOUT_BANNER_TITLE
//! When a notification has no body, headings or image, promote the lowest text slot into the body
//! so it renders at full body size instead of leaving the card blank or cramped in header font.
static void prv_promote_empty_body(NotificationLayout *layout) {
  if (prv_is_reminder(layout) || prv_has_body_content(layout)) {
    return;
  }
  if (prv_get_string(layout, layout->card_subtitle_attr)) {
    layout->card_body_attr = layout->card_subtitle_attr;
    layout->card_subtitle_attr = AttributeIdUnused;
  } else if (layout->card_title_text) {
    return;
  } else if (prv_get_string(layout, layout->card_title_attr)) {
    layout->card_body_attr = layout->card_title_attr;
    layout->card_title_attr = AttributeIdUnused;
  } else if ((layout->banner_attr != AttributeIdUnused) &&
             (layout->banner_attr != AttributeIdAppName) &&
             prv_get_string(layout, layout->banner_attr)) {
    layout->card_body_attr = layout->banner_attr;
    layout->banner_attr = AttributeIdUnused;
  }
}
#endif

static void prv_reset_card_fields(NotificationLayout *layout) {
  layout->card_title_attr = AttributeIdTitle;
  layout->card_title_text = nullptr;
  layout->card_subtitle_attr = AttributeIdSubtitle;
  layout->card_body_attr = AttributeIdBody;
}

//! Picks which attributes go in the banner, card title, card subtitle and body. Messages and
//! emails name the person or chat in the banner, other notifications name the app.
static void prv_resolve_fields(NotificationLayout *layout) {
  layout->banner_attr = AttributeIdUnused;
  prv_reset_card_fields(layout);
  prv_resolve_header_fields(layout);
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  prv_promote_empty_body(layout);
#else
  // Round cards keep their fields; the banner name only picks the card line the peek shows
  prv_reset_card_fields(layout);
#endif
}

static void prv_reminder_timestamp_update(const LayoutLayer *layout_ref,
                                          const LayoutNodeTextDynamicConfig *config, char *buffer,
                                          bool render) {
  const NotificationLayout *layout = (NotificationLayout *)layout_ref;
  const int max_relative_hrs = 1;
  clock_get_until_time(buffer, config->buffer_size, prv_get_parent_timestamp(layout->info.item),
                       max_relative_hrs);
  const char *buffer_ptr = string_strip_leading_whitespace(buffer);
  memmove(buffer, buffer_ptr, config->buffer_size - (buffer_ptr - buffer));
}

static void prv_notification_timestamp_update(const LayoutLayer *layout_ref,
                                              const LayoutNodeTextDynamicConfig *config,
                                              char *buffer, bool render) {
  const NotificationLayout *layout = (NotificationLayout *)layout_ref;
  clock_get_since_time(buffer, config->buffer_size, layout->info.item->header.timestamp);
}

static const EmojiEntry s_emoji_table[] = JUMBOJI_TABLE(EMOJI_ENTRY);

static bool prv_each_emoji_codepoint(int index, Codepoint codepoint, void *context) {
  Codepoint *emoji_codepoint = context;
  if (codepoint_is_end_of_word(codepoint) || codepoint_is_formatting_indicator(codepoint) ||
      codepoint_is_skin_tone_modifier(codepoint) || codepoint_is_special(codepoint) ||
      codepoint_is_zero_width(codepoint) || codepoint_should_skip(codepoint)) {
    // Skip this codepoint
    return true;
  } else if (codepoint_is_emoji(codepoint)) {
    if (*emoji_codepoint) {
      // This has more than one emoji
      goto fail;
    }
    // Found an emoji
    *emoji_codepoint = codepoint;
    return true;
  }
  // This is not an emoji-only string
fail:
  *emoji_codepoint = NULL_CODEPOINT;
  return false;
}

PBL_T_STATIC ResourceId prv_get_emoji_icon_by_string(const EmojiEntry *table, const char *str) {
  if (!str) {
    return INVALID_RESOURCE;
  }
  Codepoint emoji_codepoint = NULL_CODEPOINT;
  pbl_utf8_each_codepoint(str, prv_each_emoji_codepoint, &emoji_codepoint);
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(s_emoji_table); i++) {
    const EmojiEntry *emoji = &s_emoji_table[i];
    if (emoji->codepoint == emoji_codepoint) {
      return emoji->resource_id;
    }
  }
  return INVALID_RESOURCE;
}

static ResourceId prv_get_emoji_icon(NotificationLayout *layout) {
  const char *body =
      attribute_get_string(layout->layout.attributes, layout->card_body_attr, nullptr);
  return prv_get_emoji_icon_by_string(s_emoji_table, body);
}

static bool prv_should_enlarge_emoji(NotificationLayout *layout) {
  return (!layout->info.show_notification_timestamp &&
          prv_get_emoji_icon(layout) != INVALID_RESOURCE);
}

StatusBarLayerMode notification_layout_get_status_bar_mode(void) {
  switch (alerts_preferences_get_notification_status_bar_style()) {
    case NotificationStatusBarStyle_Bold:
      return StatusBarLayerModeClockBold;
    case NotificationStatusBarStyle_LargeBold:
      return StatusBarLayerModeClockLargeBold;
    case NotificationStatusBarStyle_ExtraLargeBold:
      return StatusBarLayerModeClockExtraLargeBold;
    case NotificationStatusBarStyle_Huge:
      return StatusBarLayerModeClockHuge;
    case NotificationStatusBarStyle_Default:
    default:
      return StatusBarLayerModeClock;
  }
}

// Effective notification status bar height: taller for the larger clock styles. The content top
// is pushed down by this amount, so the banner clip math must match it.
static int16_t prv_notif_status_bar_height(void) {
  return status_bar_layer_get_height_for_mode(notification_layout_get_status_bar_mode());
}

//! Height of the swap layer showing the notification: the display below the status bar.
static int16_t prv_get_swap_layer_height(void) {
  return PBL_DISPLAY_HEIGHT - prv_notif_status_bar_height();
}

//! Height of one page of notification text: the swap layer minus the arrow at its bottom.
static int16_t prv_get_page_height(void) {
  return prv_get_swap_layer_height() - LAYOUT_ARROW_HEIGHT;
}

#if NOTIFICATION_IMAGE_SUPPORTED
//! Space above and below the image band. Its own constant because body_padding is 0 for rect at
//! the default content size, which leaves the image touching the body text.
#define NOTIFICATION_IMAGE_PADDING       (8)
#define NOTIFICATION_IMAGE_CORNER_RADIUS (4)

#if PBL_ROUND
//! Round cards page in fixed steps and the usable width narrows towards the top and bottom of the
//! circle, so the image takes a page of its own and sits centred in it.
#define NOTIFICATION_IMAGE_CIRCLE_INSET (8)
#define NOTIFICATION_IMAGE_RADIUS       (PBL_DISPLAY_HEIGHT / 2 - NOTIFICATION_IMAGE_CIRCLE_INSET)

//! Whether a `width`-wide image of this aspect, centred in its page, clears the bezel.
//!
//! Checking the rectangle's own corners against the circle rather than bounding it by the inscribed
//! square: a landscape photo is far wider than the square that fits the same circle, and photos are
//! mostly landscape.
static bool prv_image_fits_circle(int16_t width, uint8_t aspect) {
  const int32_t half_w = width / 2;
  const int32_t half_h = ((int32_t)width * aspect) / 32;
  // The image's page sits between the status bar and the paging arrow, so its centre is a few
  // pixels below the circle's own centre.
  const int32_t page_centre_y = prv_notif_status_bar_height() + prv_get_page_height() / 2;
  const int32_t dy = PBL_ABS(page_centre_y - PBL_DISPLAY_HEIGHT / 2) + half_h;
  const int32_t r = NOTIFICATION_IMAGE_RADIUS;
  return (half_w * half_w) + (dy * dy) <= (r * r);
}
#endif

//! Clamped height/width in sixteenths of the image the phone holds, or 0 for none. Clamping bounds
//! the band a malformed attribute can reserve.
static uint8_t prv_image_aspect(const NotificationLayout *layout) {
  const uint8_t aspect =
      attribute_get_uint8(layout->layout.attributes, AttributeIdImageAspectRatio, 0);
  return aspect ? PBL_CLAMP(aspect, NOTIFICATION_IMAGE_MIN_ASPECT, NOTIFICATION_IMAGE_MAX_ASPECT)
                : 0;
}

//! Size of the image itself for a content box `width` wide. Derived from the attribute rather than
//! the bitmap, so the card's height is final before the pixels arrive and nothing reflows when they
//! do — and so the requester and the renderer ask for the same thing.
static GSize prv_image_size(const NotificationLayout *layout, int16_t width) {
  const uint8_t aspect = prv_image_aspect(layout);
  GSize size = {width, (width * aspect) / 16};
#if PBL_ROUND
  // Shrink to the widest that still clears the bezel. Bounded by the content width, so this is a
  // few dozen integer comparisons at most, and the result is cached with the node's size.
  while (size.w > 0 && !prv_image_fits_circle(size.w, aspect)) {
    size.w--;
    size.h = (size.w * aspect) / 16;
  }
#endif
  return size;
}

static void prv_image_node_callback(GContext *ctx, const GRect *box,
                                    const GTextNodeDrawConfig *config, bool render, GSize *size_out,
                                    void *user_data) {
  NotificationLayout *layout = user_data;
  const GSize image = prv_image_size(layout, box->size.w);
  GSize band = {box->size.w, image.h};
  GPoint origin = box->origin;

#if PBL_ROUND
  // Give the image a page to itself: a fixed-height band that straddled a page seam would be
  // sliced in half, since paging only knows how to break text.
  if (config && config->paging && config->page_frame->size.h > 0) {
    const int16_t page_h = config->page_frame->size.h;
    const int16_t page_y =
        config->origin_on_screen->y + box->origin.y - config->page_frame->origin.y;
    const int16_t into_page = (page_y > 0) ? (page_y % page_h) : 0;
    const int16_t skip = into_page ? (page_h - into_page) : 0;
    band.h = skip + page_h;
    origin.y += skip + (page_h - image.h) / 2;
  }
#endif
  origin.x += (band.w - image.w) / 2;

  if (render) {
    const Uuid *item_id = &layout->info.item->header.id;
    const GBitmap *bitmap = notification_image_lock(item_id);
    if (bitmap) {
      const GSize bitmap_size = bitmap->bounds.size;
      const GRect dest = {
        {origin.x + (image.w - bitmap_size.w) / 2, origin.y + (image.h - bitmap_size.h) / 2},
        bitmap_size,
      };
      graphics_context_set_compositing_mode(ctx, GCompOpAssign);
      graphics_draw_bitmap_in_rect(ctx, bitmap, &dest);
    } else if (notification_image_is_pending(item_id)) {
      // Still transferring: fill the reserved area so the card doesn't look broken. Once the phone
      // answers NoImage this stops and the space is simply blank.
      const GRect placeholder = {origin, image};
      graphics_context_set_fill_color(ctx, GColorLightGray);
      graphics_fill_round_rect(ctx, &placeholder, NOTIFICATION_IMAGE_CORNER_RADIUS, GCornersAll);
    }
    notification_image_unlock();
  }
  if (size_out) {
    *size_out = band;
  }
}

static GTextNode *prv_create_image_node(const LayoutLayer *layout_ref,
                                        const LayoutNodeConstructorConfig *config) {
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  if (!prv_image_aspect(layout)) {
    return nullptr;
  }
  return &graphics_text_node_create_custom(prv_image_node_callback, layout)->node;
}

bool notification_layout_get_image_size(const LayoutLayer *layout_ref, GSize *size_out) {
  const NotificationLayout *layout = (const NotificationLayout *)layout_ref;
  if (!prv_image_aspect(layout)) {
    return false;
  }
  *size_out = prv_image_size(layout, PBL_DISPLAY_WIDTH - 2 * CARD_MARGIN);
  return true;
}
#endif

static PreferredContentSize prv_content_size(void) {
  const PreferredContentSize size = alerts_preferences_get_notification_content_size();
  return (size == NotificationContentSizeSystem) ? system_theme_get_content_size() : size;
}

//! Creates a GTextNode view node representing the inner content of the notification
//! @param layout NotificationLayout of the notification
//! @param use_body_icon Whether to display a body icon. Currently used by Jumboji
//! @param show_timestamp Whether to display the notification timestamp at the bottom
//! @return the GTextNode view node of the notification
static PBL_NOINLINE GTextNode *prv_create_view(NotificationLayout *layout, bool use_body_icon,
                                               bool show_timestamp) {
  const PreferredContentSize content_size = prv_content_size();
  const LayoutContentSize text_size = ToLayoutContentSize(content_size);
  const NotificationStyle *style = &s_notification_styles[content_size];

  const bool is_reminder = prv_is_reminder(layout);
  const LayoutNodeTextAttributeConfig header_config = {
    // Displays with the banner title show the app name there instead
    .attr_id = NOTIFICATION_IF_BANNER_TITLE_ELSE(AttributeIdUnused, AttributeIdAppName),
    .text.style = text_size,
    .text.style_font = TextStyleFont_Header,
    .text.extent.offset.y = style->header_padding,
    .text.extent.margin.h = style->header_padding,
  };
  const LayoutNodeTextDynamicConfig notification_timestamp_config = {
    .text.extent.node.type = LayoutNodeType_TextDynamic,
    .update = prv_notification_timestamp_update,
    .buffer_size = TIME_STRING_REQUIRED_LENGTH,
    .text.font_key = style->footer_font_key,
    .text.style = text_size,
    .text.style_font = PBL_IF_RECT_ELSE(TextStyleFont_Footer, TextStyleFont_Caption),
    .text.extent.offset.y = style->timestamp_upper_padding,
    .text.extent.margin.h = style->timestamp_upper_padding + style->timestamp_lower_padding,
  };
  const LayoutNodeTextDynamicConfig reminder_timestamp_config = {
    .text.extent.node.type = LayoutNodeType_TextDynamic,
    .update = prv_reminder_timestamp_update,
    .buffer_size = TIME_STRING_REQUIRED_LENGTH,
    .text.font_key = style->title_font_key,
    .text.style = text_size,
    .text.style_font = TextStyleFont_Header,
    .text.extent.offset.y = style->header_padding,
    .text.extent.margin.h = style->header_padding,
  };
  const LayoutNodeTextAttributeConfig title_config = {
    .attr_id = is_reminder ? AttributeIdUnused : layout->card_title_attr,
    .text.font_key = style->title_font_key,
    .text.style = text_size,
    .text.style_font = TextStyleFont_Header,
    .text.line_spacing_delta = style->title_line_delta,
    .text.alignment = use_body_icon ? LayoutTextAlignment_Center : LayoutTextAlignment_Auto,
    .text.extent.offset.y =
        style->title_padding + (use_body_icon ? style->title_offset_if_body_icon : 0),
    .text.extent.margin.h = style->title_padding,
  };
  LayoutNodeTextBufferConfig title_buffer_config = {
    .str = is_reminder ? nullptr : layout->card_title_text,
    .text = title_config.text,
  };
  title_buffer_config.text.extent.node.type = LayoutNodeType_TextBuffer;
  const LayoutNodeConfig *title_node_config = (!is_reminder && layout->card_title_text)
                                                  ? &title_buffer_config.text.extent.node
                                                  : &title_config.text.extent.node;
  // The bigger reminder title font needs more room below the timestamp
  const int8_t subtitle_upper_padding =
      style->subtitle_upper_padding +
      NOTIFICATION_IF_BANNER_TITLE_ELSE(is_reminder ? style->reminder_title_offset : 0, 0);
  const LayoutNodeTextAttributeConfig subtitle_config = {
    .attr_id = is_reminder ? AttributeIdTitle : layout->card_subtitle_attr,
    // The reminder title is its main content
    .text.font_key = is_reminder ? style->banner_font_key : style->subtitle_font_key,
    .text.style = text_size,
    .text.style_font = TextStyleFont_Title,
    .text.line_spacing_delta = style->subtitle_line_delta,
    .text.alignment = use_body_icon ? LayoutTextAlignment_Center : LayoutTextAlignment_Auto,
    .text.extent.offset.y = subtitle_upper_padding,
    .text.extent.margin.h = subtitle_upper_padding + style->subtitle_lower_padding,
  };
  const LayoutNodeIconConfig body_icon_config = {
    .extent.node.type = LayoutNodeType_Icon,
    .res_info =
        &(AppResourceInfo){
          .res_app_num = SYSTEM_APP,
          .res_id = prv_get_emoji_icon(layout),
        },
    .align = GAlignCenter,
    .icon_layer = &layout->detail_icon_layer,
    .extent.offset.y = style->body_icon_offset,
    .extent.margin.h = style->body_icon_margin,
  };
  const LayoutNodeTextAttributeConfig location_config = {
    .attr_id = AttributeIdLocationName,
    .text.font_key = style->footer_font_key,
    .text.style = text_size,
    .text.style_font = TextStyleFont_Footer,
    .text.extent.offset.y = style->location_offset,
    .text.extent.margin.h = style->location_margin,
  };
  const int reminder_body_line_delta = 0;
  // Trim the font leading above a notification body so it sits close to what precedes it
  const int8_t body_offset = NOTIFICATION_IF_BANNER_TITLE_ELSE(
      is_reminder                                          ? 0
      : prv_get_string(layout, layout->card_subtitle_attr) ? style->body_offset_after_subtitle
      : (layout->card_title_text || prv_get_string(layout, layout->card_title_attr))
          ? style->body_offset_after_title
          : style->body_offset_first,
      0);
  const int8_t body_upper_padding = style->body_padding + body_offset;
  const LayoutNodeTextAttributeConfig body_config = {
    .attr_id = is_reminder ? AttributeIdBody : layout->card_body_attr,
    .text.font_key = is_reminder ? style->footer_font_key : style->body_font_key,
    .text.style = text_size,
    .text.style_font = is_reminder ? TextStyleFont_Caption : TextStyleFont_Body,
    .text.line_spacing_delta = is_reminder ? reminder_body_line_delta : style->body_line_delta,
    .text.extent.offset.y = body_upper_padding,
    .text.extent.margin.h = body_upper_padding,
  };
  const LayoutNodeHeadingsParagraphsConfig headings_paragraphs_node = {
    .extent.node.type = LayoutNodeType_HeadingsParagraphs,
    .extent.offset.y = 12,
    .extent.margin.h = 5,
    .size = text_size,
    .heading_style_font = TextStyleFont_Header,
    .paragraph_style_font = TextStyleFont_Body,
  };
#if NOTIFICATION_IMAGE_SUPPORTED
  const LayoutNodeConstructorConfig image_config = {
    .extent.node.type = LayoutNodeType_Constructor,
    .constructor = prv_create_image_node,
    .extent.offset.y = NOTIFICATION_IMAGE_PADDING,
    .extent.margin.h = 2 * NOTIFICATION_IMAGE_PADDING,
  };
#endif
  const LayoutNodeConfig *reminder_timestamp_node_config = nullptr;
  const LayoutNodeConfig *notification_timestamp_node_config = nullptr;
  const LayoutNodeConfig *header_node_config = nullptr;

  if (is_reminder) {
    reminder_timestamp_node_config = &reminder_timestamp_config.text.extent.node;
  } else {
    notification_timestamp_node_config = &notification_timestamp_config.text.extent.node;
    header_node_config = &header_config.text.extent.node;
  }
  // Jumboji drops the timestamp: an enlarged emoji replaces it. Incoming (modal)
  // notifications keep it on round too, matching rect. Round paging drops one left alone on the
  // last page.
  if (!show_timestamp || (!layout->info.show_notification_timestamp && use_body_icon)) {
    notification_timestamp_node_config = nullptr;
  }
  const LayoutNodeConfig *const vertical_config_nodes[] = {
    reminder_timestamp_node_config,
    header_node_config,
    title_node_config,
    &subtitle_config.text.extent.node,
    &location_config.text.extent.node,
    use_body_icon ? &body_icon_config.extent.node : &body_config.text.extent.node,
    &headings_paragraphs_node.extent.node,
#if NOTIFICATION_IMAGE_SUPPORTED
    &image_config.extent.node,
#endif
    notification_timestamp_node_config,
  };
  const LayoutNodeVerticalConfig vertical_config = {
    .container.extent.node.type = LayoutNodeType_Vertical,
    .container.num_nodes = PBL_ARRAY_SIZE(vertical_config_nodes),
    .container.nodes = (LayoutNodeConfig **)&vertical_config_nodes,
  };
  return layout_create_text_node_from_config(&layout->layout,
                                             &vertical_config.container.extent.node);
}

static void prv_destroy_view(NotificationLayout *layout) {
  graphics_text_node_destroy(layout->view_node);
  layout->view_node = nullptr;
  kino_layer_destroy(layout->detail_icon_layer);
  layout->detail_icon_layer = nullptr;
}

//! Do common init related tasks
static void prv_card_init(NotificationLayout *layout, AttributeList *attributes,
                          const Uuid *app_id) {
  // init the icon
  const TimelineResourceId fallback_icon_id =
      notification_layout_get_fallback_icon_id(layout->info.item->header.type);
  const uint32_t timeline_res_id =
      attribute_get_uint32(attributes, AttributeIdIconTiny, fallback_icon_id);
  const TimelineResourceInfo timeline_res = {
    .res_id = timeline_res_id,
    .app_id = app_id,
    .fallback_id = fallback_icon_id
  };
  timeline_resources_get_id(&timeline_res, TimelineResourceSizeTiny, &layout->icon_res_info);

  const GRect *frame = &layout->layout.layer.frame;
  const GSize icon_size = NOTIFICATION_TINY_RESOURCE_SIZE;
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // Left-aligned beside the banner title, or centered when there is none
  const bool has_banner_title = prv_has_banner_title(layout);
  const int16_t origin_x = has_banner_title
                               ? (frame->origin.x + CARD_ICON_LEFT_PADDING)
                               : (frame->origin.x + (frame->size.w / 2) - (icon_size.w / 2));
#else
  const int16_t origin_x = frame->origin.x + (frame->size.w / 2) - (icon_size.w / 2);
#endif
  const int16_t origin_y = frame->origin.y + CARD_ICON_UPPER_PADDING;
  kino_layer_init(&layout->icon_layer, &GRect(origin_x, origin_y, icon_size.w, icon_size.h));
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  kino_layer_set_alignment(&layout->icon_layer, has_banner_title ? GAlignLeft : GAlignCenter);
  // Monochrome banners are black, so the icon is inverted to stay legible
  kino_layer_set_reel_with_resource_system(&layout->icon_layer, layout->icon_res_info.res_app_num,
                                           layout->icon_res_info.res_id,
                                           PBL_IF_BW_ELSE(true, false));
#elif PBL_BW
  const bool use_alternative_design = alerts_preferences_get_notification_alternative_design();
  kino_layer_set_reel_with_resource_system(&layout->icon_layer, layout->icon_res_info.res_app_num,
                                           layout->icon_res_info.res_id, use_alternative_design);
#else
  kino_layer_set_reel_with_resource_system(&layout->icon_layer, layout->icon_res_info.res_app_num,
                                           layout->icon_res_info.res_id, false);
#endif
  layer_add_child(&layout->layout.layer, kino_layer_get_layer(&layout->icon_layer));
}

#if PBL_ROUND
//! Whether the measured card's trailing timestamp is all that sits on its last page.
static bool prv_timestamp_alone_on_last_page(const NotificationLayout *layout) {
  const GTextNodeContainer *container = (const GTextNodeContainer *)layout->view_node;
  if (!container || (container->node.type != GTextNodeType_Vertical) || !container->num_nodes ||
      prv_is_reminder(layout)) {
    return false;
  }
  const GTextNode *last = container->nodes[container->num_nodes - 1];
  if (last->type != GTextNodeType_TextDynamic) {
    return false;
  }
  const int16_t page_height = prv_get_page_height();
  const int16_t height = LAYOUT_TOP_BANNER_HEIGHT + layout->view_node->cached_size.h;
  return PBL_ROUNDUP(height - last->cached_size.h, page_height) < PBL_ROUNDUP(height, page_height);
}
#endif

static void PBL_NOINLINE prv_init_view(NotificationLayout *layout) {
  bool use_body_icon = prv_should_enlarge_emoji(layout);
  layout->view_node = prv_create_view(layout, use_body_icon, true /* show_timestamp */);

  if (use_body_icon) {
    // Only calculate size if using a body icon, calculating size is stack expensive
    prv_card_render(layout, graphics_context_get_current_context(), false /* render */);

    if (layout->view_size.h > prv_get_swap_layer_height()) {
      // The large emoji won't fit in a single screen, so don't use the large emoji
      use_body_icon = false;
      prv_destroy_view(layout);
      layout->view_node = prv_create_view(layout, use_body_icon, true /* show_timestamp */);
    } else {
    }
  }

#if PBL_ROUND
  // Round cards page, so a timestamp that spills over would take a page of its own
  prv_card_render(layout, graphics_context_get_current_context(), false /* render */);
  if (prv_timestamp_alone_on_last_page(layout)) {
    prv_destroy_view(layout);
    layout->view_node = prv_create_view(layout, use_body_icon, false /* show_timestamp */);
  }
#endif
}

#if PBL_ROUND
static void prv_hide_or_show_banner_icon(KinoLayer *icon_layer,
                                         const GRect *notification_layout_frame) {
  const int32_t frame_too_high_for_icon_threshold = -2;
  const int32_t top_banner_not_visible_threshold = 18;
  const bool icon_hidden =
      (notification_layout_frame->origin.y < frame_too_high_for_icon_threshold) ||
      (notification_layout_frame->origin.y > top_banner_not_visible_threshold);
  layer_set_hidden(&icon_layer->layer, icon_hidden);
}
#endif

#if PBL_ROUND
static PBL_CONST_FUNC int32_t prv_interpolate_linear(int32_t out_min, int32_t out_max,
                                                     int32_t in_min, int32_t in_max,
                                                     int32_t progress) {
  return out_min + (out_max - out_min) * (progress - in_min) / (in_max - in_min);
}

static void prv_draw_banner_round(NotificationLayout *notification_layout, GContext *ctx,
                                  const GRect *const notification_layout_frame,
                                  LayoutColors colors) {
  // We use PBL_DISPLAY_HEIGHT and PBL_DISPLAY_WIDTH instead of the layer's frame or bounds because
  // the notification layout's frame is not the same size as the display
  const int32_t half_screen_width = PBL_DISPLAY_WIDTH / 2;
  const int16_t status_bar_height = prv_notif_status_bar_height();
  // The y-position of a layout frame when its banner is peeking
  const int32_t banner_peek_static_y = PBL_DISPLAY_HEIGHT - status_bar_height;
  graphics_context_set_fill_color(ctx, colors.bg_color);
  const int32_t saved_clip_box_size_h = ctx->draw_state.clip_box.size.h;
  const int32_t saved_clip_box_origin_y = ctx->draw_state.clip_box.origin.y;
  ctx->draw_state.clip_box.origin.y =
      PBL_MAX(ctx->draw_state.clip_box.origin.y - status_bar_height, 0);
  ctx->draw_state.clip_box.size.h = PBL_DISPLAY_HEIGHT;
  grect_clip(&ctx->draw_state.clip_box, &DISP_FRAME);

  const int32_t banner_movement_raw_offset = PBL_CLAMP(
      banner_peek_static_y - notification_layout_frame->origin.y, 0, banner_peek_static_y);
  const int32_t banner_radius =
      prv_interpolate_linear(BOTTOM_BANNER_CIRCLE_RADIUS, BANNER_CIRCLE_RADIUS, 0,
                             banner_peek_static_y, banner_movement_raw_offset);
  const int32_t banner_diameter = banner_radius * 2;
  const int32_t banner_center_y = prv_interpolate_linear(
      0, LAYOUT_TOP_BANNER_ORIGIN_Y, 0, banner_peek_static_y, banner_movement_raw_offset);
  const GRect banner_frame =
      GRect(half_screen_width - banner_radius, banner_center_y - banner_radius, banner_diameter,
            banner_diameter);
  graphics_fill_oval(ctx, banner_frame, GOvalScaleModeFitCircle);
  ctx->draw_state.clip_box.origin.y = saved_clip_box_origin_y;
  ctx->draw_state.clip_box.size.h = saved_clip_box_size_h;
}
#endif

#if NOTIFICATION_LAYOUT_BANNER_TITLE
// The scroll stretches the title like a rubber band, then lets go: it whips back slightly past
// the start and settles cleanly.
#define MARQUEE_TICK_MS        33
#define MARQUEE_PAUSE_START_MS 750
#define MARQUEE_PAUSE_END_MS   550
#define MARQUEE_SETTLE_MS      99
#define MARQUEE_CYCLES         2
// Very long titles scroll once to avoid extended 30 Hz redraws
#define MARQUEE_LONG_SPAN_PX 450
// Fixed-point one of the segment progress
#define MARQUEE_ONE 1024

//! Banner title text and placement, relative to the top left of the banner.
typedef struct {
  const char *text;
  const char *i18n_key;
  GFont font;
  GRect box;
} BannerTitle;

static bool prv_banner_title_get(const NotificationLayout *layout, BannerTitle *title) {
  const bool use_i18n = (layout->banner_attr == AttributeIdUnused) && prv_is_reminder(layout);
  /// Banner title of reminders
  const char *const reminder_str = pbl_i18n_noop("Reminder");
  title->i18n_key = use_i18n ? reminder_str : nullptr;
  title->text =
      use_i18n ? pbl_i18n_get(reminder_str, layout) : prv_get_string(layout, layout->banner_attr);
  if (!title->text) {
    return false;
  }

  const NotificationStyle *style = &s_notification_styles[prv_content_size()];
  title->font = fonts_get_system_font(style->banner_font_key);
  const int16_t font_height = fonts_get_font_height(title->font);
  // Gothic caps are centered about half the font height below the cap offset
  const int16_t cap_center_y = fonts_get_font_cap_offset(title->font) + (font_height / 2);

  KinoReel *reel = kino_layer_get_reel((KinoLayer *)&layout->icon_layer);
  const int16_t icon_w = reel ? kino_reel_get_size(reel).w : NOTIFICATION_TINY_RESOURCE_HEIGHT;
  const int16_t text_x = CARD_ICON_LEFT_PADDING + icon_w + BANNER_TITLE_LEFT_GAP;
  // Center the caps on the icon
  const int16_t icon_center_y = CARD_ICON_UPPER_PADDING + NOTIFICATION_TINY_RESOURCE_HEIGHT / 2;
  title->box = (GRect){
    .origin = {text_x, icon_center_y - cap_center_y},
    .size = {PBL_DISPLAY_WIDTH - text_x - BANNER_TITLE_RIGHT_MARGIN, font_height},
  };
  return true;
}

static void prv_banner_title_put(const NotificationLayout *layout, const BannerTitle *title) {
  if (title->i18n_key) {
    pbl_i18n_free(title->i18n_key, layout);
  }
}

//! Draws the banner title with its banner top at banner_top_y; while scrolling, it is shifted
//! left by offset (right when negative) and cut at the title box.
static void prv_draw_banner_title(const NotificationLayout *layout, GContext *ctx,
                                  int16_t banner_top_y, int16_t offset, int16_t text_w,
                                  bool scrolling) {
  BannerTitle title;
  if (!prv_banner_title_get(layout, &title)) {
    prv_banner_title_put(layout, &title);
    return;
  }

  // Keep descenders of large fonts inside the banner
  const GRect saved_clip = ctx->draw_state.clip_box;
  const GPoint origin = ctx->draw_state.drawing_box.origin;
  GRect clip = {
    .origin = {origin.x, origin.y + banner_top_y},
    .size = {PBL_DISPLAY_WIDTH, LAYOUT_BANNER_HEIGHT_RECT},
  };
  GRect box = title.box;
  box.origin.y += banner_top_y;
  // GTextOverflowModeFill ellipsizes on overflow and turns newlines into spaces, matching marquee
  if (scrolling) {
    // Scrolling text is cut at the edges of the title box, without an ellipsis
    clip.origin.x += box.origin.x;
    clip.size.w = box.size.w;
    box.origin.x -= offset;
    box.size.w = text_w;
  }
  grect_clip(&clip, &saved_clip);
  ctx->draw_state.clip_box = clip;

  graphics_context_set_text_color(
      ctx, PBL_IF_COLOR_ELSE(gcolor_legible_over(layout->colors.bg_color), GColorWhite));
  graphics_draw_text(ctx, title.text, title.font, box, GTextOverflowModeFill, GTextAlignmentLeft,
                     nullptr);

  ctx->draw_state.clip_box = saved_clip;
  prv_banner_title_put(layout, &title);
}

static bool prv_banner_is_at_rest(const NotificationLayout *layout) {
  return (layout->layout.layer.frame.origin.y == 0);
}

static void prv_marquee_stop(NotificationLayout *layout) {
  NotificationBannerMarquee *marquee = layout->banner_marquee;
  if (!marquee) {
    return;
  }
  if (marquee->timer) {
    app_timer_cancel(marquee->timer);
  }
  applib_free(marquee);
  layout->banner_marquee = nullptr;
}

//! Timing of one stretch and snap-back cycle of a title scrolling by span pixels.
typedef struct {
  uint32_t fwd_ms;
  uint32_t whip_ms;
  int16_t overshoot;
} MarqueeTiming;

static MarqueeTiming prv_marquee_timing(int16_t span) {
  return (MarqueeTiming){
    .fwd_ms = PBL_MAX(span * 22, 450),
    .whip_ms = PBL_CLAMP(span * 5 / 4, 150, 230),
    .overshoot = PBL_CLAMP(span / 32 + 2, 4, 6),
  };
}

static uint32_t prv_marquee_cycle_ms(const MarqueeTiming *timing) {
  return MARQUEE_PAUSE_START_MS + timing->fwd_ms + MARQUEE_PAUSE_END_MS + timing->whip_ms +
         MARQUEE_SETTLE_MS;
}

//! Computes the scroll at time t into a cycle and how long it holds, in ms.
static uint32_t prv_marquee_step(const MarqueeTiming *timing, int16_t span, uint32_t t,
                                 int16_t *offset, bool *scrolling) {
  *scrolling = true;
  uint32_t start;
  uint32_t end = MARQUEE_PAUSE_START_MS;
  if (t < end) {
    // Hold at the start, with the ellipsis
    *offset = 0;
    *scrolling = false;
    return end - t;
  }
  start = end;
  end += timing->fwd_ms;
  if (t < end) {
    // Stretch: quadratic ease-out, slowing down against the rising tension
    const int32_t u = ((t - start) * MARQUEE_ONE) / timing->fwd_ms;
    const int32_t inv = MARQUEE_ONE - u;
    const int32_t eased = MARQUEE_ONE - (inv * inv) / MARQUEE_ONE;
    *offset = (span * eased) / MARQUEE_ONE;
    return PBL_MIN(MARQUEE_TICK_MS, end - t);
  }
  start = end;
  end += MARQUEE_PAUSE_END_MS;
  if (t < end) {
    // Held taut at the end of the title
    *offset = span;
    return end - t;
  }
  start = end;
  end += timing->whip_ms;
  if (t < end) {
    // Let go: accelerates back past the start into a small overshoot
    const int32_t u = ((t - start) * MARQUEE_ONE) / timing->whip_ms;
    const int32_t sq = (u * u) / MARQUEE_ONE;
    *offset = span - ((span + timing->overshoot) * sq) / MARQUEE_ONE;
    return PBL_MIN(MARQUEE_TICK_MS, end - t);
  }
  start = end;
  end += MARQUEE_SETTLE_MS;
  // Settles back from the overshoot to the start without a second bounce
  const int32_t u = ((t - start) * MARQUEE_ONE) / MARQUEE_SETTLE_MS;
  const int32_t inv = MARQUEE_ONE - u;
  const int32_t sq = (inv * inv) / MARQUEE_ONE;
  *offset = -((timing->overshoot * sq + MARQUEE_ONE / 2) / MARQUEE_ONE);
  return PBL_MIN(MARQUEE_TICK_MS, end - t);
}

static void prv_marquee_cb(void *context) {
  NotificationLayout *layout = context;
  NotificationBannerMarquee *marquee = layout->banner_marquee;
  marquee->timer = nullptr;

  const MarqueeTiming timing = prv_marquee_timing(marquee->span);
  const uint32_t cycle_ms = prv_marquee_cycle_ms(&timing);
  const uint32_t max_cycles = (marquee->span > MARQUEE_LONG_SPAN_PX) ? 1 : MARQUEE_CYCLES;
  if (!prv_banner_is_at_rest(layout) || (marquee->elapsed_ms / cycle_ms >= max_cycles)) {
    // Scrolled away or done: settle on the ellipsis
    prv_marquee_stop(layout);
    layer_mark_dirty(&layout->layout.layer);
    return;
  }

  int16_t offset;
  bool scrolling;
  const uint32_t sleep_ms =
      prv_marquee_step(&timing, marquee->span, marquee->elapsed_ms % cycle_ms, &offset, &scrolling);
  if ((offset != marquee->offset) || (scrolling != marquee->scrolling)) {
    marquee->offset = offset;
    marquee->scrolling = scrolling;
    layer_mark_dirty(&layout->layout.layer);
  }
  marquee->elapsed_ms += sleep_ms;
  marquee->timer = app_timer_register(sleep_ms, prv_marquee_cb, layout);
}
#endif

bool notification_layout_has_banner_title(const LayoutLayer *layout_ref) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  return prv_has_banner_title((const NotificationLayout *)layout_ref);
#else
  return false;
#endif
}

bool notification_layout_get_banner_title_frame(const LayoutLayer *layout_ref,
                                                GRect *banner_frame_out, int16_t *splash_x_out) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  const NotificationLayout *layout = (const NotificationLayout *)layout_ref;
  BannerTitle title;
  if (!prv_banner_title_get(layout, &title)) {
    prv_banner_title_put(layout, &title);
    return false;
  }
  if (banner_frame_out) {
    *banner_frame_out = (GRect){
      .origin = {title.box.origin.x, 0},
      .size = {title.box.size.w, LAYOUT_BANNER_HEIGHT_RECT},
    };
  }
  if (splash_x_out) {
    const GSize used = graphics_text_layout_get_max_used_size(
        graphics_context_get_current_context(), title.text, title.font,
        GRect(0, 0, title.box.size.w, title.box.size.h), GTextOverflowModeFill, GTextAlignmentLeft,
        nullptr);
    const int16_t w = PBL_MIN(used.w, title.box.size.w);
    *splash_x_out = (PBL_DISPLAY_WIDTH - w) / 2;
  }
  prv_banner_title_put(layout, &title);
  return true;
#else
  return false;
#endif
}

void notification_layout_draw_banner_title_in_box(const LayoutLayer *layout_ref, GContext *ctx) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  const NotificationLayout *layout = (const NotificationLayout *)layout_ref;
  BannerTitle title;
  if (!prv_banner_title_get(layout, &title)) {
    prv_banner_title_put(layout, &title);
    return;
  }
  const GRect box = {
    .origin = {0, title.box.origin.y},
    .size = title.box.size,
  };
  graphics_context_set_text_color(
      ctx, PBL_IF_COLOR_ELSE(gcolor_legible_over(layout->colors.bg_color), GColorWhite));
  graphics_draw_text(ctx, title.text, title.font, box, GTextOverflowModeFill, GTextAlignmentLeft,
                     nullptr);
  prv_banner_title_put(layout, &title);
#endif
}

void notification_layout_start_banner_marquee(LayoutLayer *layout_ref) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  prv_marquee_stop(layout);
  if (layout->layout.mode != LayoutLayerModeCard || !prv_banner_is_at_rest(layout)) {
    return;
  }
  BannerTitle title;
  if (!prv_banner_title_get(layout, &title)) {
    prv_banner_title_put(layout, &title);
    return;
  }
  const GSize text_size = graphics_text_layout_get_max_used_size(
      graphics_context_get_current_context(), title.text, title.font,
      GRect(0, 0, INT16_MAX, title.box.size.h), GTextOverflowModeFill, GTextAlignmentLeft, nullptr);
  const int16_t span = text_size.w - title.box.size.w;
  prv_banner_title_put(layout, &title);
  if (span <= 0) {
    return;
  }
  NotificationBannerMarquee *marquee = applib_zalloc(sizeof(NotificationBannerMarquee));
  if (!marquee) {
    return;
  }
  marquee->span = span;
  marquee->text_w = text_size.w;
  layout->banner_marquee = marquee;
  marquee->timer = app_timer_register(MARQUEE_TICK_MS, prv_marquee_cb, layout);
#endif
}

void notification_layout_stop_banner_marquee(LayoutLayer *layout_ref) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  if (layout->banner_marquee) {
    prv_marquee_stop(layout);
    layer_mark_dirty(&layout->layout.layer);
  }
#endif
}

#if PBL_ROUND
//! The card's text node showing the banner name, with its box relative to the layout once the
//! card has been measured.
static GTextNodeText *prv_find_peek_name_node(const NotificationLayout *layout, GRect *box_out) {
  const char *name = prv_get_string(layout, layout->banner_attr);
  GTextNode *root = layout->view_node;
  if (!name || !root || (root->type != GTextNodeType_Vertical)) {
    return nullptr;
  }
  // The vertical container stacks its children by their measured size, margins included
  const GTextNodeContainer *container = (const GTextNodeContainer *)root;
  int16_t y = LAYOUT_TOP_BANNER_HEIGHT + root->offset.y;
  for (size_t i = 0; i < container->num_nodes; i++) {
    GTextNode *node = container->nodes[i];
    GTextNodeText *text_node = (GTextNodeText *)node;
    if ((node->type == GTextNodeType_Text) && text_node->text &&
        (strcmp(text_node->text, name) == 0)) {
      if (box_out) {
        *box_out = (GRect){
          .origin = {CARD_MARGIN + root->offset.x + node->offset.x, y + node->offset.y},
          .size = {
            PBL_DISPLAY_WIDTH - 2 * CARD_MARGIN - node->margin.w,
            node->cached_size.h - node->margin.h
          },
        };
      }
      return text_node;
    }
    y += node->cached_size.h;
  }
  return nullptr;
}
#endif

static PBL_NOINLINE void prv_card_render_internal(NotificationLayout *layout, GContext *ctx,
                                                  bool render) {
  // Both follow the selected status bar style, which can't change while a card is drawn.
  const int16_t status_bar_height = prv_notif_status_bar_height();
  const int16_t page_height = prv_get_page_height();
#if PBL_ROUND
  const int orig_clip_height = ctx->draw_state.clip_box.size.h;
  const GRect *notification_layout_frame = &layout->layout.layer.frame;
#endif

  // get layout colors and fill in the banner at the top
  if (render) {
    const LayoutColors *colors = prv_layout_get_colors((LayoutLayer *)layout);
    graphics_context_set_fill_color(ctx, colors->bg_color);

#if PBL_ROUND
    prv_hide_or_show_banner_icon(&layout->icon_layer, notification_layout_frame);
    prv_draw_banner_round(layout, ctx, notification_layout_frame, *colors);
    // work around the clip box and smaller layout_height for circular text paging
    ctx->draw_state.clip_box.size.h = PBL_MIN(ctx->draw_state.clip_box.size.h, page_height);
#else
    static const GRect banner_box = {.size = {PBL_DISPLAY_WIDTH, LAYOUT_BANNER_HEIGHT_RECT}};
    graphics_fill_rect(ctx, &banner_box);
#if NOTIFICATION_LAYOUT_BANNER_TITLE
    if (layout->banner_marquee && !prv_banner_is_at_rest(layout)) {
      // Only the card at rest at the top scrolls its title
      prv_marquee_stop(layout);
    }
    const NotificationBannerMarquee *marquee = layout->banner_marquee;
    prv_draw_banner_title(layout, ctx, 0, marquee ? marquee->offset : 0,
                          marquee ? marquee->text_w : 0, marquee && marquee->scrolling);
#endif
#endif
  }

#if PBL_ROUND
  const bool text_visible =
      (render && PBL_IN_RANGE(notification_layout_frame->origin.y,
                              TEXT_VISIBLE_LOWER_THRESHOLD(notification_layout_frame->size.h,
                                                           prv_get_swap_layer_height()),
                              TEXT_VISIBLE_UPPER_THRESHOLD));
#else
  const bool text_visible = render;
#endif
  static const GRect box = {
    .origin = {CARD_MARGIN, LAYOUT_TOP_BANNER_HEIGHT},
    .size = {PBL_DISPLAY_WIDTH - 2 * CARD_MARGIN, LAYOUT_MAX_HEIGHT},
  };
  const GRect page_frame_on_screen = {
    .origin = {0, status_bar_height},
    .size = {PBL_DISPLAY_WIDTH, page_height},
  };
  const GTextNodeDrawConfig config = {
    .page_frame = &page_frame_on_screen,
    .origin_on_screen = &page_frame_on_screen.origin,
    .content_inset = CARD_TEXT_FLOW_INSET,
    .text_flow = PBL_IF_ROUND_ELSE(true, false),
    .paging = PBL_IF_ROUND_ELSE(true, false),
  };
  graphics_context_set_text_color(ctx, system_theme_get_fg_color());
#if PBL_ROUND
  // The peek draws the name line itself while it glides into place
  GTextNodeText *hidden_node =
      layout->peek_name_hidden ? prv_find_peek_name_node(layout, nullptr) : nullptr;
  if (hidden_node) {
    hidden_node->color = system_theme_get_bg_color();
  }
#endif
  (text_visible ? graphics_text_node_draw : graphics_text_node_get_size)(
      layout->view_node, ctx, &box, &config, &layout->view_size);
#if PBL_ROUND
  if (hidden_node) {
    hidden_node->color = GColorClear;
  }
#endif

#if PBL_ROUND
  if (render) {
    // restore original clip box
    ctx->draw_state.clip_box.size.h = orig_clip_height;
  }
#endif

  layout->view_size.h += LAYOUT_TOP_BANNER_HEIGHT;

#if PBL_ROUND
  // Notification text is paged by the page height, so make full page height
  layout->view_size.h = PBL_ROUNDUP(layout->view_size.h, page_height);
  // Notifications are swapped using frame height, so last page includes additional arrow height
  layout->view_size.h += LAYOUT_ARROW_HEIGHT;
#else
  layout->view_size.h += CARD_BOTTOM_PADDING;
#endif
}

static void prv_card_render(NotificationLayout *layout, GContext *ctx, bool render) {
  if (!layout->view_node) {
    prv_init_view(layout);
  }
  prv_card_render_internal(layout, ctx, render);
}

#if PBL_ROUND
bool notification_layout_get_peek_name_box(LayoutLayer *layout_ref, GRect *box_out) {
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  // Measures the card, so its nodes have their sizes
  prv_card_render(layout, graphics_context_get_current_context(), false /* render */);
  GRect box;
  const GTextNodeText *node = prv_find_peek_name_node(layout, &box);
  // Only a single line glides into place
  if (!node || (box.size.h > (fonts_get_font_height(node->font) * 3) / 2)) {
    return false;
  }
  *box_out = box;
  return true;
}

void notification_layout_draw_peek_name(LayoutLayer *layout_ref, GContext *ctx, const GRect *box,
                                        GPoint box_on_screen, GColor color) {
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  const GTextNodeText *node = prv_find_peek_name_node(layout, nullptr);
  if (!node) {
    return;
  }
  // Laid out as the card lays it out, so it lands on the card's own pixels
  TextLayoutExtended text_layout = {
    .line_spacing_delta = node->line_spacing_delta,
  };
  const GRect page_frame = {
    .origin = {0, prv_notif_status_bar_height()},
    .size = {PBL_DISPLAY_WIDTH, prv_get_page_height()},
  };
  graphics_text_attributes_enable_screen_text_flow((TextLayout *)&text_layout,
                                                   CARD_TEXT_FLOW_INSET);
  graphics_text_attributes_enable_paging((TextLayout *)&text_layout, box_on_screen, page_frame);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, node->text, node->font, *box, node->overflow, node->alignment,
                     (TextLayout *)&text_layout);
}

void notification_layout_set_peek_name_hidden(LayoutLayer *layout_ref, bool hidden) {
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  if (layout->peek_name_hidden != hidden) {
    layout->peek_name_hidden = hidden;
    layer_mark_dirty(&layout->layout.layer);
  }
}
#endif

//////////////////////////////////////////
// LayoutLayer API
//////////////////////////////////////////

static void prv_layout_update_proc(Layer *layer, GContext *ctx) {
  NotificationLayout *layout = (NotificationLayout *)layer;
  switch (layout->layout.mode) {
    case LayoutLayerModeCard:
      prv_card_render(layout, ctx, true);
      break;
    default:
      break;
  }
}

static void prv_layout_init(NotificationLayout *layout, const LayoutLayerConfig *config);

LayoutLayer *notification_layout_create(const LayoutLayerConfig *config) {
  NotificationLayout *layout = applib_zalloc(sizeof(NotificationLayout));
  if (!layout) {
    return nullptr;
  }
  prv_layout_init(layout, config);
  return (LayoutLayer *)layout;
}

bool notification_layout_verify(bool existing_attributes[]) {
  return existing_attributes[AttributeIdTitle];
}

static void prv_layout_init_colors(NotificationLayout *notification_layout) {
  LayoutColors *colors = &notification_layout->colors;

#if PBL_BW && NOTIFICATION_LAYOUT_BANNER_TITLE
  // Solid black banner so its title stays legible
  *colors = (LayoutColors){
    .primary_color = GColorWhite,
    .secondary_color = GColorBlack,
    .bg_color = GColorBlack,
  };
#elif PBL_BW
  const bool use_alternative_design = alerts_preferences_get_notification_alternative_design();
  if (use_alternative_design) {
    *colors = (LayoutColors){
      .primary_color = GColorWhite,
      .secondary_color = GColorBlack,
      .bg_color = GColorBlack,
    };
  } else {
    *colors = (LayoutColors){
      .primary_color = GColorBlack,
      .secondary_color = GColorBlack,
      .bg_color = GColorLightGray,
    };
  }
#else
  *colors = (LayoutColors){
    .primary_color = GColorBlack,
    .secondary_color = GColorBlack,
    .bg_color = GColorLightGray,
  };
#endif

#if PBL_COLOR
  const bool is_notification =
      (notification_layout->info.item->header.type == TimelineItemTypeNotification);
  const GColor default_bg_color =
      is_notification ? DEFAULT_NOTIFICATION_COLOR : DEFAULT_REMINDER_COLOR;

  LayoutLayer *layout = &notification_layout->layout;
  colors->bg_color =
      (GColor)attribute_get_uint8(layout->attributes, AttributeIdBgColor, default_bg_color.argb);
  colors->primary_color =
      (GColor)attribute_get_uint8(layout->attributes, AttributeIdPrimaryColor, GColorBlack.argb);
#endif
}

static const LayoutColors *prv_layout_get_colors(const LayoutLayer *layout_ref) {
  return &((NotificationLayout *)layout_ref)->colors;
}

static void *prv_layout_get_context(LayoutLayer *layout) {
  NotificationLayout *notification_layout = (NotificationLayout *)layout;
  return (void *)notification_layout->info.item;
}

static GSize prv_layout_get_content_size(GContext *ctx, LayoutLayer *layout_ref) {
  NotificationLayout *layout = (NotificationLayout *)layout_ref;
  if (layout->view_size.h == 0) {
    prv_card_render(layout, graphics_context_get_current_context(), false);
  }
  return layout->view_size;
}

static void prv_layout_destroy(LayoutLayer *layout) {
  NotificationLayout *notification_layout = (NotificationLayout *)layout;
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  prv_marquee_stop(notification_layout);
#endif
  prv_destroy_view(notification_layout);
  kino_layer_deinit(&notification_layout->icon_layer);
  // Every other layout deinits its base layer before freeing (see timeline_layout_deinit);
  // skipping it leaks attached recognizers and frees a layer the touch system may still
  // reference.
  layer_deinit(&notification_layout->layout.layer);
  applib_free(notification_layout);
}

static void prv_layout_init(NotificationLayout *layout, const LayoutLayerConfig *config) {
  NotificationLayoutInfo *layout_info = config->context;
  static const LayoutLayerImpl s_layout_layer_impl = {
    .size_getter = prv_layout_get_content_size,
    .destructor = prv_layout_destroy,
#if PBL_COLOR
    .color_getter = prv_layout_get_colors,
#endif
    .context_getter = prv_layout_get_context,
  };
  // init the layout struct
  layout->layout = (LayoutLayer){
    .mode = config->mode,
    .attributes = config->attributes,
    .impl = &s_layout_layer_impl,
  };
  layout->info = *layout_info;
  prv_resolve_fields(layout);

  // init the layer in the layout
  layer_init(&layout->layout.layer, config->frame);
  layer_set_update_proc(&layout->layout.layer, prv_layout_update_proc);
#if PBL_ROUND
  layer_set_clips(&layout->layout.layer, false);
#endif

  prv_layout_init_colors(layout);

  switch (layout->layout.mode) {
    case LayoutLayerModeCard:
      prv_card_init(layout, config->attributes, config->app_id);
      break;
    default:
      break;
  }

  layer_mark_dirty(&(layout->layout.layer));
}

TimelineResourceId notification_layout_get_fallback_icon_id(TimelineItemType item_type) {
  return (item_type == TimelineItemTypeNotification) ? NOTIF_FALLBACK_ICON : REMINDER_FALLBACK_ICON;
}
