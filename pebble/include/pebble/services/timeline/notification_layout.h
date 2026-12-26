/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "item.h"
#include "layout_layer.h"
#include "timeline_layout.h"

#include <pebble/applib/app_timer.h>
#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/services/notifications/notification_conversation.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/ui/kino/layer.h>

/**
 * @defgroup services_timeline_notification_layout Notification layout
 * @ingroup services_timeline
 * @brief Layout of notifications and reminders (LayoutIdNotification, LayoutIdReminder).
 *
 * Only the card mode is rendered. The card shows a banner with the tiny icon (and, on
 * rectangular displays, a banner title naming the app, chat or sender), then the title, subtitle,
 * location, body (or a large emoji when the body is a single Jumboji, see
 * @ref services_timeline_notification_jumboji_table), an optional phone-supplied image and the
 * timestamp. The LayoutLayerConfig context must be a NotificationLayoutInfo.
 * @{
 */

//! Rectangular displays use the full-width icon+title notification banner.
#if PBL_RECT
#define NOTIFICATION_LAYOUT_BANNER_TITLE 1
#else
#define NOTIFICATION_LAYOUT_BANNER_TITLE 0
#endif
//! The banner names the person or app: in a bar on large rect displays, in the cap on round.
#define NOTIFICATION_BANNER_HAS_TITLE (NOTIFICATION_LAYOUT_BANNER_TITLE || PBL_ROUND)
//! Picks the first expression on displays with the banner title, the second otherwise.
#if NOTIFICATION_LAYOUT_BANNER_TITLE
#define NOTIFICATION_IF_BANNER_TITLE_ELSE(if_true, if_false) (if_true)
#else
#define NOTIFICATION_IF_BANNER_TITLE_ELSE(if_true, if_false) (if_false)
#endif

/**
 * @brief Banner height of notification and reminder layouts on rectangular displays, excluding
 * the status bar; the top and bottom banners have the same size.
 */
#if NOTIFICATION_LAYOUT_BANNER_TITLE
#define LAYOUT_BANNER_HEIGHT_RECT 40
#else
#define LAYOUT_BANNER_HEIGHT_RECT                                                               \
  PREFERRED_CONTENT_SIZE_SWITCH(                                                                \
      PreferredContentSizeDefault,     /* This is the same as Medium until Small is designed */ \
      /* small */ 36, /* medium */ 36, /* large */                                              \
      29, /* This is the same as Large until ExtraLarge is designed */ /* extralarge */ 29)
#endif
/** @brief Height of the top banner on round displays, including the status bar. */
#define LAYOUT_TOP_BANNER_HEIGHT_ROUND 60
/** @brief Height of the bottom banner on round displays. */
#define LAYOUT_BOTTOM_BANNER_HEIGHT_ROUND 40
/** @brief Height of the top banner, excluding the status bar. */
#define LAYOUT_TOP_BANNER_HEIGHT              \
  PBL_IF_RECT_ELSE(LAYOUT_BANNER_HEIGHT_RECT, \
                   LAYOUT_TOP_BANNER_HEIGHT_ROUND - STATUS_BAR_LAYER_HEIGHT)
/** @brief Height of the white arrow layer. */
#define LAYOUT_ARROW_HEIGHT PBL_IF_RECT_ELSE(19, 16)
/** @brief Height of the layout text region: the display minus the status bar and arrow. */
#define LAYOUT_HEIGHT (PBL_DISPLAY_HEIGHT - STATUS_BAR_LAYER_HEIGHT - LAYOUT_ARROW_HEIGHT)
/** @brief Vertical offset before the text begins. */
#define LAYOUT_BEFORE_TEXT_SPACING_Y 40
/** @brief Radius of the round banner. */
#define BANNER_CIRCLE_RADIUS 140
/** @brief Vertical origin of the round top banner circle. */
#define LAYOUT_TOP_BANNER_ORIGIN_Y \
  (LAYOUT_TOP_BANNER_HEIGHT_ROUND - (BANNER_CIRCLE_RADIUS + STATUS_BAR_LAYER_HEIGHT) - 1)
/** @brief Bottom edge of the round top banner circle at rest, relative to the layout. */
#define LAYOUT_TOP_BANNER_BOTTOM_Y (LAYOUT_TOP_BANNER_ORIGIN_Y + BANNER_CIRCLE_RADIUS)

/** @brief Largest layout origin y at which its text is considered visible. */
#define TEXT_VISIBLE_UPPER_THRESHOLD (STATUS_BAR_LAYER_HEIGHT - INTERPOLATE_MOOOK_BOUNCE_BACK - 1)
/**
 * @brief Smallest layout origin y at which its text is considered visible.
 *
 * @param h Height of the layout.
 * @param swap_h Height of the swap layer the layout is shown in.
 */
#define TEXT_VISIBLE_LOWER_THRESHOLD(h, swap_h) \
  (-(h) + (swap_h) - INTERPOLATE_MOOOK_BOUNCE_BACK - 1)

/**
 * @brief Fonts and spacing of a notification card, per content size.
 *
 * Offset and margin follow GTextNode: an offset moves an element without affecting its
 * neighbors, a margin changes its size without affecting its internal positioning. Padding is
 * extra space between an element and the next one below; upper padding is the same towards the
 * element above. New fields should be offsets or margins rather than paddings. All values are in
 * pixels.
 */
typedef struct {
  /** Font key of the banner title, on displays with the banner title. */
  const char *banner_font_key;
  /** Font key of the header. */
  const char *header_font_key;
  /** Font key of the title. */
  const char *title_font_key;
  /** Font key of the subtitle. */
  const char *subtitle_font_key;
  /** Font key of the body. */
  const char *body_font_key;
  /** Font key of the footer. */
  const char *footer_font_key;
  /** Padding of the header (app name). */
  int8_t header_padding;
  /** Additional title offset when there is a body icon. */
  int8_t title_offset_if_body_icon;
  /** Padding of the title. */
  int8_t title_padding;
  /** Line spacing delta of the title. */
  int8_t title_line_delta;
  /** Upper padding of the subtitle. */
  int8_t subtitle_upper_padding;
  /** Banner title displays: extra offset of the reminder title below the reminder timestamp. */
  int8_t reminder_title_offset;
  /** Lower padding of the subtitle. */
  int8_t subtitle_lower_padding;
  /** Line spacing delta of the subtitle. */
  int8_t subtitle_line_delta;
  /** Offset of the location. */
  int8_t location_offset;
  /** Margin of the location. */
  int8_t location_margin;
  /** Padding of the body. */
  int8_t body_padding;
  /** Line spacing delta of the body. */
  int8_t body_line_delta;
  /** Banner title displays: extra offset of a notification body below the card title, trimming font
   * leading. */
  int8_t body_offset_after_title;
  /** Banner title displays: extra offset of a notification body below the card subtitle. */
  int8_t body_offset_after_subtitle;
  /** Banner title displays: extra offset of a notification body directly below the banner. */
  int8_t body_offset_first;
  /** Offset of the large body icon, currently used by Jumboji. */
  int8_t body_icon_offset;
  /** Margin of the large body icon. */
  int8_t body_icon_margin;
  /** Upper padding of the timestamp. */
  int8_t timestamp_upper_padding;
  /** Lower padding of the timestamp. */
  int8_t timestamp_lower_padding;
} NotificationStyle;

/** @brief LayoutLayerConfig context of a notification layout. */
typedef struct {
  /** Notification or reminder shown; must outlive the layout. */
  TimelineItem *item;
  /** Whether to show how long ago the notification arrived. */
  bool show_notification_timestamp;
  /** Shown as a popup, not in the Notifications app: its phone actions all still work. */
  bool is_modal;
  /** Earlier messages of its conversation or NULL; the layout takes ownership. */
  NotificationConversation *conversation;
  /** Earlier message to open at instead of the newest, or NULL. */
  const Uuid *open_at;
} NotificationLayoutInfo;

/** @brief Running scroll of a banner title too long for the banner. */
typedef struct {
  /** Timer of the next step, nullptr once settled. */
  struct AppTimer *timer;
  /** Time into the scroll at the next step. */
  uint32_t elapsed_ms;
  /** Current scroll, in pixels. */
  int16_t offset;
  /** Largest scroll, showing the end of the title. */
  int16_t span;
  /** Width of the whole title. */
  int16_t text_w;
  /** Whether the title is in motion, drawn clipped without an ellipsis. */
  bool scrolling;
} NotificationBannerMarquee;

/** @brief A press-and-hold button under the notification text, on touch watches. */
typedef enum {
  NotificationPillNone,
  /** Reply by voice. */
  NotificationPillReply,
  /** Dismiss the notification. */
  NotificationPillDismiss,
  /** Archive the notification's chat, in place of Dismiss. */
  NotificationPillArchive,
  /** A pill on a row of its own, labelled with notification_layout_pill_action's title. */
  NotificationPillAction,
} NotificationPill;

/** @brief Most pills a notification shows. */
#define NOTIFICATION_MAX_PILLS 3

/** @brief Notification and reminder layout; can be cast to a LayoutLayer. */
typedef struct {
  /** Base layout. */
  LayoutLayer layout;
  /** Banner icon. */
  KinoLayer icon_layer;
  /** Resource of the banner icon. */
  AppResourceInfo icon_res_info;
  /** Colors. */
  LayoutColors colors;
  /** Attribute shown in the banner next to the icon, AttributeIdUnused for none. */
  AttributeId banner_attr;
  /** Attribute shown as the card title, AttributeIdUnused for none. */
  AttributeId card_title_attr;
  /** Substring inside an attribute used as the card title when set, else card_title_attr. */
  const char *card_title_text;
  /** Attribute shown as the card subtitle, AttributeIdUnused for none. */
  AttributeId card_subtitle_attr;
  /** Attribute shown as the card body, usually AttributeIdBody. */
  AttributeId card_body_attr;
  /** Item shown, copied from the config context. */
  NotificationLayoutInfo info;
  /** Large body icon; allocated separately since it is rarely used. */
  KinoLayer *detail_icon_layer;
  /** Style of the current content size. */
  const NotificationStyle *style;
  /** Root of the card view. */
  GTextNode *view_node;
  /** The earlier messages of a round conversation, squeezed above the newest one. */
  GTextNode *earlier_node;
  /** Size of the card view. */
  GSize view_size;
  /** Scroll of an overflowing banner title, allocated only while it runs. */
  NotificationBannerMarquee *banner_marquee;
#if PBL_ROUND
  /** Whether the card line naming the sender or app is hidden while the peek draws it. */
  bool peek_name_hidden;
#endif

  /** Pills shown, in order. */
  NotificationPill pills[NOTIFICATION_MAX_PILLS];
  /** Where each pill was last laid out, in layer coordinates. */
  GRect pill_rects[NOTIFICATION_MAX_PILLS];
  /** Number of pills. */
  uint8_t num_pills;
  /** Label of the NotificationPillAction pill; points into the item. */
  const char *action_label;
  /** The pill being held, or NotificationPillNone. */
  NotificationPill held_pill;
  /** How far the held pill has filled, 0 to 100. */
  uint8_t held_percent;
  /** The system's microphone and cross icons, loaded for the pills that need them. */
  struct GDrawCommandImage *mic_icon;
  GBitmap *x_icon;

  /** Number of earlier messages shown, all of info.conversation->earlier. */
  uint8_t conv_end;
  //! Set while measuring the conversation without the pills under it
  bool conv_fitting;
  /** Rect: where the card's text starts in the view. */
  int16_t conv_first_top;
  /** Rect: where the newest message starts in the view. */
  int16_t conv_newest_top;
  /** How much higher a sender line's capitals sit than the body's. */
  int16_t conv_sender_lift;
  //! The message the card opens at starts with its sender's line
  bool conv_open_sender;
  //! Top of the message the card opens at, if not the newest
  int16_t conv_open_top;
  /** Round: the whole conversation is one column, squeezed into the circle like the chat app. */
  bool conv_warp;
  /** Where each message starts and ends in the view (the newest last), for the squeeze. */
  int16_t conv_marks[2 * (NOTIFICATION_CONVERSATION_MAX_EARLIER + 1)];
  /** Where each earlier message's text starts, and its line height, for the warp. */
  int16_t conv_body_tops[NOTIFICATION_CONVERSATION_MAX_EARLIER];
  int16_t conv_line_h;
  int16_t conv_line_shift;
  bool conv_more_above;
  /** Where the round conversation rests, worked out once so it doesn't move while shown. */
  int16_t conv_rest;
  /** How far the top is cut off: room the squeezed earlier messages don't need. */
  int16_t conv_trim;
  bool conv_rest_set;
} NotificationLayout;

/** @brief Default notification background color. */
#define DEFAULT_NOTIFICATION_COLOR (GColorFolly)
/** @brief Default reminder background color. */
#define DEFAULT_REMINDER_COLOR (GColorRed)
/** @brief Icon of notifications without one. */
static const TimelineResourceId NOTIF_FALLBACK_ICON = TIMELINE_RESOURCE_NOTIFICATION_GENERIC;
/** @brief Icon of reminders without one. */
static const TimelineResourceId REMINDER_FALLBACK_ICON = TIMELINE_RESOURCE_NOTIFICATION_REMINDER;
/** @brief Height of the tiny icon in the notification banner. */
#define NOTIFICATION_TINY_RESOURCE_HEIGHT (ATTRIBUTE_ICON_TINY_SIZE_PX)
/** @brief Size of the tiny icon in the notification banner; some icons are 30 px wide. */
#define NOTIFICATION_TINY_RESOURCE_SIZE (GSize(30, NOTIFICATION_TINY_RESOURCE_HEIGHT))
#if NOTIFICATION_LAYOUT_BANNER_TITLE
/** @brief Vertical position of the banner icon within the layout, centered in the banner. */
#define CARD_ICON_UPPER_PADDING \
  ((LAYOUT_BANNER_HEIGHT_RECT - NOTIFICATION_TINY_RESOURCE_HEIGHT) / 2)
/** @brief Horizontal position of the left-aligned banner icon within the layout. */
#define CARD_ICON_LEFT_PADDING 8
/** @brief Gap between the banner icon and the banner title. */
#define BANNER_TITLE_LEFT_GAP 7
/** @brief Space right of the banner title. */
#define BANNER_TITLE_RIGHT_MARGIN 8
#else
/** @brief Space between the round banner's title and the edge of its cap. */
#define BANNER_TITLE_ROUND_INSET 6
/** @brief Gap between the banner icon and the banner title. */
#define BANNER_TITLE_LEFT_GAP    5
/**
 * @brief Vertical adjustment of the banner icon.
 *
 * Accounts for the whitespace inside the status bar below its text, so it depends on the status
 * bar font.
 */
#define NOTIFICATION_TINY_RESOURCE_VERTICAL_OFFSET                                              \
  PREFERRED_CONTENT_SIZE_SWITCH(                                                                \
      PreferredContentSizeDefault,     /* This is the same as Medium until Small is designed */ \
      /* small */ -1, /* medium */ -1, /* large */                                              \
      -2, /* This is the same as Large until ExtraLarge is designed */ /* extralarge */ -2)
/** @brief Vertical position of the banner icon within the layout. */
#define CARD_ICON_UPPER_PADDING                                          \
  ((LAYOUT_TOP_BANNER_HEIGHT - NOTIFICATION_TINY_RESOURCE_HEIGHT) / 2) + \
      NOTIFICATION_TINY_RESOURCE_VERTICAL_OFFSET
#endif

/**
 * @brief Widest image band a notification can reserve, 4:1 landscape, as a height/width ratio in
 * sixteenths. The phone clamps to the same range.
 */
#define NOTIFICATION_IMAGE_MIN_ASPECT (4)
/** @brief Tallest image band a notification can reserve, 2:3 portrait, in sixteenths. */
#define NOTIFICATION_IMAGE_MAX_ASPECT (24)

/**
 * @brief Create a notification layout.
 *
 * @param config Configuration; its context must be a NotificationLayoutInfo.
 * @return New layout, allocated on the calling task's heap.
 */
LayoutLayer *notification_layout_create(const LayoutLayerConfig *config);

/**
 * @brief Whether a notification's action is offered (menu and pills): from the Notifications app
 * an iOS notification's phone actions may be gone; an Android one acted on offers none.
 * @param item The notification.
 * @param action One of its actions.
 * @param is_modal Shown as a popup, not in the Notifications app.
 */
bool notification_action_is_offered(const TimelineItem *item, const TimelineItemAction *action,
                                    bool is_modal);

/**
 * @brief The action that archives a notification's chat: a Generic one that names the chat.
 * @param item The notification.
 * @return The action, or nullptr.
 */
TimelineItemAction *notification_layout_archive_action(const TimelineItem *item);

/**
 * @brief The action of a notification's labelled pill: Open chat for a chat, otherwise the first
 * action of its menu that no other pill does (not Dismiss, Archive, Reply, Snooze or Postpone).
 * @param item The notification.
 * @param is_modal Shown as a popup, not in the Notifications app.
 * @return The action, or nullptr when none is offered.
 */
TimelineItemAction *notification_layout_pill_action(const TimelineItem *item, bool is_modal);

/**
 * @brief Whether the card has pills on its current page, once they are shown.
 *
 * @param layout Notification layout.
 */
bool notification_layout_has_pills(const LayoutLayer *layout);

/**
 * @brief The pill under a point.
 *
 * @param layout_ref Notification layout.
 * @param point Point in the layout layer's coordinates.
 * @return The pill, or NotificationPillNone.
 */
NotificationPill notification_layout_pill_at(const LayoutLayer *layout_ref, GPoint point);

/**
 * @brief Show or hide the pills of every notification layout.
 *
 * Hidden pills take no space and can't be held; lay the cards out again after showing them.
 *
 * @param shown true to draw them.
 */
void notification_layout_set_pills_shown(bool shown);

/**
 * @brief Show a pill filling up while it is held.
 *
 * @param layout_ref Notification layout.
 * @param pill The pill held, or NotificationPillNone to empty them all.
 * @param percent How full, 0 to 100.
 */
void notification_layout_set_held_pill(LayoutLayer *layout_ref, NotificationPill pill,
                                       uint8_t percent);

/**
 * @brief Status bar mode of the notification window, from the selected status bar style.
 */
StatusBarLayerMode notification_layout_get_status_bar_mode(void);

/**
 * @brief Check the attributes of a notification or reminder.
 *
 * @param existing_attributes Array of NumAttributeIds flags, indexed by AttributeId.
 * @return true if a title is present.
 */
bool notification_layout_verify(bool existing_attributes[]);

/**
 * @brief Get the size of the image band a notification layout reserves.
 *
 * The image requester and the renderer must agree on it, so it is computed here only.
 *
 * @param layout Notification layout.
 * @param[out] size_out Size of the band.
 * @return false if the item has no image.
 */
bool notification_layout_get_image_size(const LayoutLayer *layout, GSize *size_out);

/**
 * @brief Get the icon used when an item has none.
 *
 * @param item_type Item type.
 * @return @ref NOTIF_FALLBACK_ICON for notifications, @ref REMINDER_FALLBACK_ICON otherwise.
 */
TimelineResourceId notification_layout_get_fallback_icon_id(TimelineItemType item_type);

/**
 * @brief Check whether a notification layout renders a title in its banner.
 *
 * Always false on displays without the banner title.
 *
 * @param layout Notification layout.
 * @return true if the layout shows a banner title beside its icon.
 */
bool notification_layout_has_banner_title(const LayoutLayer *layout);

/**
 * @brief Get the banner title's frame relative to the banner top and the x origin that centers it
 * on the full-screen peek splash.
 * @return true if the layout has a banner title.
 */
bool notification_layout_get_banner_title_frame(const LayoutLayer *layout, GRect *banner_frame_out,
                                                int16_t *splash_x_out);

/**
 * @brief Draw the banner title at the current drawing box origin, clipped to the caller's clip box.
 */
void notification_layout_draw_banner_title_in_box(const LayoutLayer *layout, GContext *ctx);

#if PBL_ROUND
/**
 * @brief Get the box of the round card line showing the banner name (the chat, sender or app),
 * relative to the layout.
 * @return true if the card shows the name on a single line.
 */
bool notification_layout_get_peek_name_box(LayoutLayer *layout, GRect *box_out);

/**
 * @brief Draw the card line showing the banner name as the card does, in box relative to the
 * drawing box, with the given text color.
 * @param box_on_screen Where box is on the screen, which places the round text flow.
 */
void notification_layout_draw_peek_name(LayoutLayer *layout, GContext *ctx, const GRect *box,
                                        GPoint box_on_screen, GColor color);

/**
 * @brief Hide or show the card's own line showing the banner name, while the peek draws it.
 */
void notification_layout_set_peek_name_hidden(LayoutLayer *layout, bool hidden);
#endif

/**
 * @brief Scroll a banner title that does not fit, a few times, then settle on the ellipsis.
 *
 * Only starts when the layout is at rest at the top of its parent; it stops by itself when the
 * layout moves away. Does nothing on displays without the banner title.
 *
 * @param layout Notification layout.
 */
void notification_layout_start_banner_marquee(LayoutLayer *layout);

/**
 * @brief Stop a banner title scroll and show the title with an ellipsis again.
 *
 * @param layout Notification layout.
 */
void notification_layout_stop_banner_marquee(LayoutLayer *layout);

/** @} */
