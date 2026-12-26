/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/kernel/assert.h>
#include <pbl/util/size.h>
#include <pbl/util/trig.h>

#include <apps/normal/system/settings/content_size.h>
#include <pbl_test.h>
#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/preferred_content_size.h>
#include <pebble/apps/system/timeline/peek_layer.h>
#include <pebble/graphics/animation/interpolate.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/popups/notifications/notification_window.h>
#include <pebble/popups/notifications/notifications_presented_list.h>
#include <pebble/services/timeline/notification_layout.h>
#include <popups/notifications/notification_window.h>
#include <resource/timeline_resource_ids.auto.h>

// Stubs
/////////////////////

// stubs_alerts_preferences.h intentionally omitted; see local replacements below
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <stubs_buffer.h>
#include <stubs_imaging.h>

// Local replacements for stubs_alerts_preferences.h so the notification status
// bar style is settable per test (a strong override cannot share a TU with the
// header's PBL_WEAK definition).
// A group chat's earlier messages, for the conversation cards
static const struct {
  const char *sender;
  const char *body;
} *s_test_earlier;
static int s_test_num_earlier;

//! For the folding tests: messages 1 to 8 of a chat, each card showing the three before its own
static bool s_fold_chat;

bool notification_storage_get(const Uuid *id, TimelineItem *item_out) {
  *item_out = (TimelineItem){.header.id = *id};
  return s_fold_chat;
}

bool notification_storage_get_status(const Uuid *id, uint8_t *status) {
  *status = 0;
  return s_fold_chat;
}

NotificationConversation *notification_conversation_create(const TimelineItem *newest) {
  if (s_fold_chat) {
    NotificationConversation *conversation = applib_zalloc(sizeof(*conversation));
    for (int n = PBL_MAX(newest->header.id.byte0 - 3, 1); n < newest->header.id.byte0; n++) {
      conversation->earlier[conversation->num_earlier++].id = (Uuid){.byte0 = n};
    }
    return conversation;
  }
  if (!s_test_num_earlier) {
    return nullptr;
  }
  NotificationConversation *conversation = applib_zalloc(sizeof(*conversation));
  strcpy(conversation->name, "Pebble- OED Discussion");
  strcpy(conversation->newest_sender, "Wang");
  conversation->num_earlier = s_test_num_earlier;
  for (int i = 0; i < s_test_num_earlier; i++) {
    NotificationConversationMessage *msg = &conversation->earlier[i];
    msg->timestamp = newest->header.timestamp - 60 + i;
    strcpy(msg->sender, s_test_earlier[i].sender);
    strcpy(msg->body, s_test_earlier[i].body);
  }
  return conversation;
}

static NotificationStatusBarStyle s_notification_status_bar_style =
    NotificationStatusBarStyle_Default;

NotificationStatusBarStyle alerts_preferences_get_notification_status_bar_style(void) {
  return s_notification_status_bar_style;
}

VibeScoreId alerts_preferences_get_vibe_score_for_client(VibeClient client) {
  return VibeScoreId_Invalid;
}

VibeIntensity alerts_preferences_get_vibe_intensity(void) {
  return VibeIntensityLow;
}

bool alerts_preferences_get_notification_alternative_design(void) {
  return false;
}

DndNotificationMode alerts_preferences_dnd_get_show_notifications(void) {
  return DndNotificationModeShow;
}

bool alerts_preferences_dnd_get_auto_dismiss(void) {
  return false;
}

bool alerts_preferences_get_notification_vibe_delay(void) {
  return false;
}

PreferredContentSize alerts_preferences_get_notification_content_size(void) {
  return NotificationContentSizeSystem;
}

// Fakes
/////////////////////

#include "../../fixtures/load_test_resources.h"

#include <fake_animation.h>
#include <fake_app_state.h>
#include <fake_app_timer.h>
#include <fake_content_indicator.h>
#include <fake_graphics_context.h>
#include <fake_spi_flash.h>

typedef struct NotificationWindowTestData {
  uint32_t icon_id;
  const char *app_name;
  const char *sender;
  const char *title;
  const char *subtitle;
  const char *location_name;
  const char *body;
  const char *timestamp;
  const char *reminder_timestamp;
  GColor primary_color;
  GColor background_color;
  uint8_t image_aspect;
  bool show_notification_timestamp;
  bool is_reminder;
  struct {
    AttributeList attr_list;
    TimelineItem timeline_item;
  } statics;
} NotificationWindowTestData;

static NotificationWindowTestData s_test_data;
//! Notification after the current one, peeking below it when it has an icon
static NotificationWindowTestData s_next_test_data;

void clock_get_since_time(char *buffer, int buf_size, time_t timestamp) {
  if (buffer && s_test_data.timestamp) {
    strncpy(buffer, s_test_data.timestamp, (size_t)buf_size);
    buffer[buf_size - 1] = '\0';
  }
}

void clock_get_until_time(char *buffer, int buf_size, time_t timestamp, int max_relative_hrs) {
  if (buffer && s_test_data.reminder_timestamp) {
    strncpy(buffer, s_test_data.reminder_timestamp, (size_t)buf_size);
    buffer[buf_size - 1] = '\0';
  }
}

void clock_copy_time_string(char *buffer, uint8_t buf_size) {
  if (buffer) {
    strncpy(buffer, "12:00 PM", buf_size);
    buffer[buf_size - 1] = '\0';
  }
}

//! This function overrides the implementation in swap_layer.c as a way of providing the data
//! we want to display in each notification
static LayoutLayer *prv_create_layout(NotificationWindowData *data,
                                      NotificationWindowTestData *test_data) {
  AttributeList *attr_list = &test_data->statics.attr_list;
  attribute_list_add_resource_id(attr_list, AttributeIdIconTiny, test_data->icon_id);
  if (test_data->app_name) {
    attribute_list_add_cstring(attr_list, AttributeIdAppName, test_data->app_name);
  }
  if (test_data->sender) {
    attribute_list_add_cstring(attr_list, AttributeIdSender, test_data->sender);
  }
  if (test_data->title) {
    attribute_list_add_cstring(attr_list, AttributeIdTitle, test_data->title);
  }
  if (test_data->subtitle) {
    attribute_list_add_cstring(attr_list, AttributeIdSubtitle, test_data->subtitle);
  }
  if (test_data->location_name) {
    attribute_list_add_cstring(attr_list, AttributeIdLocationName, test_data->location_name);
  }
  if (test_data->body) {
    attribute_list_add_cstring(attr_list, AttributeIdBody, test_data->body);
  }
  if (!gcolor_is_invisible(test_data->primary_color)) {
    attribute_list_add_uint8(attr_list, AttributeIdPrimaryColor, test_data->primary_color.argb);
  }
  if (!gcolor_is_invisible(test_data->background_color)) {
    attribute_list_add_uint8(attr_list, AttributeIdBgColor, test_data->background_color.argb);
  }
  if (test_data->image_aspect) {
    attribute_list_add_uint8(attr_list, AttributeIdImageAspectRatio, test_data->image_aspect);
  }

  test_data->statics.timeline_item = (TimelineItem){
    .header =
        (CommonTimelineItemHeader){
          .layout = LayoutIdNotification,
          .type = test_data->is_reminder ? TimelineItemTypeReminder : TimelineItemTypeNotification,
        },
    .attr_list = *attr_list,
  };

  TimelineItem *item = &test_data->statics.timeline_item;

  NotificationLayoutInfo layout_info = (NotificationLayoutInfo){
    .item = item,
    .show_notification_timestamp = test_data->show_notification_timestamp,
    .conversation = notification_conversation_create(item),
  };
  const LayoutLayerConfig config = {
    .frame = &data->window.layer.bounds,
    .attributes = &item->attr_list,
    .mode = LayoutLayerModeCard,
    .app_id = &data->notification_app_id,
    .context = &layout_info,
  };
  return notification_layout_create(&config);
}

//! This function overrides the implementation in notification_window.c as a way of providing the
//! data we want to display in each notification
LayoutLayer *prv_get_layout_handler(SwapLayer *swap_layer, int8_t rel_position, void *context) {
  NotificationWindowData *data = context;
  if (rel_position == 0) {
    return prv_create_layout(data, &s_test_data);
  }
  if (rel_position == 1 && s_next_test_data.icon_id) {
    return prv_create_layout(data, &s_next_test_data);
  }
  return nullptr;
}

static void prv_property_animation_grect_update(Animation *animation,
                                                const AnimationProgress progress) {
  PropertyAnimationPrivate *property_animation = (PropertyAnimationPrivate *)animation;
  if (property_animation) {
    layer_set_frame(property_animation->subject, &property_animation->values.to.grect);
  }
}

static const PropertyAnimationImplementation s_frame_layer_implementation = {
  .base.update = prv_property_animation_grect_update,
  .accessors = {
    .setter.grect = (const GRectSetter)layer_set_frame_by_value,
    .getter.grect = (const GRectGetter)layer_get_frame_by_value,
  },
};

//! Overrides the stub in stubs_animation.c to provide the proper plumbing for scrolling
PropertyAnimation *property_animation_create_layer_frame(struct Layer *layer, GRect *from_frame,
                                                         GRect *to_frame) {
  PropertyAnimationPrivate *animation = (PropertyAnimationPrivate *)property_animation_create(
      &s_frame_layer_implementation, layer, from_frame, to_frame);
  if (from_frame) {
    animation->values.from.grect = *from_frame;
    PropertyAnimationImplementation *impl =
        (PropertyAnimationImplementation *)animation->animation.implementation;
    impl->accessors.setter.grect(animation->subject, animation->values.from.grect);
  }
  if (to_frame) {
    animation->values.to.grect = *to_frame;
  }
  return (PropertyAnimation *)animation;
}

//! Overrides the stub, which drops its children: runs them to completion right away so scrolling
//! moves the next layout along with the current one
Animation *animation_spawn_create(Animation *animation_a, Animation *animation_b,
                                  Animation *animation_c, ...) {
  Animation *children[] = {animation_a, animation_b, animation_c};
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(children) && children[i]; i++) {
    fake_animation_complete(children[i]);
  }
  return animation_create();
}

// Helper Functions
/////////////////////

#include "../graphics/test_graphics.h"
#include "../graphics/util.h"

// Setup and Teardown
////////////////////////////////////

// To easily render multiple windows in a single canvas, we'll use an 8-bit bitmap for color
// displays (including round), but we can use the native format for black and white displays (1-bit)
#define CANVAS_GBITMAP_FORMAT PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBITMAP_NATIVE_FORMAT)

// Overrides same function in graphics.c; we need to do this so we can pass in the GBitmapFormat
// we need to use for the unit test output canvas instead of relying on GBITMAP_NATIVE_FORMAT, which
// wouldn't work for Spalding since it uses GBitmapFormat8BitCircular
GBitmap *graphics_capture_frame_buffer(GContext *ctx) {
  PBL_ASSERTN(ctx);
  return graphics_capture_frame_buffer_format(ctx, CANVAS_GBITMAP_FORMAT);
}

// Overrides same function in graphics.c; we need to do this so we can release the framebuffer we're
// using even though its format doesn't match GBITMAP_NATIVE_FORMAT (see comment for mocked
// graphics_capture_frame_buffer() above)
bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  PBL_ASSERTN(ctx);
  ctx->lock = false;
  framebuffer_dirty_all(graphics_context_get_framebuffer(ctx));
  return true;
}

// The drawing code captures the frame buffer through these
GBitmap *graphics_capture_frame_buffer_native(GContext *ctx) {
  return graphics_capture_frame_buffer(ctx);
}

bool graphics_release_frame_buffer_native(GContext *ctx, GBitmap *buffer) {
  return graphics_release_frame_buffer(ctx, buffer);
}

extern NotificationWindowData s_notification_window_data;
extern bool s_in_use;

PBL_TEST_SETUP(notification_window) {
  fake_app_state_init();
  fake_app_timer_init();
  load_system_resources_fixture();

  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){};
  attribute_list_destroy_list(&s_next_test_data.statics.attr_list);
  s_next_test_data = (NotificationWindowTestData){};
  s_notification_status_bar_style = NotificationStatusBarStyle_Default;
  s_test_num_earlier = 0;
  // Reset the notification window so each test gets a fresh prv_init_notification_window
  // call with the correct status-bar style.  Without this, s_in_use=true from a previous
  // test (e.g. big_bold setting LargeBold mode) would prevent re-initialization and leave
  // both the status-bar mode and swap-layer frame stale.
  s_in_use = false;
}

PBL_TEST_TEARDOWN(notification_window) {
}

// Helpers
//////////////////////

extern NotificationWindowData s_notification_window_data;

//! Static function in swap_layer.c used to scroll
void prv_attempt_scroll(SwapLayer *swap_layer, ScrollDirection direction, bool is_repeating);

static void prv_render_notification_window(unsigned int num_down_scrolls) {
  Window *window = &s_notification_window_data.window;

  // Set the window on screen so its load/appear handlers will be called
  window_set_on_screen(window, true, true);

  // Trigger a reload of the NotificationWindow's SwapLayer so it will be updated with the content
  // in s_test_data
  swap_layer_reload_data(&s_notification_window_data.swap_layer);

  // Scroll down the specified number of times
  SwapLayer *swap_layer = &s_notification_window_data.swap_layer;
  for (int i = 0; i < num_down_scrolls; i++) {
    prv_attempt_scroll(swap_layer, ScrollDirectionDown, false /* is_repeating */);
    fake_animation_complete(swap_layer->animation);
    swap_layer->animation = nullptr;
  }

  // Force the display of the action button
  layer_set_hidden(&s_notification_window_data.action_button_layer, false);

  // Render the window
  window_render(window, fake_graphics_context_get_context());
}

//! @note This must be a multiple of 8 so that we are word-aligned when using a 1-bit bitmap.
#define GRID_CELL_PADDING 8

static void prv_prepare_canvas_and_render_notification_windows(unsigned int num_down_scrolls) {
  // Initialize the notification window module before rendering anything
  notification_window_init(false /* is_modal */);

  const unsigned int num_columns = SettingsContentSizeCount;
  const unsigned int num_rows = num_down_scrolls + 1;

  const int16_t bitmap_width =
      (PBL_DISPLAY_WIDTH * num_columns) + (GRID_CELL_PADDING * (num_columns + 1));
  const int16_t bitmap_height =
      (int16_t)((num_rows == 1)
                    ? PBL_DISPLAY_HEIGHT
                    : ((PBL_DISPLAY_HEIGHT * num_rows) + (GRID_CELL_PADDING * (num_rows + 1))));
  const GSize bitmap_size = GSize(bitmap_width, bitmap_height);
  GBitmap *canvas_bitmap = gbitmap_create_blank(bitmap_size, CANVAS_GBITMAP_FORMAT);
  PBL_ASSERTN(canvas_bitmap);

  GContext *ctx = fake_graphics_context_get_context();
  ctx->dest_bitmap = *canvas_bitmap;
  // We modify the bitmap's data pointer below so save a reference to the original here
  uint8_t *saved_bitmap_addr = ctx->dest_bitmap.addr;
  const uint8_t bitdepth = gbitmap_get_bits_per_pixel(ctx->dest_bitmap.info.format);

  // Fill the bitmap with pink (on color) or white (on b&w) so it's easier to see errors
  const GColor out_of_bounds_color = PBL_IF_COLOR_ELSE(GColorShockingPink, GColorWhite);
  memset(canvas_bitmap->addr, out_of_bounds_color.argb,
         canvas_bitmap->row_size_bytes * canvas_bitmap->bounds.size.h);

  for (int settings_content_size = 0; settings_content_size < SettingsContentSizeCount;
       settings_content_size++) {
    const PreferredContentSize content_size =
        settings_content_size_to_preferred_size((SettingsContentSize)settings_content_size);
    system_theme_set_content_size(content_size);

    const int16_t x_offset =
        (int16_t)(GRID_CELL_PADDING +
                  (settings_content_size * (GRID_CELL_PADDING + PBL_DISPLAY_WIDTH)));

    for (int down_scrolls = 0; down_scrolls <= num_down_scrolls; down_scrolls++) {
      const int16_t y_offset =
          (int16_t)((num_rows == 1) ? 0
                                    : GRID_CELL_PADDING + (down_scrolls * (GRID_CELL_PADDING +
                                                                           PBL_DISPLAY_HEIGHT)));
      // Set the GContext bitmap's data pointer to the position in the larger bitmap where we
      // want to draw this particular notification window
      ctx->dest_bitmap.addr = saved_bitmap_addr + (y_offset * ctx->dest_bitmap.row_size_bytes) +
                              (x_offset * bitdepth / 8);

      prv_render_notification_window((unsigned int)down_scrolls);

      // On Round we end up drawing outside the visible screen bounds, so let's draw a circle where
      // those bounds are to help us visualize each copy of the screen
#if PBL_ROUND
      graphics_context_set_fill_color(ctx, GColorBlack);
      graphics_fill_radial(ctx, DISP_FRAME, GOvalScaleModeFitCircle, 1, 0, TRIG_MAX_ANGLE);
#endif
    }
  }

  // Restore the bitmap's original data pointer
  ctx->dest_bitmap.addr = saved_bitmap_addr;
}

// Tests
//////////////////////

PBL_TEST(notification_window, title_body) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FACEBOOK_MESSENGER,
    .title = "Henry Levak",
    .body = "Nu, Shara. Where are my designs, blat?",
    .show_notification_timestamp = true,
    .timestamp = "Just now",
    .background_color = GColorPictonBlue,
  };
  const unsigned int num_down_scrolls =
      PBL_IF_RECT_ELSE((PreferredContentSizeDefault < PreferredContentSizeLarge) ? 1 : 0, 0);
  prv_prepare_canvas_and_render_notification_windows(num_down_scrolls);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, title_subtitle_body) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GOOGLE_INBOX,
    .title = "Henry Levak",
    .subtitle = "Henry Levak sent you a 1-1 message",
    .body = "Good morning to you my friend!",
    .background_color = GColorRed,
  };
  prv_prepare_canvas_and_render_notification_windows(PBL_IF_RECT_ELSE(2, 1) /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, reminder) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_REMINDER,
    .title = "Feed Humphrey",
    .location_name = "RWC Office",
    .body = "Only the best!",
    .reminder_timestamp = "In 15 minutes",
    .is_reminder = true,
  };
  const unsigned int num_down_scrolls =
      (PreferredContentSizeDefault >= PreferredContentSizeLarge) ? 0 : 1;
  prv_prepare_canvas_and_render_notification_windows(num_down_scrolls);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, body_icon) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GOOGLE_HANGOUTS,
    .title = "Kevin Conley",
    .subtitle = (PreferredContentSizeDefault >= PreferredContentSizeLarge) ? "New mail!" : nullptr,
    .body = "❤",
    .background_color = GColorIslamicGreen,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

//! Renders the same short notification with the given status bar style. The caller checks the
//! image, as its name comes from the test function.
static void prv_render_notification_with_status_bar_style(NotificationStatusBarStyle style) {
  s_notification_status_bar_style = style;
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FACEBOOK_MESSENGER,
    .title = "Henry Levak",
    .body = "Nu, Shara. Where are my designs, blat?",
    .show_notification_timestamp = true,
    .timestamp = "Just now",
    .background_color = GColorPictonBlue,
  };
  const unsigned int num_down_scrolls =
      PBL_IF_RECT_ELSE((PreferredContentSizeDefault < PreferredContentSizeLarge) ? 1 : 0, 0);
  prv_prepare_canvas_and_render_notification_windows(num_down_scrolls);
}

PBL_TEST(notification_window, big_bold) {
  prv_render_notification_with_status_bar_style(NotificationStatusBarStyle_LargeBold);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, emoji) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FACEBOOK_MESSENGER,
    .title = "Henry 😎",
    .body = "On my way 😃👍 See you soon 🎉",
    .show_notification_timestamp = true,
    .timestamp = "Just now",
    .background_color = GColorPictonBlue,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, app_notification) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GMAIL,
    .app_name = "Gmail",
    .title = "Alex Rivera",
    .subtitle = "Weekend hike",
    .body = "Trailhead parking opens at 8am, bring extra water!",
    .show_notification_timestamp = true,
    .timestamp = "Just now",
    .background_color = GColorSunsetOrange,
  };
  prv_prepare_canvas_and_render_notification_windows(1 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, app_notification_title_is_app_name) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FLAG,
    .app_name = "Rebble",
    .title = "Rebble",
    .body = "Better notifications are now live!",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorMelon,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, title_only) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // Title-only notification with no AppName or Body promotes Title into the body slot and
  // centers the banner icon.
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .title = "Pick up groceries and renew library books before Friday",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorBlueMoon,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
#endif
}

PBL_TEST(notification_window, app_title_only) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // AppName + Title with no Body keeps AppName in the banner and promotes Title into the body
  // slot.
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .app_name = "Tasks",
    .title = "Pick up groceries and renew library books before Friday",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorBlueMoon,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
#endif
}

PBL_TEST(notification_window, long_title_with_body) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // A Title too long for the banner, with no AppName, stays whole as the card title above a
  // short Body and centers the banner icon.
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
    .title = "You tracked a 2.4 mile walk this evening",
    .body = "View",
    .show_notification_timestamp = true,
    .timestamp = "12 minutes ago",
    .background_color = GColorFolly,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
#endif
}

PBL_TEST(notification_window, messaging_dm) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .app_name = "WhatsApp",
    .title = "@143mailliw",
    .body = "This is a direct message! Name goes in the header :)",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorIslamicGreen,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, messaging_group) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_SLACK,
    .app_name = "Slack",
    .title = "Friends!",
    .subtitle = "@143mailliw",
    .body = "In group chats, the chat name goes up top.",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorLiberty,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, messaging_group_ios) {
  // iMessage group chats over ANCS: the title and the sender are the person, the subtitle is the
  // chat name
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_SMS,
    .app_name = "Messages",
    .sender = "Jordan Lee",
    .title = "Jordan Lee",
    .subtitle = "Book Club",
    .body = "Finished chapter four, ready for Thursday!",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorIslamicGreen,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, messaging_group_android) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // Android MessagingStyle over libpebble3: no AppName/Subtitle, Sender holds the conversation
  // title, and EXTRA_TITLE prefixes the sender with it.
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "Friends!",
    .title = "Friends!: @143mailliw",
    .body = "In group chats, the chat name goes up top.",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorIslamicGreen,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
#endif
}

PBL_TEST(notification_window, long_banner_title) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
    .app_name = "An Application With A Very Long Name",
    .title = "Compatibility",
    .body = "The banner title is cut off with an ellipsis.",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorPastelYellow,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, dark_banner) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
    .app_name = "Figma",
    .title = "Compatibility",
    .body = "Light text on dark banners",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorOxfordBlue,
  };
  prv_prepare_canvas_and_render_notification_windows(0 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, scroll_to_next_peek) {
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FLAG,
    .app_name = "App 1",
    .title = "Title",
    .body = "Here's an extra long message, served with a nice wrap",
    .show_notification_timestamp = true,
    .timestamp = "5 minutes ago",
    .background_color = GColorFolly,
  };
  s_next_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_EMAIL,
    .app_name = "App 2",
    .title = "Title",
    .body = "Notification body",
    .show_notification_timestamp = true,
    .timestamp = "7 minutes ago",
    .background_color = GColorMintGreen,
  };
  prv_prepare_canvas_and_render_notification_windows(2 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

// Banner title marquee and incoming animation
//////////////////////

#define STRIP_FRAME_PADDING 8

void prv_start_peek(NotificationWindowData *data, bool is_first_notification);
void prv_play_peek_layer(void *context);
void prv_peek_unfold_complete(void *context);
void prv_hide_peek_layer(void *context);
void prv_peek_anim_stopped(Animation *animation, bool finished, void *context);

#if NOTIFICATION_LAYOUT_BANNER_TITLE
static GBitmap *s_strip_bitmap;
static uint8_t *s_strip_addr;

//! Prepares a canvas holding num_frames screens side by side
static void prv_strip_create(unsigned int num_frames) {
  // 1-bit blits write whole words, which can reach past the last frame
  const int16_t word_slack = PBL_IF_COLOR_ELSE(0, 32);
  const GSize size = {
    (int16_t)(PBL_DISPLAY_WIDTH * num_frames + STRIP_FRAME_PADDING * (num_frames + 1) + word_slack),
    PBL_DISPLAY_HEIGHT,
  };
  s_strip_bitmap = gbitmap_create_blank(size, CANVAS_GBITMAP_FORMAT);
  PBL_ASSERTN(s_strip_bitmap);
  const GColor out_of_bounds_color = PBL_IF_COLOR_ELSE(GColorShockingPink, GColorWhite);
  memset(s_strip_bitmap->addr, out_of_bounds_color.argb,
         s_strip_bitmap->row_size_bytes * s_strip_bitmap->bounds.size.h);
  GContext *ctx = fake_graphics_context_get_context();
  ctx->dest_bitmap = *s_strip_bitmap;
  s_strip_addr = ctx->dest_bitmap.addr;
}

static uint8_t *prv_strip_frame_addr(unsigned int index) {
  const int16_t x = STRIP_FRAME_PADDING + index * (PBL_DISPLAY_WIDTH + STRIP_FRAME_PADDING);
  return s_strip_addr + (x * gbitmap_get_bits_per_pixel(s_strip_bitmap->info.format) / 8);
}

static void prv_strip_render(unsigned int index) {
  GContext *ctx = fake_graphics_context_get_context();
  ctx->dest_bitmap.addr = prv_strip_frame_addr(index);
  window_render(&s_notification_window_data.window, ctx);
  ctx->dest_bitmap.addr = s_strip_addr;
}

//! Whether two strip frames have the same pixels in rect
//! Number of pixels in rect that differ between strip frames a and b.
static unsigned int prv_strip_frames_diff_count(unsigned int a, unsigned int b, GRect rect) {
  const uint8_t bpp = gbitmap_get_bits_per_pixel(s_strip_bitmap->info.format);
  const uint16_t row_size = s_strip_bitmap->row_size_bytes;
  unsigned int count = 0;
  for (int y = rect.origin.y; y < grect_get_max_y(&rect); y++) {
    for (int x = rect.origin.x; x < grect_get_max_x(&rect); x++) {
      const int bit = x * bpp;
      const uint8_t mask = (uint8_t)(((1 << bpp) - 1) << (bpp == 8 ? 0 : (bit % 8)));
      const uint8_t pa = prv_strip_frame_addr(a)[y * row_size + bit / 8] & mask;
      const uint8_t pb = prv_strip_frame_addr(b)[y * row_size + bit / 8] & mask;
      if (pa != pb) {
        if (!count) {
          printf("frames %u and %u differ at (%d, %d)\n", a, b, x, y);
        }
        count++;
      }
    }
  }
  return count;
}

static bool prv_strip_frames_equal(unsigned int a, unsigned int b, GRect rect) {
  return prv_strip_frames_diff_count(a, b, rect) == 0;
}

static void prv_strip_finish(void) {
  fake_graphics_context_get_context()->dest_bitmap = *s_strip_bitmap;
}
#endif

#if NOTIFICATION_BANNER_HAS_TITLE
static NotificationLayout *prv_show_window(void) {
  notification_window_init(false /* is_modal */);
  window_set_on_screen(&s_notification_window_data.window, true, true);
  swap_layer_reload_data(&s_notification_window_data.swap_layer);
  return (NotificationLayout *)swap_layer_get_current_layout(
      &s_notification_window_data.swap_layer);
}
#endif

static const NotificationWindowTestData s_long_banner_data = {
  .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
  .app_name = "An Application With A Very Long Name",
  .title = "Compatibility",
  .body = "The banner title scrolls, then settles on an ellipsis.",
  .show_notification_timestamp = true,
  .timestamp = "Now",
  .background_color = GColorPastelYellow,
};

//! Runs the marquee timer until the condition holds, or it settles
#define MARQUEE_RUN_UNTIL(layout, cond)                                        \
  do {                                                                         \
    for (int i_ = 0; (layout)->banner_marquee && !(cond) && i_ < 1000; i_++) { \
      pbl_test_assert(app_timer_trigger((layout)->banner_marquee->timer));     \
    }                                                                          \
  } while (0)

PBL_TEST(notification_window, banner_marquee) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  s_test_data = s_long_banner_data;
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout);

  // Overflowing titles start in the initial hold, showing the ellipsis
  NotificationBannerMarquee *marquee = layout->banner_marquee;
  pbl_test_assert(marquee);
  pbl_test_assert(marquee->span > 0);
  pbl_test_assert_eq(marquee->offset, 0);
  pbl_test_assert(!marquee->scrolling);
  pbl_test_assert(fake_app_timer_is_scheduled(marquee->timer));

  prv_strip_create(6);
  prv_strip_render(0);

  // Start hold, then the stretch begins once it is over
  pbl_test_assert(app_timer_trigger(marquee->timer));
  pbl_test_assert_eq(marquee->offset, 0);
  pbl_test_assert(!marquee->scrolling);
  pbl_test_assert_eq(fake_app_timer_get_timeout(marquee->timer), 750);
  pbl_test_assert(app_timer_trigger(marquee->timer));
  pbl_test_assert_eq(marquee->offset, 0);
  pbl_test_assert(marquee->scrolling);
  pbl_test_assert_eq(fake_app_timer_get_timeout(marquee->timer), 33);

  // The stretch starts briskly and slows down against the rising tension
  pbl_test_assert(app_timer_trigger(marquee->timer));
  const int16_t first_step = marquee->offset;
  int16_t last_step = first_step;
  bool rendered_mid = false;
  while (fake_app_timer_get_timeout(marquee->timer) <= 33) {
    const int16_t prev = marquee->offset;
    pbl_test_assert(app_timer_trigger(marquee->timer));
    pbl_test_assert(marquee->offset >= prev);
    last_step = marquee->offset - prev;
    if (!rendered_mid && marquee->offset >= marquee->span / 2) {
      pbl_test_assert(marquee->offset < marquee->span);
      prv_strip_render(1);
      rendered_mid = true;
    }
  }
  pbl_test_assert(rendered_mid);
  pbl_test_assert(first_step > last_step);

  // Held taut at the end of the title
  pbl_test_assert_eq(marquee->offset, marquee->span);
  pbl_test_assert(marquee->scrolling);
  pbl_test_assert_eq(fake_app_timer_get_timeout(marquee->timer), 550);
  prv_strip_render(2);

  // Let go: whips back into a small overshoot to the right, then settles without bouncing again
  MARQUEE_RUN_UNTIL(layout, marquee->offset <= -6);
  pbl_test_assert_eq(marquee->offset, -6);
  pbl_test_assert(marquee->scrolling);
  prv_strip_render(3);

  // Settles back monotonically toward 0 without recoiling positive
  int16_t prev_settle = marquee->offset;
  while (layout->banner_marquee) {
    pbl_test_assert(app_timer_trigger(marquee->timer));
    if (layout->banner_marquee) {
      pbl_test_assert(marquee->offset >= prev_settle && marquee->offset <= 0);
      prev_settle = marquee->offset;
    }
  }
  // A second cycle of a title this long would not end in time: it settles on the ellipsis
  // without a timer
  pbl_test_assert(!s_fake_app_timer_head);
  prv_strip_render(4);
  pbl_test_assert(prv_strip_frames_equal(0, 4, DISP_FRAME));
  prv_strip_render(5);
  pbl_test_assert(prv_strip_frames_equal(0, 5, DISP_FRAME));

  prv_strip_finish();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
#endif
}

#if NOTIFICATION_BANNER_HAS_TITLE
//! Runs the marquee until it settles, returning how long it ran and how many cycles it started
static uint32_t prv_marquee_run(NotificationLayout *layout, int *cycles) {
  uint32_t total_ms = 0;
  *cycles = 0;
  for (int i = 0; layout->banner_marquee && i < 1000; i++) {
    const uint32_t timeout_ms = fake_app_timer_get_timeout(layout->banner_marquee->timer);
    total_ms += timeout_ms;
    *cycles += (timeout_ms == 750);
    pbl_test_assert(app_timer_trigger(layout->banner_marquee->timer));
  }
  pbl_test_assert(!layout->banner_marquee);
  pbl_test_assert(!s_fake_app_timer_head);
  return total_ms;
}
#endif

PBL_TEST(notification_window, banner_marquee_time_cap) {
#if NOTIFICATION_BANNER_HAS_TITLE
  // A title a little too long scrolls twice
  s_test_data = s_long_banner_data;
  s_test_data.app_name = "A Rather Long Application";
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout);
  pbl_test_assert(layout->banner_marquee);
  int cycles;
  pbl_test_assert(prv_marquee_run(layout, &cycles) <= 10100);
  pbl_test_assert_eq(cycles, 2);

  // A title too long to scroll in time is cut short
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = s_long_banner_data;
  s_test_data.app_name =
      "An Application With A Name So Very Long That Scrolling All Of It "
      "Once Takes Far Longer Than Anyone Should Have To Wait For A Banner";
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert(layout);
  pbl_test_assert(layout->banner_marquee);
  const uint32_t total_ms = prv_marquee_run(layout, &cycles);
  pbl_test_assert(total_ms > 9000 && total_ms <= 10100);
  pbl_test_assert_eq(cycles, 1);
#endif
}

PBL_TEST(notification_window, banner_marquee_fits) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  s_test_data = s_long_banner_data;
  s_test_data.app_name = "Gmail";
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout);
  // No scroll and no allocation for a title that fits
  pbl_test_assert(!layout->banner_marquee);
  pbl_test_assert(!s_fake_app_timer_head);
#endif
}

PBL_TEST(notification_window, resolve_fields) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // Android group chat with unread count in EXTRA_TITLE
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "Friends!",
    .title = "Friends! (3 messages): @143mailliw",
    .body = "See you there",
  };
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdSender);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_str_eq(layout->card_title_text, "@143mailliw");
  pbl_test_assert_eq(layout->card_subtitle_attr, AttributeIdUnused);

  // Android DM where Title == Sender
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "@143mailliw",
    .title = "@143mailliw",
    .body = "Hey!",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdSender);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert(layout->card_title_text == nullptr);

  // iOS messaging status alert where ANCS cleared Title == AppName
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .app_name = "WhatsApp",
    .body = "Checking for new messages",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);

  // Email puts Title (sender) in the banner and Subtitle (subject) as card title
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GMAIL,
    .app_name = "Gmail",
    .title = "Alex Rivera",
    .subtitle = "Weekend hike",
    .body = "Body",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdSubtitle);
  pbl_test_assert_eq(layout->card_subtitle_attr, AttributeIdUnused);

  // Email status alert without Title falls back to AppName
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GMAIL,
    .app_name = "Gmail",
    .body = "Syncing mail",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);

  // Generic app notification with Title == AppName promotes Subtitle to card title
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
    .app_name = "Rebble",
    .title = "Rebble",
    .subtitle = "Update available",
    .body = "Body",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdSubtitle);
  pbl_test_assert_eq(layout->card_subtitle_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdBody);

  // Title-only notification (no AppName, no Body) moves Title to body and leaves banner icon-only
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .title = "Pick up groceries",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdTitle);
  pbl_test_assert(!notification_layout_has_banner_title(&layout->layout));

  // Short Title with Body and no AppName goes in the banner
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .title = "Package",
    .body = "View",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdBody);

  // Long Title with Body and no AppName stays whole in the card, leaving the banner icon-only
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .title = "You tracked a 2.4 mile walk this evening",
    .body = "View",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdBody);
  pbl_test_assert(!notification_layout_has_banner_title(&layout->layout));

  // AppName + Title with no Body keeps AppName in the banner and promotes Title to body
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .app_name = "Tasks",
    .title = "Pick up groceries",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdTitle);
  pbl_test_assert(notification_layout_has_banner_title(&layout->layout));

  // AppName + Title + Subtitle with no Body promotes Subtitle to body
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
    .app_name = "Tasks",
    .title = "Errands",
    .subtitle = "Pick up groceries",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_subtitle_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdSubtitle);

  // Email with subject only (no Body) promotes subject to body
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GMAIL,
    .app_name = "Gmail",
    .title = "Devon Brooks",
    .subtitle = "Quick question",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdSubtitle);

  // AppName == Title with no Body stays in the banner
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FLAG,
    .app_name = "Rebble",
    .title = "Rebble",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdBody);

  // Whitespace-only body is treated as empty and promotes title into body
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_CONFIRMATION,
    .app_name = "Tasks",
    .title = "Water the plants",
    .body = " \t\r\n ",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdAppName);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdTitle);

  // Android DM with unread count suffix in EXTRA_TITLE dedupes against Sender
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "Alice",
    .title = "Alice (2 messages)",
    .body = "On my way",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdSender);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert(layout->card_title_text == nullptr);

  // Non-numeric parenthetical suffix is not treated as an unread count
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "Alice",
    .title = "Alice (Work)",
    .body = "On my way",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdSender);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdTitle);
  pbl_test_assert(layout->card_title_text == nullptr);

  // Android group prefix check does not strip unrelated words before ": "
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "Mom",
    .title = "Mom and Dad: Bob",
    .body = "Dinner at 7",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdSender);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdTitle);
  pbl_test_assert(layout->card_title_text == nullptr);

  // Android group chat with French spacing before colon still extracts person
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .sender = "Equipe",
    .title = "Equipe : Alice",
    .body = "Salut",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdSender);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdUnused);
  pbl_test_assert_str_eq(layout->card_title_text, "Alice");

  // iOS Phone notification with a Subtitle keeps caller in the banner instead of swapping
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_DURING_PHONE_CALL,
    .app_name = "Phone",
    .sender = "Jordan Lee",
    .title = "Jordan Lee",
    .subtitle = "Voicemail",
    .body = "0:23",
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_title_attr, AttributeIdSubtitle);

#if NOTIFICATION_IMAGE_SUPPORTED
  // Image attachment with empty caption counts as body content, keeping Title in the banner
  attribute_list_destroy_list(&s_test_data.statics.attr_list);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_WHATSAPP,
    .title = "Maya Lin",
    .image_aspect = 16,
  };
  s_in_use = false;
  layout = prv_show_window();
  pbl_test_assert_eq(layout->banner_attr, AttributeIdTitle);
  pbl_test_assert_eq(layout->card_body_attr, AttributeIdBody);
#endif
#endif
}

PBL_TEST(notification_window, banner_marquee_stops) {
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  s_test_data = s_long_banner_data;
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout && layout->banner_marquee);
  pbl_test_assert(app_timer_trigger(layout->banner_marquee->timer));
  pbl_test_assert(app_timer_trigger(layout->banner_marquee->timer));
  MARQUEE_RUN_UNTIL(layout, layout->banner_marquee->offset > 0);

  // Moving the card off its rest position stops the scroll on the next step
  GRect frame = layout->layout.layer.frame;
  frame.origin.y = -20;
  layer_set_frame(&layout->layout.layer, &frame);
  pbl_test_assert(app_timer_trigger(layout->banner_marquee->timer));
  pbl_test_assert(!layout->banner_marquee);
  pbl_test_assert(!s_fake_app_timer_head);

  // Starting away from the top does nothing
  notification_layout_start_banner_marquee(&layout->layout);
  pbl_test_assert(!layout->banner_marquee);

  // Drawing away from the top stops it too
  frame.origin.y = 0;
  layer_set_frame(&layout->layout.layer, &frame);
  notification_layout_start_banner_marquee(&layout->layout);
  pbl_test_assert(layout->banner_marquee);
  frame.origin.y = 30;
  layer_set_frame(&layout->layout.layer, &frame);
  window_render(&s_notification_window_data.window, fake_graphics_context_get_context());
  pbl_test_assert(!layout->banner_marquee);
  pbl_test_assert(!s_fake_app_timer_head);

  // Covering the window (e.g. opening the action menu) stops the scroll
  frame.origin.y = 0;
  layer_set_frame(&layout->layout.layer, &frame);
  notification_layout_start_banner_marquee(&layout->layout);
  pbl_test_assert(layout->banner_marquee);
  s_notification_window_data.window.window_handlers.disappear(&s_notification_window_data.window);
  pbl_test_assert(!layout->banner_marquee);
  pbl_test_assert(!s_fake_app_timer_head);

  // Destroying the layout cancels its timer
  frame.origin.y = 0;
  layer_set_frame(&layout->layout.layer, &frame);
  notification_layout_start_banner_marquee(&layout->layout);
  AppTimer *timer = layout->banner_marquee->timer;
  pbl_test_assert(fake_app_timer_is_scheduled(timer));
  swap_layer_reload_data(&s_notification_window_data.swap_layer);
  pbl_test_assert(!fake_app_timer_is_scheduled(timer));
#endif
}

PBL_TEST(notification_window, peek_mid_swap_hides_title) {
  NotificationWindowData *data = &s_notification_window_data;
  s_test_data = s_long_banner_data;
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout);
  Uuid *id = &s_test_data.statics.timeline_item.header.id;
  if (!notifications_presented_list_set_current(id)) {
    notifications_presented_list_add(id, NotificationMobile);
    pbl_test_assert(notifications_presented_list_set_current(id));
  }
  prv_start_peek(data, false /* is_first_notification */);
  pbl_test_assert_ptr_eq(data->peek_banner_layout, &layout->layout);

  // Replacing the notification while a peek is active detaches the peek banner title
  swap_layer_reload_data(&data->swap_layer);
  pbl_test_assert_ptr_eq(data->peek_banner_layout, nullptr);
  prv_hide_peek_layer(data);
  pbl_test_assert(layer_get_hidden(&data->peek_banner_title_layer));
  prv_peek_anim_stopped(nullptr, true /* finished */, data);
  pbl_test_assert(!data->peek_layer);
}

// Round cards name the sender in the banner cap, so the peek shows the icon alone there
#if NOTIFICATION_LAYOUT_BANNER_TITLE
PBL_TEST(notification_window, peek_unfold_title_and_vibe) {
  NotificationWindowData *data = &s_notification_window_data;
  s_test_data = s_long_banner_data;
  // Round glides only names that fit on one card line
  s_test_data.app_name = PBL_IF_ROUND_ELSE("Messages", s_test_data.app_name);
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout);
  Uuid *id = &s_test_data.statics.timeline_item.header.id;
  if (!notifications_presented_list_set_current(id)) {
    notifications_presented_list_add(id, NotificationMobile);
    pbl_test_assert(notifications_presented_list_set_current(id));
  }

  prv_start_peek(data, false /* is_first_notification */);
  data->pending_vibe = true;
  data->pending_vibe_id = *id;
  data->pending_backlight = true;

  // Before unfold starts, the banner title sits hidden below the bottom edge
  pbl_test_assert(layer_get_hidden(&data->peek_banner_title_layer));
  pbl_test_assert_eq(data->peek_banner_title_layer.frame.origin.y, PBL_DISPLAY_HEIGHT);

  // Playing the peek reveals and moook-animates the banner title alongside the unfolding icon
  prv_play_peek_layer(data);
  pbl_test_assert(!layer_get_hidden(&data->peek_banner_title_layer));
  pbl_test_assert(data->peek_animation);
  pbl_test_assert(data->pending_vibe);
  pbl_test_assert(data->pending_backlight);

  // Landing fires the delayed vibe/backlight and holds on the full icon + name before collapsing
  prv_peek_unfold_complete(data);
  pbl_test_assert(data->peek_banner_title_layer.frame.origin.y < PBL_DISPLAY_HEIGHT);
  pbl_test_assert(!data->pending_vibe);
  pbl_test_assert(!data->pending_backlight);
  pbl_test_assert(data->peek_layer);

  prv_hide_peek_layer(data);
  prv_peek_anim_stopped(nullptr, true /* finished */, data);
  pbl_test_assert(!data->peek_layer);
}

#define PEEK_NUM_MOOOK_SOFT_MID_FRAMES PBL_IF_RECT_ELSE(6, 4)

static void prv_test_peek_collapse(void) {
  NotificationWindowData *data = &s_notification_window_data;
  NotificationLayout *layout = prv_show_window();
  pbl_test_assert(layout);
  // The window tracks the shown notification in the presented list
  Uuid *id = &s_test_data.statics.timeline_item.header.id;
  if (!notifications_presented_list_set_current(id)) {
    notifications_presented_list_add(id, NotificationMobile);
    pbl_test_assert(notifications_presented_list_set_current(id));
  }
  prv_start_peek(data, false /* is_first_notification */);
  PeekLayer *peek_layer = data->peek_layer;
  pbl_test_assert(peek_layer);
  // Nothing scrolls under the peek
  pbl_test_assert(!layout->banner_marquee);

  static const unsigned int percents[] = {0, 25, 50, 75, 100};
  const unsigned int num_steps = PBL_ARRAY_SIZE(percents);
  // Unfolded splash, the collapse steps, then the card alone after the handoff
  prv_strip_create(num_steps + 2);

  KinoReel *unfold = kino_layer_get_reel(&peek_layer->kino_layer);
  layer_set_hidden((Layer *)&peek_layer->kino_layer, false);
  peek_layer->show_dot = false;
  kino_reel_set_elapsed(unfold, PEEK_LAYER_UNFOLD_DURATION);
  prv_peek_unfold_complete(data);
  prv_strip_render(0);

  Layer *swap = (Layer *)&data->swap_layer;
  const GRect peek_from = peek_layer->layer.frame;
  const GRect swap_from = swap->frame;
  const GRect title_from = data->peek_banner_title_layer.frame;
  prv_hide_peek_layer(data);
  // The fake animation jumps to the end, giving where the collapse stops
  const GRect peek_to = peek_layer->layer.frame;
  const GRect swap_to = swap->frame;
  const GRect title_to = data->peek_banner_title_layer.frame;
  const int16_t status_bar_height = data->status_layer.layer.frame.size.h;
  pbl_test_assert_eq(swap_to.origin.y, status_bar_height);
  pbl_test_assert_eq(peek_to.size.h, status_bar_height + LAYOUT_BANNER_HEIGHT_RECT);
  pbl_test_assert_eq(title_to.origin.y, status_bar_height);

  const uint32_t duration = interpolate_moook_soft_duration(PEEK_NUM_MOOOK_SOFT_MID_FRAMES);
  KinoReel *scale = kino_layer_get_reel(&peek_layer->kino_layer);
  for (unsigned int i = 0; i < num_steps; i++) {
    const int32_t normalized = (int32_t)(ANIMATION_NORMALIZED_MAX * percents[i] / 100);
    GRect peek_frame = peek_from;
    peek_frame.size.h = (int16_t)interpolate_moook_soft(
        normalized, peek_from.size.h, peek_to.size.h, PEEK_NUM_MOOOK_SOFT_MID_FRAMES);
    GRect swap_frame = swap_from;
    swap_frame.origin.y = (int16_t)interpolate_moook_soft(
        normalized, swap_from.origin.y, swap_to.origin.y, PEEK_NUM_MOOOK_SOFT_MID_FRAMES);
    GRect title_frame = title_from;
    title_frame.origin.x = (int16_t)interpolate_moook_soft(
        normalized, title_from.origin.x, title_to.origin.x, PEEK_NUM_MOOOK_SOFT_MID_FRAMES);
    title_frame.origin.y = (int16_t)interpolate_moook_soft(
        normalized, title_from.origin.y, title_to.origin.y, PEEK_NUM_MOOOK_SOFT_MID_FRAMES);
    layer_set_frame(&peek_layer->layer, &peek_frame);
    layer_set_frame(swap, &swap_frame);
    layer_set_frame(&data->peek_banner_title_layer, &title_frame);
    // The collapsing peek edge tracks the rising card banner
    pbl_test_assert_eq(peek_frame.size.h - LAYOUT_BANNER_HEIGHT_RECT, swap_frame.origin.y);
    pbl_test_assert_eq(kino_reel_get_duration(scale), duration);
    kino_reel_set_elapsed(scale, duration * percents[i] / 100);
    prv_strip_render(1 + i);
  }

  prv_peek_anim_stopped(nullptr, true /* finished */, data);
  pbl_test_assert(!data->peek_layer);
  prv_strip_render(1 + num_steps);

  // The card takes over the whole banner, icon and title, at the same pixels
  const GRect banner_box = {
    {0, status_bar_height},
    {PBL_DISPLAY_WIDTH, LAYOUT_BANNER_HEIGHT_RECT},
  };
  pbl_test_assert(prv_strip_frames_equal(num_steps, 1 + num_steps, banner_box));

  prv_strip_finish();
}

PBL_TEST(notification_window, peek_collapse) {
  s_test_data = s_long_banner_data;
  s_test_data.app_name = "Messages";
  s_test_data.background_color = GColorPictonBlue;
  prv_test_peek_collapse();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, peek_collapse_long_title) {
  s_test_data = s_long_banner_data;
  prv_test_peek_collapse();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, peek_collapse_big_bold) {
  s_notification_status_bar_style = NotificationStatusBarStyle_LargeBold;
  s_test_data = s_long_banner_data;
  s_test_data.app_name = "Messages";
  s_test_data.background_color = GColorPictonBlue;
  prv_test_peek_collapse();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
#endif

PBL_TEST(notification_window, bigger_bolder) {
  prv_render_notification_with_status_bar_style(NotificationStatusBarStyle_ExtraLargeBold);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, huge) {
  prv_render_notification_with_status_bar_style(NotificationStatusBarStyle_Huge);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, huge_paging) {
  s_notification_status_bar_style = NotificationStatusBarStyle_Huge;
  // Numbered words show at a glance if a page boundary drops or repeats a line.
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_FACEBOOK_MESSENGER,
    .title = "Henry Levak",
    .body =
        "w01 w02 w03 w04 w05 w06 w07 w08 w09 w10 w11 w12 w13 w14 w15 w16 w17 w18 w19 w20 "
        "w21 w22 w23 w24 w25 w26 w27 w28 w29 w30 w31 w32 w33 w34 w35 w36 w37 w38 w39 w40 "
        "w41 w42 w43 w44 w45 w46 w47 w48 w49 w50 w51 w52 w53 w54 w55 w56 w57 w58 w59 w60 "
        "w61 w62 w63 w64 w65 w66 w67 w68 w69 w70 w71 w72 w73 w74 w75 w76 w77 w78 w79 w80",
    .show_notification_timestamp = true,
    .timestamp = "Just now",
    .background_color = GColorPictonBlue,
  };
  prv_prepare_canvas_and_render_notification_windows(2 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, conversation_opens_at_newest) {
  // A chat card opens with its newest message at the bottom and the chat above it
  static const struct {
    const char *sender;
    const char *body;
  } earlier[] = {
    {"Rachel",
     "It is a little bit expensive, so we suggest using the G5.5 with a FPC touch sensor."},
    {"Li", "Need to discuss with the touch ic vendor"},
  };
  s_test_earlier = (void *)earlier;
  s_test_num_earlier = sizeof(earlier) / sizeof(earlier[0]);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_SMS,
    .app_name = "WeChat",
    .sender = "Pebble- OED Discussion",
    .title = "Pebble- OED Discussion",
    .body = "10 mA is enough.",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorPictonBlue,
  };
  prv_prepare_canvas_and_render_notification_windows(1 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, conversation_overflow_descenders) {
  // The chat above starts on a whole line under the arrow: no cut line or descenders show
  static const struct {
    const char *sender;
    const char *body;
  } earlier[] = {
    {"Thomas", "Happy holidays, enjoy the trip!"},
    {"Jo", "Typing quietly by the pool, jelly in hand"},
    {"Abe", "Yep, going jogging at 9, joining?"},
    {"Thomas", "Sorry, plenty going on: gym, yoga, piggyback jog, guitar gig"},
  };
  s_test_earlier = (void *)earlier;
  s_test_num_earlier = sizeof(earlier) / sizeof(earlier[0]);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_SMS,
    .app_name = "WeChat",
    .sender = "Pebble- OED Discussion",
    .title = "Pebble- OED Discussion",
    .body = "Yup",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorPictonBlue,
  };
  prv_prepare_canvas_and_render_notification_windows(1 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, conversation_long_newest) {
  // A newest message taller than the page opens at its top, below the arrow
  static const struct {
    const char *sender;
    const char *body;
  } earlier[] = {
    {"Thomas", "Haha"},
  };
  s_test_earlier = (void *)earlier;
  s_test_num_earlier = sizeof(earlier) / sizeof(earlier[0]);
  s_test_data = (NotificationWindowTestData){
    .icon_id = TIMELINE_RESOURCE_GENERIC_SMS,
    .app_name = "WeChat",
    .sender = "Pebble- OED Discussion",
    .title = "Pebble- OED Discussion",
    .body =
        "Also: Sam is bringing the speakers, so we don't need to rent any, and Jo will pick up "
        "the cake from the bakery on Main Street around 6. Can you grab ice on the way?",
    .show_notification_timestamp = true,
    .timestamp = "Now",
    .background_color = GColorPictonBlue,
  };
  prv_prepare_canvas_and_render_notification_windows(1 /* num_down_scrolls */);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(notification_window, fold_keeps_one_card_for_older_messages) {
  s_notification_window_data = (NotificationWindowData){};
  notifications_presented_list_init();
  for (int n = 4; n <= 6; n++) {
    notifications_presented_list_add(&(Uuid){.byte0 = n}, NotificationMobile);
  }
  s_fold_chat = true;
  s_in_use = true;
  app_notification_window_add_new_notification_by_id(&(Uuid){.byte0 = 7});
  s_in_use = false;
  s_fold_chat = false;
  // 7 shows 4 to 6. 3 is the newest message that lost its place, and its card shows 1 and 2.
  pbl_test_assert_eq(notifications_presented_list_count(), 2);
  pbl_test_assert_eq(notifications_presented_list_first()->byte0, 7);
  pbl_test_assert(notifications_presented_list_relative(&(Uuid){.byte0 = 3}, 0));
  notifications_presented_list_deinit(nullptr, nullptr);
}
