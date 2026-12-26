/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "notification_window.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/session.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/testing.h>
#include <pbl/util/units.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/ui/vibes.h>
#include <pebble/apps/system/timeline/peek_layer.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/action_menu_window.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/popups/notifications/notification_window.h>
#include <pebble/popups/notifications/notifications_presented_list.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/app_session.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/imaging.h>
#include <pebble/services/light.h>
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/notifications/alerts_preferences.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/notifications/alerts_private.h>
#include <pebble/services/notifications/ancs/ancs_filtering.h>
#include <pebble/services/notifications/do_not_disturb.h>
#include <pebble/services/notifications/notification_image.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notification_types.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/actions_endpoint.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/notification_layout.h>
#include <pebble/services/timeline/swap_layer.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/services/timeline/timeline_actions.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/services/vibes/vibe_client.h>
#include <pebble/services/vibes/vibe_score.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/action_button.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/dialogs/dialog.h>
#include <pebble/ui/dialogs/expandable_dialog.h>
#include <pebble/ui/dialogs/simple_dialog.h>
#include <pebble/ui/modals/modal_manager.h>
#include <pebble/ui/preferred_durations.h>
#include <pebble/ui/system_ui.h>
#include <pebble/ui/ui.h>
#include <pebble/ui/window_manager.h>
#include <resource/resource_ids.auto.h>

PBL_LOG_MODULE_DECLARE(service_alerts, CONFIG_SERVICE_ALERTS_LOG_LEVEL);

#define NOTIFICATION_PRIORITY (ModalPriorityNotification)

#define NUM_MOOOK_SOFT_MID_FRAMES     PBL_IF_RECT_ELSE(6, 4)
#define NUM_MOOOK_TITLE_IN_MID_FRAMES 2

#define FIRST_PEEK_DELAY   PBL_IF_RECT_ELSE(500, 200)
#define PEEK_LAYER_HOLD_MS 250

// pop timer for window. Refreshed during any point of activity (button clicks)
static const unsigned int QUICK_DND_HOLD_MS = 800;

PBL_T_STATIC NotificationWindowData s_notification_window_data;

PBL_T_STATIC bool s_in_use = false;
struct pbl_mutex s_notification_window_mutex;

static bool prv_should_provide_action_menu_for_item(NotificationWindowData *data,
                                                    const TimelineItem *item);

static void prv_handle_notification_removed_common(Uuid *, NotificationType);

static bool prv_should_pop_due_to_inactivity(void);

static void prv_do_notification_vibe(NotificationWindowData *data, Uuid *id);
#ifdef CONFIG_TOUCH
static void prv_stop_hold(NotificationWindowData *data);
#endif

/////////////////////
// Helpers
/////////////////////

static void prv_log_notification_vibe(const char *event, const Uuid *id) {
  if (!PBL_SHOULD_LOG(LOG_LEVEL_DEBUG)) {
    return;
  }
  char id_str[UUID_STRING_BUFFER_LENGTH];
  uuid_to_string(id, id_str);
  PBL_LOG_DBG("Notification vibe %s: %s", id_str, event);
}

static AlertType prv_alert_type_for_notification_type(NotificationType type) {
  switch (type) {
    case NotificationMobile:
      return AlertMobile;
    case NotificationPhoneCall:
      return AlertPhoneCall;
    case NotificationOther:
      return AlertOther;
    case NotificationReminder:
      return AlertReminder;
    default:
      return AlertInvalid;
  }
}

static void prv_toggle_dnd_from_back_click(ClickRecognizerRef recognizer, void *data) {
  do_not_disturb_manual_toggle_with_dialog();
}

static void prv_toggle_dnd_from_action_menu(ActionMenu *action_menu, const ActionMenuItem *item,
                                            void *context) {
  // This function handles first-time use tutorial logic
  do_not_disturb_toggle_manually_enabled(ManualDNDFirstUseSourceActionMenu);
}

static TimelineItem *prv_get_current_notification(NotificationWindowData *data) {
  if (!notifications_presented_list_current()) {
    return nullptr;
  }

  LayoutLayer *current = swap_layer_get_current_layout(&data->swap_layer);
  if (!current) {
    return nullptr;
  }

  TimelineItem *item = (TimelineItem *)layout_get_context(current);
  return item;
}

static void prv_draw_dnd_icon(struct Layer *layer, GContext *ctx) {
  if (!s_in_use) {
    return;
  }

  NotificationWindowData *data = &s_notification_window_data;
  if (!data->dnd_icon_visible) {
    return;
  }

  graphics_context_set_tint_color(ctx, status_bar_layer_get_foreground_color(&data->status_layer));
  graphics_context_set_compositing_mode(ctx, GCompOpTint);
  graphics_draw_bitmap_in_rect(ctx, &data->dnd_icon, &data->dnd_icon.bounds);
}

static void prv_update_status_layer(NotificationWindowData *data) {
  const int notif_count = notifications_presented_list_count();
  if (notif_count <= 1) {
    // if less than one notification, clear the status bar info
    status_bar_layer_reset_info(&data->status_layer);
  } else {
    // if more than one, then show the current index in relation to the total number
    status_bar_layer_set_info_progress(&data->status_layer,
                                       notifications_presented_list_current_idx() + 1, notif_count);
  }
}

static void prv_cleanup_timer(EventedTimerID *timer_id) {
  if (*timer_id != EVENTED_TIMER_INVALID_ID) {
    evented_timer_cancel(*timer_id);
    *timer_id = EVENTED_TIMER_INVALID_ID;
  }
}

static void prv_cancel_reminder_watchdog(NotificationWindowData *data) {
  pbl_wallclock_work_stop(&data->reminder_watchdog);
}

static void prv_cleanup_timers(NotificationWindowData *data) {
  prv_cleanup_timer(&data->pop_timer_id);
  prv_cancel_reminder_watchdog(data);
  prv_cleanup_timer(&data->peek_layer_timer);
#ifdef CONFIG_TOUCH
  prv_cleanup_timer(&data->pill_hold_timer);
#endif
}

static void prv_pop_notification_window(NotificationWindowData *data) {
  if (data->window_frozen || !s_in_use) {
    return;
  }

  // This calls through to our window_unload() callback, which cancels our timer and clears s_in_use
  window_stack_remove(&data->window, true /* animated */);
}

static int prv_reminders_on_top_comparator(void *a, void *b) {
  NotifList *notif_a = (NotifList *)a;
  NotifList *notif_b = (NotifList *)b;
  NotificationType type_a = notif_a->notif.type;
  NotificationType type_b = notif_b->notif.type;

  // Reminders come first, then everything else. More recent reminders should appear before older
  // reminders and more recent notifications should appear before older notifications
  if (type_b == NotificationReminder) {
    return 1;
  } else if (type_b != NotificationReminder && type_a != NotificationReminder) {
    return 1;
  } else {
    return -1;
  }
}

static void prv_notification_window_add_notification(Uuid *id, NotificationType type) {
  if (do_not_disturb_is_active()) {
    notifications_presented_list_add_sorted(id, type, prv_reminders_on_top_comparator, false);
  } else {
    notifications_presented_list_add(id, type);
  }
}

static void prv_reload_swap_layer(NotificationWindowData *data) {
#ifdef CONFIG_TOUCH
  prv_stop_hold(data);
#endif
  // If the action menu is on the screen, then don't reload the swap layer.
  // The action menu's context is just a pointer to the swap layer's layout layer's context.
  // Reloading the swap layer will give the action menu a bogus timeline item pointer.
  // Also if the action menu is up, we don't need to reload the swap layer until the
  // notification window appears again
  if (data->action_menu && window_is_loaded((Window *)data->action_menu)) {
    data->notifications_modified = true;
  } else {
    swap_layer_reload_data(&data->swap_layer);
  }
}

/////////////////////
// Dismiss All
/////////////////////

static void prv_handle_dismiss_all_complete(bool succeeded, void *cb_data) {
  NotificationWindowData *window_data = (NotificationWindowData *)cb_data;
  window_data->window_frozen = false;
  if (s_in_use && succeeded) {
    prv_pop_notification_window(window_data);
  }
}

static void prv_dismiss_all(void *data, ActionMenu *action_menu) {
  NotificationWindowData *window_data = (NotificationWindowData *)data;

  const int num_notifications = notifications_presented_list_count();
  if (num_notifications == 0) {
    return;
  }

  Uuid *first_id = notifications_presented_list_first();

  NotificationInfo *notif_list = pbl_malloc_check(sizeof(NotificationInfo) * num_notifications);

  for (int i = 0; i < num_notifications; i++) {
    Uuid *id = notifications_presented_list_relative(first_id, i);
    memcpy(&notif_list[i].id, id, sizeof(Uuid));
    notif_list[i].type = notifications_presented_list_get_type(id);
  }

  PBL_LOG_DBG("Dismissing %d notifications", num_notifications);
  window_data->window_frozen = true;
  timeline_actions_dismiss_all(notif_list, num_notifications, action_menu,
                               prv_handle_dismiss_all_complete, data);

  pbl_free(notif_list);
}

static void prv_dismiss_all_action_cb(ActionMenu *action_menu, const ActionMenuItem *item,
                                      void *context) {
  NotificationWindowData *window_data = (NotificationWindowData *)item->action_data;
  prv_dismiss_all(window_data, action_menu);
}

static int64_t prv_interpolate_moook_peek_animation(int32_t normalized, int64_t from, int64_t to) {
  return interpolate_moook_soft(normalized, from, to, NUM_MOOOK_SOFT_MID_FRAMES);
}

static int64_t prv_interpolate_moook_title_in(int32_t normalized, int64_t from, int64_t to) {
  return interpolate_moook_soft(normalized, from, to, NUM_MOOOK_TITLE_IN_MID_FRAMES);
}

// scroll = true, then scroll the layer up dy
// scroll = false, then shrink the layer's size by dy
static Animation *prv_create_anim_frame(Layer *layer, int16_t dy, bool scroll) {
  GRect *start = &layer->frame;
  GRect stop = *start;
  if (scroll) {
    stop.origin.y += dy;
  } else {
    stop.size.h += dy;
  }

  PropertyAnimation *prop_anim = property_animation_create_layer_frame(layer, start, &stop);
  Animation *animation = property_animation_get_animation(prop_anim);
  animation_set_duration(animation, interpolate_moook_soft_duration(NUM_MOOOK_SOFT_MID_FRAMES));
  animation_set_custom_interpolation(animation, prv_interpolate_moook_peek_animation);
  return animation;
}

/////////////////////
// Peek Layer
/////////////////////
#if PBL_ROUND
//! Room below the card line's text for descenders
#define PEEK_NAME_DESCENT_PX 8

//! Draws the name passing from the peek into the card: legible over the peek above its collapsing
//! edge, in the card's text color below it, where the card shows.
static void prv_draw_peek_name(NotificationWindowData *data, Layer *layer, LayoutLayer *layout,
                               GContext *ctx) {
  const GRect box = {.size = layer->bounds.size};
  const GPoint on_screen = layer->frame.origin;
  const GRect *peek_frame = &data->peek_layer->layer.frame;
  const int16_t edge_y =
      PBL_CLAMP(peek_frame->origin.y + peek_frame->size.h - on_screen.y, 0, box.size.h);
  const GRect saved_clip = ctx->draw_state.clip_box;
  const GPoint origin = ctx->draw_state.drawing_box.origin;
  const GRect parts[] = {
    {{origin.x, origin.y}, {box.size.w, edge_y}},
    {{origin.x, origin.y + edge_y}, {box.size.w, box.size.h - edge_y}},
  };
  const GColor colors[] = {
    gcolor_legible_over(layout_get_notification_colors(layout)->bg_color),
    system_theme_get_fg_color(),
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(parts); i++) {
    GRect clip = parts[i];
    grect_clip(&clip, &saved_clip);
    ctx->draw_state.clip_box = clip;
    notification_layout_draw_peek_name(layout, ctx, &box, on_screen, colors[i]);
  }
  ctx->draw_state.clip_box = saved_clip;
}

//! Places the name for the card's current position, see prv_hide_peek_layer.
PBL_T_STATIC void prv_peek_name_follow_card(Animation *animation,
                                            const AnimationProgress progress) {
  NotificationWindowData *data = &s_notification_window_data;
  GRect frame = data->peek_banner_title_layer.frame;
  frame.origin.y = PBL_MIN(data->peek_name_splash_y,
                           data->swap_layer.layer.frame.origin.y + data->peek_name_line_y);
  layer_set_frame(&data->peek_banner_title_layer, &frame);
}
#endif

//! Draws the banner title inside peek_banner_title_layer, which animates from centered below the
//! large peek icon up into the card's banner on rect, and into the card line naming the sender or
//! app on round.
static void prv_peek_banner_title_update_proc(Layer *layer, GContext *ctx) {
  NotificationWindowData *data = &s_notification_window_data;
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  if (!layout || (layout != data->peek_banner_layout) || !layer->parent) {
    return;
  }
#if PBL_ROUND
  prv_draw_peek_name(data, layer, layout, ctx);
#else
  notification_layout_draw_banner_title_in_box(layout, ctx);
#endif
}

//! Splash-centered and final banner frames for peek_banner_title_layer.
static bool prv_get_peek_banner_title_frames(const NotificationWindowData *data,
                                             LayoutLayer *layout, GRect *splash_frame_out,
                                             GRect *banner_frame_out) {
  const int16_t status_bar_height = data->status_layer.layer.frame.size.h;
  GRect banner_frame;
  int16_t splash_x = 0;
#if PBL_ROUND
  // Lands on the card line, where the card is once the peek has collapsed
  if (!notification_layout_get_peek_name_box(layout, &banner_frame)) {
    return false;
  }
  banner_frame.origin.y += status_bar_height;
  banner_frame.size.h += PEEK_NAME_DESCENT_PX;
  splash_x = banner_frame.origin.x;
#else
  if (!notification_layout_get_banner_title_frame(layout, &banner_frame, &splash_x)) {
    return false;
  }
  banner_frame.origin.y = status_bar_height;
#endif
  if (banner_frame_out) {
    *banner_frame_out = banner_frame;
  }
  if (splash_frame_out) {
    const int16_t window_h = data->window.layer.bounds.size.h;
    const int16_t splash_y = (window_h / 2) + PEEK_LAYER_ICON_OFFSET_Y + 44;
    *splash_frame_out = (GRect){
      .origin = {splash_x, splash_y},
      .size = banner_frame.size,
    };
  }
  return true;
}

static void prv_destroy_peek_layer(NotificationWindowData *data) {
  if (!data->peek_layer) {
    return;
  }
#if PBL_ROUND
  if (data->peek_banner_layout) {
    notification_layout_set_peek_name_hidden(data->peek_banner_layout, false);
  }
#endif
  data->peek_banner_layout = nullptr;
  layer_deinit(&data->peek_banner_title_layer);
  peek_layer_destroy(data->peek_layer);
  data->peek_layer = nullptr;
}

static void prv_start_banner_marquee(NotificationWindowData *data) {
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  if (layout) {
    notification_layout_start_banner_marquee(layout);
  }
}

static void prv_trigger_pending_vibe_and_backlight(NotificationWindowData *data,
                                                   const char *event) {
  if (data->pending_vibe) {
    prv_log_notification_vibe(event, &data->pending_vibe_id);
    data->pending_vibe = false;
    prv_do_notification_vibe(data, &data->pending_vibe_id);
  }
  if (data->pending_backlight) {
    data->pending_backlight = false;
    if (!data->color_preempted) {
      data->color_preempted = true;
      light_system_color_request();
    }
    light_enable_interaction();
  }
}

PBL_T_STATIC void prv_peek_anim_stopped(Animation *animation, bool finished, void *context) {
  NotificationWindowData *data = context;
  data->first_notif_loaded = true;
  data->peek_animation = nullptr;
  prv_destroy_peek_layer(data);
  if (finished) {
    // The card now shows its own banner title at the same pixels the peek layer drew it
    prv_start_banner_marquee(data);
  }
  TimelineItem *item = prv_get_current_notification(data);
  layer_set_hidden((Layer *)&data->action_button_layer,
                   !prv_should_provide_action_menu_for_item(data, item));

  // Fallback: if a pending vibe/backlight wasn't triggered earlier (e.g., a new
  // notification arrived before this callback), trigger it now
  prv_trigger_pending_vibe_and_backlight(data, finished ? "peek finished" : "peek interrupted");
}

PBL_T_STATIC void prv_hide_peek_layer(void *context) {
  NotificationWindowData *data = context;

  // Execute pending vibration and backlight if not already fired at unfold completion
  prv_trigger_pending_vibe_and_backlight(data, "peek reveal");

  animation_unschedule(data->peek_animation);
  data->peek_animation = nullptr;

  // get the frame of the swap_layer and set its destination
  const GRect *swap_frame = &data->swap_layer.layer.frame;
  const int16_t status_bar_height = data->status_layer.layer.frame.size.h;
  int16_t swap_frame_animation_dy = status_bar_height - swap_frame->origin.y;

  // duration of animation of both peek layer and swap layer moving up to the top
  int16_t peek_frame_animation_dy = swap_frame_animation_dy;
#if PBL_ROUND
  // The peek circle is bottom-aligned in the peek layer, so shrink the layer until the circle
  // ends exactly on the card's banner circle
  const int16_t peek_final_h = status_bar_height + LAYOUT_TOP_BANNER_BOTTOM_Y;
  peek_frame_animation_dy = peek_final_h - data->peek_layer->layer.frame.size.h;
#endif
  Animation *peek_up =
      prv_create_anim_frame((Layer *)data->peek_layer, peek_frame_animation_dy, false /* scroll */);
  Animation *swap_up =
      prv_create_anim_frame((Layer *)&data->swap_layer, swap_frame_animation_dy, true /* scroll */);
  Animation *title_anim = nullptr;
  LayoutLayer *current_layout = swap_layer_get_current_layout(&data->swap_layer);
  GRect title_banner_frame;
  const bool has_banner_title =
      current_layout && (current_layout == data->peek_banner_layout) &&
      prv_get_peek_banner_title_frames(data, current_layout, nullptr, &title_banner_frame);
  if (has_banner_title) {
    // Ensure the title is at its splash frame if collapse started early, then glide into banner
    GRect splash_frame;
    prv_get_peek_banner_title_frames(data, current_layout, &splash_frame, nullptr);
    layer_set_frame(&data->peek_banner_title_layer, &splash_frame);
    layer_set_hidden(&data->peek_banner_title_layer, false);
#if PBL_ROUND
    // The card picks the name up: it waits on the splash, clear of the shrinking icon, until its
    // line in the rising card reaches it, then rides up with the card
    data->peek_name_splash_y = splash_frame.origin.y;
    data->peek_name_line_y = title_banner_frame.origin.y - status_bar_height;
    static const AnimationImplementation s_follow_card_impl = {
      .update = prv_peek_name_follow_card,
    };
    title_anim = animation_create();
    animation_set_implementation(title_anim, &s_follow_card_impl);
#else
    PropertyAnimation *title_prop = property_animation_create_layer_frame(
        &data->peek_banner_title_layer, &data->peek_banner_title_layer.frame, &title_banner_frame);
    title_anim = property_animation_get_animation(title_prop);
    animation_set_custom_interpolation(title_anim, prv_interpolate_moook_peek_animation);
#endif
    animation_set_duration(title_anim, interpolate_moook_soft_duration(NUM_MOOOK_SOFT_MID_FRAMES));
  }
  Animation *spawn = animation_spawn_create(peek_up, swap_up, title_anim, nullptr);
  AnimationHandlers anim_handlers = {
    .started = nullptr,
    .stopped = prv_peek_anim_stopped,
  };
  animation_set_handlers(spawn, anim_handlers, data);

  // move the icon to where it should be in the swap_layer's notification_layout
  PeekLayer *peek_layer = data->peek_layer;
  GRect frame = peek_layer->layer.frame;
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  frame.origin.x = has_banner_title
                       ? CARD_ICON_LEFT_PADDING
                       : ((frame.size.w / 2) - (NOTIFICATION_TINY_RESOURCE_SIZE.w / 2));
#else
  frame.origin.x = (frame.size.w / 2) - (NOTIFICATION_TINY_RESOURCE_SIZE.w / 2);
#endif
  frame.origin.y = CARD_ICON_UPPER_PADDING + status_bar_height;
  frame.size = NOTIFICATION_TINY_RESOURCE_SIZE;
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // The card left-aligns its icon when a banner title is present, so land on the icon's width
  // while keeping the full banner icon height so shorter icons stay vertically centered.
  if (has_banner_title) {
    NotificationLayout *notif_layout = (NotificationLayout *)current_layout;
    KinoReel *icon_reel = kino_layer_get_reel(&notif_layout->icon_layer);
    if (icon_reel) {
      frame.size.w = kino_reel_get_size(icon_reel).w;
    }
  }
#endif

  const bool align_in_frame = true;
  peek_layer_set_scale_to_image(peek_layer, &data->peek_icon_info, TimelineResourceSizeTiny, frame,
                                align_in_frame);
  // Settle the icon together with the collapsing banner
  peek_layer_set_duration(peek_layer, interpolate_moook_soft_duration(NUM_MOOOK_SOFT_MID_FRAMES));

  // set peek_layer clips to true so I can resize the peek_layer's background
  layer_set_clips(&peek_layer->layer, true);

  peek_layer_play(peek_layer);
  data->peek_animation = spawn;
  animation_schedule(spawn);
}

PBL_T_STATIC void prv_peek_unfold_complete(void *context) {
  NotificationWindowData *data = context;
  data->peek_layer_timer = EVENTED_TIMER_INVALID_ID;
  animation_unschedule(data->peek_animation);
  data->peek_animation = nullptr;

  LayoutLayer *current_layout = swap_layer_get_current_layout(&data->swap_layer);
  GRect splash_frame;
  const bool has_banner_title =
      current_layout && (current_layout == data->peek_banner_layout) &&
      prv_get_peek_banner_title_frames(data, current_layout, &splash_frame, nullptr);
  if (has_banner_title) {
    layer_set_frame(&data->peek_banner_title_layer, &splash_frame);
    layer_set_hidden(&data->peek_banner_title_layer, false);
  }

  // Fire delayed vibe/backlight right as the full icon and name land on screen
  prv_trigger_pending_vibe_and_backlight(data, "peek unfolded");

  if (has_banner_title) {
    // Hold the full-screen icon + name briefly so the user can read who it's from
    data->peek_layer_timer = evented_timer_register_or_reschedule(
        data->peek_layer_timer, PEEK_LAYER_HOLD_MS, prv_hide_peek_layer, data);
  } else {
    prv_hide_peek_layer(data);
  }
}

PBL_T_STATIC void prv_play_peek_layer(void *context) {
  NotificationWindowData *data = context;
  // play the peek layer unfold sequence
  peek_layer_play(data->peek_layer);
  LayoutLayer *current_layout = swap_layer_get_current_layout(&data->swap_layer);
  GRect splash_frame;
  const bool has_banner_title =
      current_layout && (current_layout == data->peek_banner_layout) &&
      prv_get_peek_banner_title_frames(data, current_layout, &splash_frame, nullptr);
  if (has_banner_title) {
    // Rise from the bottom edge in sync with the unfolding icon with a crisp moook_soft bounce
    layer_set_hidden(&data->peek_banner_title_layer, false);
    PropertyAnimation *prop_anim = property_animation_create_layer_frame(
        &data->peek_banner_title_layer, &data->peek_banner_title_layer.frame, &splash_frame);
    Animation *title_anim = property_animation_get_animation(prop_anim);
    animation_set_duration(title_anim,
                           interpolate_moook_soft_duration(NUM_MOOOK_TITLE_IN_MID_FRAMES));
    animation_set_custom_interpolation(title_anim, prv_interpolate_moook_title_in);
    data->peek_animation = title_anim;
    animation_schedule(title_anim);
  }
  data->peek_layer_timer = evented_timer_register_or_reschedule(
      data->peek_layer_timer, PEEK_LAYER_UNFOLD_DURATION, prv_peek_unfold_complete, data);
}

//! Covers the current notification with a peek layer that unfolds its icon, then collapses into
//! its banner.
PBL_T_STATIC void prv_start_peek(NotificationWindowData *data, bool is_first_notification) {
  // get root layer of window and make the peek layer the full size
  const GRect *peek_layer_frame = &window_get_root_layer(&data->window)->frame;
  data->peek_layer = peek_layer_create(*peek_layer_frame);
  if (!data->peek_layer) {
    if (is_first_notification) {
      // we don't have enough memory, no peek. Just push the modal window.
      modal_window_push(&data->window, NOTIFICATION_PRIORITY, true /* animated */);
    }
    return;
  }

  // get the current layout so we can get the color and icon
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  if (!layout) {
    // The backing record couldn't be read, so there is nothing to peek at. The
    // caller declines to push the window in this case; don't strand the layer.
    peek_layer_destroy(data->peek_layer);
    data->peek_layer = nullptr;
    return;
  }
  // Focusing the notification started it, but the peek covers the banner until it is gone
  notification_layout_stop_banner_marquee(layout);

  // Get color and icon
  const LayoutColors *colors = layout_get_notification_colors(layout);
  TimelineItem *item = layout_get_context(layout);
  TimelineResourceId timeline_res_id;
  const TimelineResourceId fallback_icon_id =
      notification_layout_get_fallback_icon_id(item->header.type);
  timeline_res_id = attribute_get_uint32(&item->attr_list, AttributeIdIconTiny, fallback_icon_id);

  data->peek_icon_info = (TimelineResourceInfo){
    .res_id = timeline_res_id,
    .app_id = &data->notification_app_id, // This is set earlier when we reload the layout
    .fallback_id = fallback_icon_id,
  };
#if PBL_BW && NOTIFICATION_LAYOUT_BANNER_TITLE
  // Inverted to match the black banner
  peek_layer_set_icon_with_invert(data->peek_layer, &data->peek_icon_info, true /* invert */);
#elif PBL_BW
  const bool use_alternative_design = alerts_preferences_get_notification_alternative_design();
  peek_layer_set_icon_with_invert(data->peek_layer, &data->peek_icon_info, use_alternative_design);
#else
  peek_layer_set_icon(data->peek_layer, &data->peek_icon_info);
#endif
  peek_layer_set_background_color(data->peek_layer, colors->bg_color);

  // This is so that only the banner of the swap_layer is sticking out from the bottom
  GRect swap_frame = ((Layer *)&data->swap_layer)->frame;
#if NOTIFICATION_LAYOUT_BANNER_TITLE
  // Measured from the window bottom: the swap layer overhangs it under a taller status bar, and
  // the peek layer must end exactly on top of the banner as both move up.
  swap_frame.origin.y = peek_layer_frame->size.h - LAYOUT_BANNER_HEIGHT_RECT;
#else
  swap_frame.origin.y = swap_frame.origin.y + swap_frame.size.h -
                        PBL_IF_RECT_ELSE(LAYOUT_BANNER_HEIGHT_RECT, LAYOUT_TOP_BANNER_HEIGHT_ROUND);
#endif
  layer_set_frame((Layer *)&data->swap_layer, &swap_frame);

  // play the peek layer after the delay, more delay for the first notification
  // because we're coming from the compositor modal transition
  const uint16_t peek_layer_play_delay = is_first_notification ? FIRST_PEEK_DELAY : 100;
  data->peek_layer_timer = evented_timer_register_or_reschedule(
      data->peek_layer_timer, peek_layer_play_delay, prv_play_peek_layer, data);

  // insert below status bar but above everything else.
  Window *window = &data->window;
  layer_add_child(window_get_root_layer(window), (Layer *)data->peek_layer);
  layer_insert_below_sibling((Layer *)data->peek_layer, (Layer *)&data->status_layer);

  // Starts off the bottom edge and moook-bounces into the centered splash position as the icon
  // opens
  data->peek_banner_layout = layout;
  GRect title_frame = GRectZero;
  [[maybe_unused]] const bool has_title =
      prv_get_peek_banner_title_frames(data, layout, &title_frame, nullptr);
  title_frame.origin.y = peek_layer_frame->size.h;
  layer_init(&data->peek_banner_title_layer, &title_frame);
  layer_set_update_proc(&data->peek_banner_title_layer, prv_peek_banner_title_update_proc);
  layer_set_hidden(&data->peek_banner_title_layer, true);
#if PBL_ROUND
  // Above the peek, so it can pass into the card line as the peek collapses; the card hides its
  // own copy until the peek is gone
  layer_add_child(window_get_root_layer(window), &data->peek_banner_title_layer);
  layer_insert_below_sibling(&data->peek_banner_title_layer, (Layer *)&data->status_layer);
  notification_layout_set_peek_name_hidden(layout, has_title);
#else
  // Below the icon so it never covers it
  layer_add_child((Layer *)data->peek_layer, &data->peek_banner_title_layer);
  layer_insert_below_sibling(&data->peek_banner_title_layer,
                             (Layer *)&data->peek_layer->kino_layer);
#endif
}

static void prv_show_peek_for_notification(NotificationWindowData *data, Uuid *id,
                                           bool is_first_notification) {
  // reload everything, doesn't matter since it will be covered by the peek layer
  notification_window_focus_notification(id, false);

  // if the peek animation is already in progress, we've done all we need
  // data->peek_layer is only ever not null between the start and end of the peek
  // animation; it's cleaned up by prv_peek_anim_stopped, and initialized here
  if (data->peek_layer) {
    return;
  }
  prv_start_peek(data, is_first_notification);
}

///////////////////////
// SwapLayer Callbacks
///////////////////////

static void prv_close_action_menu(NotificationWindowData *data) {
  // If we have an action menu and it's frozen we are waiting on an action result
  // from that menu; this will cleanup the action menu on completion anyway so don't do it here
  if (data->action_menu && ((Window *)data->action_menu)->on_screen &&
      !action_menu_is_frozen(data->action_menu)) {
    action_menu_close(data->action_menu, true);
  }
}

//! Closes the action menu if it is open on this notification.
static void prv_close_action_menu_of(NotificationWindowData *data, Uuid *notif_id) {
  if (uuid_equal(notifications_presented_list_current(), notif_id)) {
    prv_close_action_menu(data);
  }
}

static void prv_remove_notification(NotificationWindowData *data, Uuid *notif_id,
                                    const bool should_close_am) {
  if (should_close_am) {
    prv_close_action_menu_of(data, notif_id);
  }

  // Setting the next ID is handled by the service
  notifications_presented_list_remove(notif_id);

  if ((notifications_presented_list_current_idx() < 0) && s_in_use) {
    prv_pop_notification_window(data);
    return;
  }

  prv_reload_swap_layer(data);
}

static NotificationConversation *prv_conversation_of(Uuid *id) {
  TimelineItem item = {};
  if (!notification_storage_get(id, &item)) {
    return nullptr;
  }
  NotificationConversation *conversation = notification_conversation_create(&item);
  timeline_item_free_allocated_buffer(&item);
  return conversation;
}

static bool prv_conversation_shows(const NotificationConversation *conversation, const Uuid *id) {
  for (int i = 0; i < conversation->num_earlier; i++) {
    if (uuid_equal(&conversation->earlier[i].id, id)) {
      return true;
    }
  }
  return false;
}

//! The newest message the folded card showed that the new one doesn't and that has no card.
static bool prv_newest_unshown(NotificationWindowData *data, Uuid *folded,
                               const NotificationConversation *conversation, Uuid *out) {
  NotificationConversation *folded_conversation = prv_conversation_of(folded);
  bool found = false;
  for (int i = folded_conversation ? folded_conversation->num_earlier - 1 : -1; i >= 0 && !found;
       i--) {
    Uuid *msg = &folded_conversation->earlier[i].id;
    uint8_t status = 0;
    // Popups don't bring back what was acted upon, nor the Notifications app what it hides
    found = !prv_conversation_shows(conversation, msg) &&
            !notifications_presented_list_relative(msg, 0) &&
            notification_storage_get_status(msg, &status) &&
            (!(status & (TimelineItemStatusActioned | TimelineItemStatusDismissed)) ||
             (!data->is_modal && !alerts_preferences_get_notification_dismissal_sync()));
    if (found) {
      *out = *msg;
    }
  }
  applib_free(folded_conversation);
  return found;
}

//! Folds the cards id's card shows. Sets older to a message a folded card showed that now has its
//! card in that one's place, if any.
static NotificationConversation *prv_fold_one(NotificationWindowData *data, Uuid *id,
                                              bool *folded_current, Uuid *older, bool *has_older) {
  NotificationConversation *conversation = prv_conversation_of(id);
  *has_older = false;
  // Newest first: what the newest folded card showed takes its place, and folds the rest in turn
  for (int i = conversation ? conversation->num_earlier - 1 : -1; i >= 0; i--) {
    Uuid *folded = &conversation->earlier[i].id;
    if (!notifications_presented_list_relative(folded, 0)) {
      continue;
    }
    Uuid *current = notifications_presented_list_current();
    *folded_current |= (current && uuid_equal(current, folded));
    // Older messages it showed keep a card
    if (!*has_older && prv_newest_unshown(data, folded, conversation, older)) {
      notifications_presented_list_replace(folded, older);
      *has_older = true;
    } else {
      notifications_presented_list_remove(folded);
    }
  }
  return conversation;
}

//! A notification's card shows its conversation's earlier messages, so their own cards go.
static NotificationConversation *prv_fold_conversation(NotificationWindowData *data, Uuid *id) {
  bool folded_current = false;
  Uuid older;
  bool has_older;
  NotificationConversation *conversation =
      prv_fold_one(data, id, &folded_current, &older, &has_older);
  // A card that took a folded one's place folds what it shows in turn
  while (has_older) {
    Uuid next = older;
    applib_free(prv_fold_one(data, &next, &folded_current, &older, &has_older));
  }
  // Closing the menu shows the window again, which reloads only once the list is folded
  if (folded_current) {
    data->notifications_modified = true;
    prv_close_action_menu(data);
  }
  return conversation;
}

//! The card that shows a message folded into a newer one.
static Uuid *prv_card_folding(Uuid *id) {
  for (Uuid *card = notifications_presented_list_first(); card;
       card = notifications_presented_list_relative(card, 1)) {
    if (notifications_presented_list_get_type(card) != NotificationMobile) {
      continue;
    }
    NotificationConversation *conversation = prv_conversation_of(card);
    bool found = false;
    for (int i = 0; conversation && i < conversation->num_earlier && !found; i++) {
      found = uuid_equal(&conversation->earlier[i].id, id);
    }
    applib_free(conversation);
    if (found) {
      return card;
    }
  }
  return nullptr;
}

static void prv_layout_removed_handler(SwapLayer *swap_layer, LayoutLayer *layout, void *context) {
  NotificationWindowData *data = context;
  if (layout == data->peek_banner_layout) {
    data->peek_banner_layout = nullptr;
  }
  TimelineItem *item = layout_get_context(layout);
  timeline_item_destroy(item);
  layout_destroy(layout);
}

PBL_T_STATIC LayoutLayer *prv_get_layout_handler(SwapLayer *swap_layer, int8_t rel_position,
                                                 void *context) {
  NotificationWindowData *data = context;
  Uuid *id =
      notifications_presented_list_relative(notifications_presented_list_current(), rel_position);

  // if no layers, don't return one
  if (uuid_is_invalid(id)) {
    return nullptr;
  }

  NotificationType type = notifications_presented_list_get_type(id);

  TimelineItem *item = applib_zalloc(sizeof(TimelineItem));

  if (type == NotificationMobile) {
    if (!notification_storage_get(id, item)) {
      PBL_LOG_ERR("Failed to read notification");
      goto cleanup;
    }
  } else if (type == NotificationReminder) {
    // validate reminder
    int rv = reminder_db_read_item(item, id);
    if (rv != 0) {
      PBL_LOG_ERR("Failed to read reminder");
      goto cleanup;
    }
  }

  // Determine if the icon isn't a system resource (meaning we have to load its associated app id)
  TimelineResourceId icon =
      attribute_get_uint32(&item->attr_list, AttributeIdIconTiny, TIMELINE_RESOURCE_INVALID);
  TimelineItem pin;
  if (timeline_resources_is_system(icon) ||
      pin_db_read_item_header(&pin, &item->header.parent_id) != 0) {
    data->notification_app_id = (Uuid)UUID_INVALID;
  } else {
    data->notification_app_id = pin.header.parent_id;
  }

  const LayoutId layout_id = (type == NotificationMobile) ? LayoutIdNotification : LayoutIdReminder;
  NotificationLayoutInfo layout_info = (NotificationLayoutInfo){
    .item = item,
    .show_notification_timestamp = !prv_should_pop_due_to_inactivity(),
    .is_modal = data->is_modal,
    // A message card shows the conversation's earlier messages
    .conversation = nullptr,
  };
  if (type == NotificationMobile) {
    if (data->folded_conversation && uuid_equal(id, &data->folded_id)) {
      layout_info.conversation = data->folded_conversation;
      data->folded_conversation = nullptr;
    } else {
      layout_info.conversation = notification_conversation_create(item);
    }
    if (data->has_open_at && uuid_equal(id, &data->open_card)) {
      layout_info.open_at = &data->open_at;
      data->has_open_at = false;
    }
  }
  const LayoutLayerConfig config = {
    .frame = &data->window.layer.bounds,
    .attributes = &item->attr_list,
    .mode = LayoutLayerModeCard,
    .app_id = &data->notification_app_id,
    .context = &layout_info
  };
  NotificationLayout *notification_layout = (NotificationLayout *)layout_create(layout_id, &config);
  if (!notification_layout) {
    applib_free(layout_info.conversation);
    goto cleanup;
  }
  return &notification_layout->layout;

cleanup:
  timeline_item_destroy(item);
  return nullptr;
}

//////////////////////
// Timer Functions
//////////////////////

static bool prv_should_pop_due_to_inactivity(void) {
  // If not a modal, then we are in the notification history app and the pop timer makes no sense
  // If in DND mode we keep notifications on screen unless the user opted into auto-dismiss
  return s_in_use && s_notification_window_data.is_modal &&
         (!do_not_disturb_is_active() || alerts_preferences_dnd_get_auto_dismiss());
}

static void prv_pop_timer_callback(void *data) {
  NotificationWindowData *window_data = data;
  window_data->pop_timer_id = EVENTED_TIMER_INVALID_ID;

  // It's possible that our timeout expired at the same time the window was dismissed
  // through a button press or something like that. So, ignore this CALLBACK event posted
  // by our timer if our window is already down (s_in_use false)
  if (s_in_use) {
    prv_pop_notification_window(window_data);
  }
}

static void prv_refresh_pop_timer_with_timeout(NotificationWindowData *data, uint32_t timeout,
                                               bool final) {
  if (!prv_should_pop_due_to_inactivity()) {
    return;
  }

  if (data->action_menu == nullptr) {
    // If the user has an action menu open, then we don't want to refresh the pop timeout,
    // as they are still interacting with the Notification stack
    data->pop_timer_is_final = final;
    data->pop_timer_id = evented_timer_register_or_reschedule(data->pop_timer_id, timeout,
                                                              prv_pop_timer_callback, data);
  }
}

static void prv_refresh_pop_timer(NotificationWindowData *data) {
  if (data->pop_timer_is_final) {
    return;
  }

  const uint32_t timeout_ms = alerts_get_notification_window_timeout_ms();
  prv_refresh_pop_timer_with_timeout(data, timeout_ms, false);
}

static void prv_pop_notification_window_after_delay(NotificationWindowData *data,
                                                    uint32_t delay_ms) {
  prv_refresh_pop_timer_with_timeout(data, delay_ms, true);
}

static time_t prv_get_stale_time(TimelineItem *item) {
  // Reminders become stale 10 minutes after their start time, or when the event is over
  return item->header.timestamp + PBL_MAX(10, item->header.duration) * PBL_SEC_PER_MIN;
}

static void prv_clear_if_stale_reminder(Uuid *id, NotificationType type, void *cb_data) {
  NotificationWindowData *window_data = cb_data;

  if (type != NotificationReminder) {
    return;
  }

  TimelineItem reminder;
  if (reminder_db_read_item(&reminder, id) != 0) {
    return;
  }
  timeline_item_free_allocated_buffer(&reminder);

  TimelineItem item;
  if (pin_db_get(&reminder.header.parent_id, &item) != 0) {
    return;
  }
  timeline_item_free_allocated_buffer(&item);

  // Use the latest stale time to auto-hide the reminder.
  const time_t reminder_stale_time = prv_get_stale_time(&reminder);
  const time_t event_stale_time = prv_get_stale_time(&item);
  const time_t stale_time = PBL_MAX(reminder_stale_time, event_stale_time);
  const time_t now = pbl_realtime();

  if (stale_time <= now && window_data->is_modal) {
    prv_remove_notification(window_data, id, true /* close am */);
  }
}

static void prv_clear_stale_reminders(void *data) {
  notifications_presented_list_each(prv_clear_if_stale_reminder, data);
}

static void prv_clear_stale_reminders_timer_cb(struct pbl_work *work) {
  NotificationWindowData *data =
      PBL_CONTAINER_OF(work, NotificationWindowData, reminder_watchdog.work);
  // This functionality only exists for popups (modal windows) which currently all
  // run on Main
  main_work_call(prv_clear_stale_reminders, data);
}

static void prv_setup_reminder_watchdog(NotificationWindowData *data) {
  if (!data->is_modal || pbl_wallclock_work_is_running(&data->reminder_watchdog) ||
      !do_not_disturb_is_active()) {
    return;
  }

  pbl_wallclock_work_start(&pbl_sys_workq_high, &data->reminder_watchdog, 60, 1);
}

///////////////////////
// Clicks
///////////////////////

static bool prv_should_show_action_in_action_menu(NotificationWindowData *data,
                                                  const TimelineItem *item,
                                                  const TimelineItemAction *action) {
  return notification_action_is_offered(item, action, data->is_modal);
}

static bool prv_should_provide_action_menu_for_item(NotificationWindowData *data,
                                                    const TimelineItem *item) {
  for (int i = 0; i < item->action_group.num_actions; i++) {
    TimelineItemAction *action = &item->action_group.actions[i];
    if (prv_should_show_action_in_action_menu(data, item, action)) {
      return true;
    }
  }
  return false;
}

static WindowStack *prv_get_window_stack(void) {
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_state_get_window_stack();
  }
  return modal_manager_get_window_stack(ModalPriorityNotification);
}

static void prv_push_snooze_dialog(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Snooze");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  const char *msg = pbl_i18n_get("Snoozed", dialog);
  dialog_set_text(dialog, msg);
  dialog_set_icon(dialog, RESOURCE_ID_REMINDER_SNOOZE);
  pbl_i18n_free(msg, dialog);
  dialog_set_text_color(dialog, GColorWhite);
  dialog_set_fullscreen(dialog, true);
  dialog_set_background_color(dialog, GColorBlueMoon);
  dialog_set_timeout(dialog, 1700);
  simple_dialog_push(simple_dialog, prv_get_window_stack());
}

static void prv_snooze_reminder_cb(ActionMenu *action_menu, const ActionMenuItem *action_menu_item,
                                   void *context) {
  NotificationWindowData *window_data = (NotificationWindowData *)action_menu_item->action_data;
  TimelineItem *item = prv_get_current_notification(window_data);

  // Snooze reminder.
  // It's highly unlikely we'll get -ENOTSUP based on the snooze logic parameters.
  if (reminders_snooze((Reminder *)item) == 0) {
    prv_push_snooze_dialog();
  }

  // Dismiss reminder
  const TimelineItemAction *action = timeline_item_find_dismiss_action(item);
  if (action) {
    timeline_invoke_action(item, action, nullptr);
  }
}

static void prv_push_muted_dialog(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Muted");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);

  const char *msg = pbl_i18n_get("Muted", dialog);
  dialog_set_text(dialog, msg);
  dialog_set_icon(dialog, RESOURCE_ID_RESULT_MUTE_LARGE);
  dialog_set_timeout(dialog, preferred_result_display_duration());
  pbl_i18n_free(msg, dialog);
  simple_dialog_push(simple_dialog, prv_get_window_stack());
}

static void prv_mute_notification(const ActionMenuItem *action_menu_item, uint8_t muted_bitfield) {
  NotificationWindowData *window_data = action_menu_item->action_data;
  TimelineItem *item = prv_get_current_notification(window_data);

  const char *app_id = attribute_get_string(&item->attr_list, AttributeIdiOSAppIdentifier, "");
  if (!*app_id) {
    PBL_LOG_ERR("Could not mute notification. Unknown app_id");
    return;
  }

  const int app_id_len = strlen(app_id);
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs((uint8_t *)app_id, app_id_len);
  if (notif_prefs && attribute_find(&notif_prefs->attr_list, AttributeIdMuteDayOfWeek)) {
    attribute_list_add_uint8(&notif_prefs->attr_list, AttributeIdMuteDayOfWeek, muted_bitfield);
    ios_notif_pref_db_store_prefs((uint8_t *)app_id, app_id_len, &notif_prefs->attr_list,
                                  &notif_prefs->action_group);

    TimelineItemAction *dismiss = timeline_item_find_dismiss_action(item);
    if (dismiss) {
      timeline_invoke_action(item, dismiss, nullptr);
    }
    prv_push_muted_dialog();
  } else {
    // This is a very unlikely case. We store some default prefs which includes the mute
    // attribute when we receive the notification so either someone deleted the entry
    // in the DB or the mute attribute (neither of which should happen)
    PBL_LOG_WRN("Could not mute notification. No prefs or mute attribute");
  }

  ios_notif_pref_db_free_prefs(notif_prefs);
}

static void prv_mute_notification_always(ActionMenu *action_menu,
                                         const ActionMenuItem *action_menu_item, void *context) {
  prv_mute_notification(action_menu_item, MuteBitfield_Always);
}

static void prv_mute_notification_weekdays(ActionMenu *action_menu,
                                           const ActionMenuItem *action_menu_item, void *context) {
  prv_mute_notification(action_menu_item, MuteBitfield_Weekdays);
}

static void prv_mute_notification_weekends(ActionMenu *action_menu,
                                           const ActionMenuItem *action_menu_item, void *context) {
  prv_mute_notification(action_menu_item, MuteBitfield_Weekends);
}

static void prv_mute_notification_timed(const ActionMenuItem *action_menu_item,
                                        int duration_seconds) {
  NotificationWindowData *window_data = action_menu_item->action_data;
  TimelineItem *item = prv_get_current_notification(window_data);

  const char *app_id = attribute_get_string(&item->attr_list, AttributeIdiOSAppIdentifier, "");
  if (!app_id || !*app_id) {
    PBL_LOG_ERR("Could not mute notification. Unknown app_id");
    return;
  }

  const int app_id_len = strlen(app_id);
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs((uint8_t *)app_id, app_id_len);
  Attribute *expiration_attr =
      notif_prefs ? attribute_find(&notif_prefs->attr_list, AttributeIdMuteExpiration) : nullptr;
  if (notif_prefs && expiration_attr) {
    attribute_set_time(expiration_attr, pbl_realtime() + duration_seconds);

    ios_notif_pref_db_store_prefs((uint8_t *)app_id, app_id_len, &notif_prefs->attr_list,
                                  &notif_prefs->action_group);

    TimelineItemAction *dismiss = timeline_item_find_dismiss_action(item);
    if (dismiss) {
      timeline_invoke_action(item, dismiss, nullptr);
    }
    prv_push_muted_dialog();
  } else {
    PBL_LOG_WRN("Could not mute notification. No prefs or mute expiration attribute");
  }

  ios_notif_pref_db_free_prefs(notif_prefs);
}

static void prv_mute_notification_1_hour(ActionMenu *action_menu,
                                         const ActionMenuItem *action_menu_item, void *context) {
  prv_mute_notification_timed(action_menu_item, 3600);
}

static void prv_mute_notification_today(ActionMenu *action_menu,
                                        const ActionMenuItem *action_menu_item, void *context) {
  time_t now = pbl_realtime();
  struct pbl_tm now_tm;
  pbl_localtime_r(&now, &now_tm);
  const int seconds_until_midnight =
      (24 * 3600) - (now_tm.tm_hour * 3600 + now_tm.tm_min * 60 + now_tm.tm_sec);
  prv_mute_notification_timed(action_menu_item, seconds_until_midnight);
}

static bool prv_has_mute_action(TimelineItem *item) {
  struct pbl_pp_capabilities capabilities;
  app_session_get_system_capabilities(&capabilities);

  return timeline_item_is_ancs_notif(item) && capabilities.notification_filtering_support;
}

static ActionMenuLevel *prv_create_action_menu_for_item(TimelineItem *item,
                                                        NotificationWindowData *window_data,
                                                        TimelineItemActionSource source) {
  // Determine action menu properties
  int num_timeline_actions = 0;
  TimelineItemAction *dismiss_action = nullptr;

  for (int i = 0; i < item->action_group.num_actions; i++) {
    TimelineItemAction *action = &item->action_group.actions[i];
    if (prv_should_show_action_in_action_menu(window_data, item, action)) {
      num_timeline_actions++;
      if (timeline_item_action_is_dismiss(action)) {
        dismiss_action = action;
      }
    }
  }

  // Snooze is not needed for Reminders App items
  Uuid items_originator_id;
  timeline_get_originator_id(item, &items_originator_id);
  const bool has_snooze_action =
      ((item->header.type == TimelineItemTypeReminder) &&
       !uuid_equal(&(Uuid)UUID_REMINDERS_DATA_SOURCE, &items_originator_id) &&
       reminders_can_snooze(item));

  const bool has_dismiss_all_action = (window_data->allow_dismiss_all && (dismiss_action) &&
                                       (notifications_presented_list_count() > 1));
  const bool has_quiet_time_action = true; // Always true
  const bool has_ancs_mute_action = prv_has_mute_action(item);

  uint8_t num_local_actions = 0;
  num_local_actions += (has_snooze_action) ? 1 : 0;
  num_local_actions += (has_dismiss_all_action) ? 1 : 0;
  num_local_actions += (has_quiet_time_action) ? 1 : 0;
  num_local_actions += (has_ancs_mute_action) ? 1 : 0;

  uint8_t num_item_specific_actions = num_timeline_actions;
  num_item_specific_actions += (has_snooze_action) ? 1 : 0;
  num_item_specific_actions += (has_ancs_mute_action) ? 1 : 0;

  // Create root level
  uint8_t num_actions = num_timeline_actions + num_local_actions;
  uint8_t separator_index = num_actions > num_item_specific_actions ? num_item_specific_actions : 0;
  ActionMenuLevel *root_level =
      timeline_actions_create_action_menu_root_level(num_actions, separator_index, source);

  // Add actions in order
  // [0] Dismiss (if applicable)
  // [1] Snooze (if applicable)
  // [2] Other mobile actions
  // ... Other mobile actions
  // [n] Other mobile actions
  // [n + 1] ANCS Mute (if applicable)
  // [n + 2] Dismiss all (if applicable)
  // [n + 3] Toggle Quiet Time
  if (dismiss_action) {
    timeline_actions_add_action_to_root_level(dismiss_action, root_level);
  }
  if (has_snooze_action) {
    action_menu_level_add_action(root_level, pbl_i18n_get("Snooze", root_level),
                                 prv_snooze_reminder_cb, window_data);
  }
  for (int i = 0; i < item->action_group.num_actions; i++) {
    TimelineItemAction *action = &item->action_group.actions[i];
    if (prv_should_show_action_in_action_menu(window_data, item, action) &&
        action != dismiss_action) {
      timeline_actions_add_action_to_root_level(action, root_level);
    }
  }
  if (has_ancs_mute_action) {
    const char *app_id = attribute_get_string(&item->attr_list, AttributeIdiOSAppIdentifier, "");
    iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs((uint8_t *)app_id, strlen(app_id));
    char *display_name = "";
    if (notif_prefs) {
      display_name = (char *)attribute_get_string(&notif_prefs->attr_list, AttributeIdAppName, "");
    }

    const char *mute_label = pbl_i18n_noop("Mute %s");
    static char mute_label_buf[32];
    snprintf(mute_label_buf, sizeof(mute_label_buf), pbl_i18n_get(mute_label, root_level),
             display_name);

    const uint8_t mute_option = ancs_filtering_get_mute_type(notif_prefs);
    const bool is_mute_weekdays = mute_option == MuteBitfield_Weekdays;
    const bool is_mute_weekends = mute_option == MuteBitfield_Weekends;

    if (is_mute_weekdays || is_mute_weekends) {
      action_menu_level_add_action(root_level, mute_label_buf, prv_mute_notification_always,
                                   window_data);
    } else {
      const uint8_t number_mute_actions = 5;
      ActionMenuLevel *mute_level = action_menu_level_create(number_mute_actions);

      action_menu_level_add_child(root_level, mute_level, mute_label_buf);

      action_menu_level_add_action(mute_level, pbl_i18n_get("Mute 1 Hour", root_level),
                                   prv_mute_notification_1_hour, window_data);

      action_menu_level_add_action(mute_level, pbl_i18n_get("Mute Today", root_level),
                                   prv_mute_notification_today, window_data);

      action_menu_level_add_action(mute_level, pbl_i18n_get("Mute Always", root_level),
                                   prv_mute_notification_always, window_data);

      action_menu_level_add_action(mute_level, pbl_i18n_get("Mute Weekends", root_level),
                                   prv_mute_notification_weekends, window_data);

      action_menu_level_add_action(mute_level, pbl_i18n_get("Mute Weekdays", root_level),
                                   prv_mute_notification_weekdays, window_data);
    }

    ios_notif_pref_db_free_prefs(notif_prefs);
  }

  if (has_dismiss_all_action) {
    action_menu_level_add_action(root_level, pbl_i18n_get("Dismiss All", root_level),
                                 prv_dismiss_all_action_cb, window_data);
  }
  if (has_quiet_time_action) {
    action_menu_level_add_action(root_level,
                                 do_not_disturb_is_active()
                                     ? pbl_i18n_get("End Quiet Time", root_level)
                                     : pbl_i18n_get("Start Quiet Time", root_level),
                                 prv_toggle_dnd_from_action_menu, window_data);
  }

  return root_level;
}

static void prv_action_menu_did_close(ActionMenu *action_menu, const ActionMenuItem *item,
                                      void *context) {
  NotificationWindowData *data = &s_notification_window_data;
  data->action_menu = nullptr;
}

static void prv_select_single_click_handler(ClickRecognizerRef recognizer, void *data) {
  NotificationWindowData *window_data = data;

  TimelineItem *item = prv_get_current_notification(window_data);
  if (!prv_should_provide_action_menu_for_item(window_data, item)) {
    return;
  }

  LayoutLayer *layout = swap_layer_get_current_layout(&window_data->swap_layer);
  const LayoutColors *colors = layout_get_notification_colors(layout);

  ActionMenuConfig config = {
    .context = item,
    .colors.background = colors->bg_color,
    .did_close = prv_action_menu_did_close,
  };

  TimelineItemActionSource source =
      (window_data->is_modal ? TimelineItemActionSourceModalNotification
                             : TimelineItemActionSourceNotificationApp);

  config.root_level = prv_create_action_menu_for_item(item, window_data, source);
  if (config.root_level == nullptr) {
    PBL_LOG_ERR("Couldn't create notification action menu");
    return;
  }

  window_data->action_menu = timeline_actions_push_action_menu(
      &config, window_manager_get_window_stack(NOTIFICATION_PRIORITY));
  action_menu_set_content_size(window_data->action_menu,
                               alerts_preferences_get_notification_menu_content_size());
}

#ifdef CONFIG_TOUCH
#define PILL_HOLD_MS      600
#define PILL_HOLD_STEP_MS 40

// A light buzz for as long as the pill is held, then a firmer pulse once it acts. The buzz opens
// with a kick: the round watch's motor doesn't spin up from a weak start.
static void prv_pill_vibe(bool done) {
  static const uint32_t hold_ms[] = {45, PILL_HOLD_MS};
  static const uint32_t hold_amp[] = {70, 30};
  static const uint32_t done_ms[] = {50, 120};
  static const uint32_t done_amp[] = {0, 90};
  // Empties the queue for every client, the notification's own buzz included
  // ponytail: no per-client cancel exists; add one if this ever cuts an alarm
  vibes_cancel();
  vibes_enqueue_custom_pattern_with_amplitudes((VibePatternWithAmplitudes){
    .durations = done ? done_ms : hold_ms,
    .amplitudes = done ? done_amp : hold_amp,
    .num_segments = 2,
  });
}

static void prv_reply_menu_did_close(ActionMenu *action_menu, const ActionMenuItem *item,
                                     void *context) {
  prv_action_menu_did_close(action_menu, item, context);
  timeline_item_destroy(context); // the copy prv_perform_pill made
}

static GPoint prv_point_in_layout(LayoutLayer *layout, GPoint point_on_screen) {
  const GPoint origin = layer_convert_point_to_screen(&layout->layer, GPointZero);
  return GPoint(point_on_screen.x - origin.x, point_on_screen.y - origin.y);
}

//! The pill stays full while its action runs, which also keeps it from being held again
static void prv_pill_action_complete(bool succeeded, void *context) {
  if (s_in_use) {
    prv_stop_hold(context);
  }
}

static void prv_perform_pill(NotificationWindowData *data, NotificationPill pill) {
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  TimelineItem *item = prv_get_current_notification(data);
  if (!layout || !item || data->action_menu) {
    return;
  }
  const TimelineItemActionSource source = data->is_modal ? TimelineItemActionSourceModalNotification
                                                         : TimelineItemActionSourceNotificationApp;
  TimelineItemAction *action = timeline_item_find_dismiss_action(item);
  switch (pill) {
    case NotificationPillReply: {
      action = timeline_item_find_reply_action(item);
      if (!action || (action->type == TimelineItemActionTypeAncsResponse)) {
        // An ANCS reply first asks the phone whether it can still reply, then shows the menu
        break;
      }
      if (!notification_action_is_offered(item, action, data->is_modal)) {
        return;
      }
      // The reply works on its own copy: the notification can be removed while dictating
      TimelineItem *copy = timeline_item_copy(item);
      TimelineItemAction *reply = copy ? timeline_item_find_reply_action(copy) : nullptr;
      if (!reply) {
        timeline_item_destroy(copy);
        return;
      }
      data->action_menu = timeline_actions_push_voice_reply(
          copy, reply, layout_get_notification_colors(layout)->bg_color, prv_reply_menu_did_close,
          window_manager_get_window_stack(NOTIFICATION_PRIORITY), source);
      if (data->action_menu) {
        action_menu_set_content_size(data->action_menu,
                                     alerts_preferences_get_notification_menu_content_size());
      } else {
        timeline_item_destroy(copy);
      }
      return;
    }
    case NotificationPillDismiss:
      break;
    case NotificationPillArchive:
      action = notification_layout_archive_action(item);
      break;
    case NotificationPillAction:
      action = notification_layout_pill_action(item, data->is_modal);
      // Another action than the pill names, once the phone is gone
      if (action && (attribute_get_string(&action->attr_list, AttributeIdTitle, "") !=
                     ((NotificationLayout *)layout)->action_label)) {
        action = nullptr;
      }
      break;
    case NotificationPillNone:
      return;
  }
  if (action && notification_action_is_offered(item, action, data->is_modal)) {
    system_ui_set_current_timeline_item_action_source(source);
    timeline_actions_invoke_action(action, item, prv_pill_action_complete, data);
  } else {
    prv_stop_hold(data);
  }
}

static void prv_stop_hold(NotificationWindowData *data) {
  if (data->pill_hold_timer != EVENTED_TIMER_INVALID_ID) {
    vibes_cancel();
  }
  prv_cleanup_timer(&data->pill_hold_timer);
  data->pill_hold_ms = 0;
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  if (layout) {
    notification_layout_set_held_pill(layout, NotificationPillNone, 0);
  }
}

static void prv_hold_step(void *context) {
  NotificationWindowData *data = context;
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  // Another card, or this one reloaded, has no held pill
  const NotificationPill pill =
      layout ? ((NotificationLayout *)layout)->held_pill : NotificationPillNone;
  if (pill == NotificationPillNone) {
    prv_stop_hold(data);
    return;
  }
  data->pill_hold_ms += PILL_HOLD_STEP_MS;
  if (data->pill_hold_ms < PILL_HOLD_MS) {
    notification_layout_set_held_pill(layout, pill, data->pill_hold_ms * 100 / PILL_HOLD_MS);
    return;
  }
  // Stay full while the action takes over: dismissing removes the card, a reply covers it (and
  // prv_window_disappear empties the pill)
  prv_cleanup_timer(&data->pill_hold_timer);
  data->pill_hold_ms = 0;
  notification_layout_set_held_pill(layout, pill, 100);
  data->pill_pulse_playing = true;
  prv_pill_vibe(true /* done */);
  prv_perform_pill(data, pill);
}

// A tap shows the pills; reloading resets the swap layer, so only after the gesture ends
static void prv_tap_handler(SwapLayer *swap_layer, GPoint point_on_screen, void *context) {
  NotificationWindowData *data = context;
  LayoutLayer *layout = swap_layer_get_current_layout(swap_layer);
  if (data->pills_shown || !layout || data->action_menu || data->peek_layer ||
      !notification_layout_has_pills(layout)) {
    return;
  }
  const int16_t offset = -layout->layer.frame.origin.y;
  const bool at_rest = (offset == layout->scroll_start);
  data->pills_shown = true;
  notification_layout_set_pills_shown(true);
  swap_layer_reload_data(swap_layer);
  layout = swap_layer_get_current_layout(swap_layer);
  // At rest it stays at rest, which the pills may have moved up
  if (layout && !at_rest) {
    swap_layer_touch_scroll_by(swap_layer, -layout->layer.frame.origin.y - offset);
  }
}

// Pills act only after a hold, so a stray touch while reading can't reply or dismiss
static void prv_press_handler(SwapLayer *swap_layer, bool pressed, GPoint point_on_screen,
                              void *context) {
  NotificationWindowData *data = context;
  if (!pressed) {
    // Lifting after the pill acted leaves it full (prv_hold_step); only an unfinished hold empties
    if (data->pill_hold_timer != EVENTED_TIMER_INVALID_ID) {
      prv_stop_hold(data);
    }
    return;
  }
  LayoutLayer *layout = swap_layer_get_current_layout(swap_layer);
  if (layout && ((NotificationLayout *)layout)->held_percent == 100) {
    return; // its action still runs
  }
  prv_stop_hold(data);
  if (!layout || data->action_menu || data->peek_layer || !data->pills_shown) {
    return;
  }
  const NotificationPill pill =
      notification_layout_pill_at(layout, prv_point_in_layout(layout, point_on_screen));
  if (pill != NotificationPillNone) {
    notification_layout_set_held_pill(layout, pill, 0);
    data->pill_hold_timer =
        evented_timer_register(PILL_HOLD_STEP_MS, true /* repeating */, prv_hold_step, data);
    if (data->pill_hold_timer != EVENTED_TIMER_INVALID_ID) {
      data->pill_pulse_playing = false;
      prv_pill_vibe(false /* done */);
    }
  }
}

#endif

static void prv_select_long_click_handler(ClickRecognizerRef recognizer, void *data) {
  prv_dismiss_all(data, nullptr);
}

static void prv_back_button_single_click_handler(ClickRecognizerRef recognizer, void *data) {
  NotificationWindowData *window_data = data;
  prv_pop_notification_window(window_data);
}

static void prv_click_config_provider(void *data) {
  NotificationWindowData *window_data = data;
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_single_click_handler);
  if (window_data->allow_dismiss_all) {
    window_long_click_subscribe(BUTTON_ID_SELECT, 1000, prv_select_long_click_handler, nullptr);
  }
  window_set_click_context(BUTTON_ID_SELECT, data);

  window_single_click_subscribe(BUTTON_ID_BACK, prv_back_button_single_click_handler);
  window_set_click_context(BUTTON_ID_BACK, data);

  if (s_notification_window_data.is_modal) {
    Window *window = &s_notification_window_data.window;
    window_set_overrides_back_button(window, true);
    ClickManager *mgr = modal_manager_get_click_manager();
    ClickConfig *cfg = &mgr->recognizers[BUTTON_ID_BACK].config;
    cfg->long_click.delay_ms = QUICK_DND_HOLD_MS;
    cfg->long_click.handler = prv_toggle_dnd_from_back_click;
  }
}

///////////////////////
// Window Callbacks
///////////////////////

static void prv_window_appear(Window *window) {
  // check if we still have any notifications to display. If not, pop!
  NotificationWindowData *data = window_get_user_data(window);
  if (notifications_presented_list_current_idx() < 0) {
    prv_pop_notification_window_after_delay(data, 0);
    return;
  }
  if (!swap_layer_get_current_layout(&data->swap_layer)) {
    // The entry is still listed but its record is gone, so there is nothing to
    // draw. Self-pop rather than sit on an empty window.
    PBL_LOG_WRN("Notification window has no layout; popping");
    prv_pop_notification_window_after_delay(data, 0);
    return;
  }
  prv_setup_reminder_watchdog(data);

  prv_refresh_pop_timer(data);

  // update status bar to the current info
  prv_update_status_layer(data);
  // Reload notification data from notification_storage in case of an action/remove
  if (data->notifications_modified) {
    data->notifications_modified = false;
    prv_reload_swap_layer(data);
  }
}

static void prv_window_disappear(Window *window) {
  NotificationWindowData *data = window_get_user_data(window);
  prv_cleanup_timer(&data->pop_timer_id);
  LayoutLayer *layout = swap_layer_get_current_layout(&data->swap_layer);
  if (layout) {
    notification_layout_stop_banner_marquee(layout);
  }
#ifdef CONFIG_TOUCH
  prv_stop_hold(data); // a covered notification's pill must not act
  // A higher modal (e.g. the action menu opened via SELECT) has covered this window. Release the
  // swap layer's touch participation so the now-focused modal owns touch and events cannot leak
  // into this hidden notification body. The click-config-provider re-registers it on re-show.
  swap_layer_touch_release(&data->swap_layer);
#endif
}

static void prv_handle_presented_notif_deinit(Uuid *id, NotificationType type, void *not_used) {
  if (type == NotificationReminder) {
    // the reminder has been shown so delete it.
    // don't send an event, because there might be more reminders than queue slots
    reminder_db_delete_item(id, false /* send_event */);
  }
}

static void prv_window_unload(Window *window) {
  NotificationWindowData *data = window_get_user_data(window);
  if (!data) {
    return;
  }

  PBL_LOG_DBG("Notification vibe: window unload, pending=%d", data->pending_vibe);
  if (data->pending_vibe) {
    prv_log_notification_vibe("dropped on unload", &data->pending_vibe_id);
  }
#ifdef CONFIG_TOUCH
  if (!data->pill_pulse_playing)
#endif
  {
    vibes_cancel();
  }
  data->pending_vibe = false;
  if (data->color_preempted) {
    data->color_preempted = false;
    light_system_color_release();
  }
  prv_cleanup_timers(data);

  // clean up peek layer (unschedule animations before tearing down their target layers)
  animation_unschedule(data->peek_animation);
  data->peek_animation = nullptr;
  prv_destroy_peek_layer(data);

  swap_layer_deinit(&data->swap_layer);
  notification_image_clear();
  status_bar_layer_deinit(&data->status_layer);
  notifications_presented_list_deinit(prv_handle_presented_notif_deinit, nullptr);
  gbitmap_deinit(&data->dnd_icon);
  layer_deinit(&data->dnd_icon_layer);

  window_deinit(window);

  pbl_i18n_free_all(data);
  s_in_use = false;
  timeline_action_endpoint_send_displayed_item(nullptr);
}

//////////////////////
// Callback Handlers
//////////////////////

#if NOTIFICATION_IMAGE_SUPPORTED
static void prv_redraw_current_layout(void *unused) {
  LayoutLayer *layout = swap_layer_get_current_layout(&s_notification_window_data.swap_layer);
  if (s_in_use && layout) {
    layer_mark_dirty(&layout->layer);
  }
}

static void prv_imaging_notification_received(uint8_t token, GBitmap *bitmap) {
  if (!notification_image_store(token, bitmap) || !s_in_use) {
    return;
  }
  // Delivery lands on Main, which is where the modal renders; the notification history app
  // owns its window on the App task and has to mark it dirty there.
  if (s_notification_window_data.is_modal) {
    prv_redraw_current_layout(nullptr);
  } else {
    process_manager_call(PebbleTask_App, prv_redraw_current_layout, nullptr);
  }
}

static void prv_imaging_notification_transfer_failed(uint8_t token) {
  prv_imaging_notification_received(token, nullptr);
}

static void prv_maybe_request_notification_image(LayoutLayer *layout, TimelineItem *item) {
  GSize size;
  uint8_t token;
  if (!notification_layout_get_image_size(layout, &size) ||
      !imaging_is_type_supported(ImagingImageTypeNotification)) {
    return;
  }
  if (!notification_image_claim(&item->header.id, &token)) {
    // An image kept from the last time it was shown may be back
    layer_mark_dirty(&layout->layer);
    return;
  }
  imaging_request_notification_image(token, ImagingFormat4BitPalette, size.w, size.h,
                                     &item->header.id);
}
#endif

static void prv_layout_did_appear_handler(SwapLayer *swap_layer, LayoutLayer *layout,
                                          int8_t rel_change, void *context) {
  NotificationWindowData *data = context;
  TimelineItem *n = layout_get_context(layout);
  Uuid *id = &n->header.id;
#ifdef CONFIG_TOUCH
  notification_layout_set_held_pill(layout, NotificationPillNone, 0);
#endif
  notifications_presented_list_set_current(id);
  timeline_action_endpoint_send_displayed_item(id);
#if NOTIFICATION_IMAGE_SUPPORTED
  prv_maybe_request_notification_image(layout, n);
#endif
  if (data->first_notif_loaded || !data->is_modal) {
    layer_set_hidden(&data->action_button_layer, !prv_should_provide_action_menu_for_item(data, n));
  }
  // update status bar to the current info
  prv_update_status_layer(data);
  kino_layer_play(&((NotificationLayout *)layout)->icon_layer);
  if (!data->peek_layer) {
    // Under a peek, the title scrolls once the peek is gone
    notification_layout_start_banner_marquee(layout);
  }
}

#if PBL_COLOR
static void prv_update_colors_handler(SwapLayer *swap_layer, GColor bg_color,
                                      bool status_bar_filled, void *context) {
  NotificationWindowData *data = context;
  GColor status_color = (status_bar_filled) ? bg_color : system_theme_get_bg_color();
  // Status bar is clear on round, because the banner is rendered under it
  status_bar_layer_set_colors(&data->status_layer, PBL_IF_ROUND_ELSE(GColorClear, status_color),
                              gcolor_legible_over(status_color));
}
#endif // PBL_COLOR

static void prv_interaction_handler(SwapLayer *swap_layer, void *context) {
  NotificationWindowData *data = context;
#ifdef CONFIG_TOUCH
  prv_stop_hold(data);
#endif
  prv_refresh_pop_timer(data);
}

static void prv_set_dnd_icon_visible(bool is_visible) {
  NotificationWindowData *data = &s_notification_window_data;
  if (is_visible == data->dnd_icon_visible) {
    // nothing to do here
    return;
  }

  const GRect icon_rect = gbitmap_get_bounds(&data->dnd_icon);
#if PBL_ROUND
  GRect new_status_frame = data->status_layer.layer.frame;

  const int16_t icon_text_horizontal_spacing = 4;
  const int16_t window_bounds_width = window_get_root_layer(&data->window)->bounds.size.w;
  const int16_t title_width = status_layer_get_title_text_width(&data->status_layer);

  const int16_t status_offset = (icon_rect.size.w + icon_text_horizontal_spacing) / 2;

  new_status_frame.origin.x += is_visible ? status_offset : -status_offset;
  const int16_t new_icon_layer_x_offset = ((window_bounds_width - title_width) / 2) - status_offset;

  layer_set_frame(&data->status_layer.layer, &new_status_frame);
#endif
  const uint16_t icon_layer_x_offset = PBL_IF_ROUND_ELSE(new_icon_layer_x_offset, 6);
  const GRect status_frame = data->status_layer.layer.frame;
  const int16_t icon_layer_y_offset =
      status_frame.origin.y + PBL_MAX((status_frame.size.h - icon_rect.size.h) / 2, 0);
  const GRect dnd_frame = (GRect){
    .origin = GPoint(icon_layer_x_offset, icon_layer_y_offset),
    .size = icon_rect.size,
  };
  layer_set_frame(&data->dnd_icon_layer, &dnd_frame);

  data->dnd_icon_visible = is_visible;
}

static void prv_dnd_status_changed(bool dnd_is_active) {
  if (s_notification_window_data.is_modal && s_in_use) {
    prv_set_dnd_icon_visible(dnd_is_active);
  }
}

///////////////////////////
// Notification Window API
///////////////////////////

#ifdef CONFIG_TOUCH
// The action button layer spans the full window for drawing purposes only; it is decorative and
// owns no touch region. Report that it contains no point so touch hit-testing falls through to the
// notification swap layer underneath, allowing content-scroll gestures to reach it.
static bool prv_action_button_touch_transparent(const Layer *layer, const GPoint *point) {
  return false;
}
#endif

static void prv_init_notification_window(bool is_modal, bool allow_dismiss_all) {
  NotificationWindowData *data = &s_notification_window_data;

  // init_notification_window() can be called from Main when displaying an incoming
  // notification and also from the notifications.c application task. Grab a mutex here so
  // that we don't ever get two instances of it at a time.
  pbl_mutex_lock(&s_notification_window_mutex, PBL_FOREVER);
  if (s_in_use) {
    goto fail;
  }

  s_in_use = true;
  data->pop_timer_is_final = false;
  data->is_modal = is_modal;
  data->allow_dismiss_all = allow_dismiss_all;
  data->notification_app_id = UUID_INVALID;
  data->peek_layer_timer = EVENTED_TIMER_INVALID_ID;
  data->peek_animation = nullptr;
  data->peek_layer = nullptr;
  data->peek_banner_layout = nullptr;
  data->peek_icon_info = (TimelineResourceInfo){
    .res_id = TIMELINE_RESOURCE_INVALID,
    .app_id = nullptr,
    .fallback_id = TIMELINE_RESOURCE_INVALID
  };
  data->action_menu = nullptr;
  data->has_open_at = false;
#ifdef CONFIG_TOUCH
  // Reading needs no pills; they appear once the screen is touched
  data->pills_shown = false;
  notification_layout_set_pills_shown(false);
#endif
  data->dnd_icon_visible = false;
  if (data->pending_vibe) {
    prv_log_notification_vibe("dropped on init", &data->pending_vibe_id);
  }
  data->pending_vibe = false;
#ifdef CONFIG_TOUCH
  data->pill_pulse_playing = false;
#endif

  Window *window = &data->window;
  window_init(window, "Notification Window");
  window_set_window_handlers(window, &(WindowHandlers){
                                       .appear = prv_window_appear,
                                       .disappear = prv_window_disappear,
                                       .unload = prv_window_unload,
                                     });
  window_set_user_data(window, data);

#ifdef CONFIG_TOUCH
  // The notification body scrolls via the Tier-1 swap layer, so opt this window out of the Tier-2
  // button bridge; that leaves the swap layer as the sole touch handler and stops a stray tap
  // elsewhere from emulating a button.
  window_set_touch_bridge_disabled(window, true);
#endif

  // Initialize some variables early
  Layer *root_layer = window_get_root_layer(window);
  const GRect *window_frame = &root_layer->frame;

  // Configure the status bar first so its (possibly taller) height drives the
  // layout below it. The selected notification status-bar style maps to a
  // StatusBarLayerMode; status_bar_layer_set_mode resizes the bar to match.
  StatusBarLayer *status_layer = &data->status_layer;
  status_bar_layer_init(status_layer);
  status_bar_layer_set_colors(status_layer, PBL_IF_RECT_ELSE(GColorBlack, GColorClear),
                              PBL_IF_RECT_ELSE(GColorWhite, GColorBlack));
  status_bar_layer_set_separator_mode(status_layer, StatusBarLayerSeparatorModeNone);
  status_bar_layer_set_mode(status_layer, notification_layout_get_status_bar_mode());
  const int16_t status_bar_height = status_layer->layer.frame.size.h;

  // prepare the swap layer frame using notification_layout values including the status bar
  const GRect swap_frame =
      GRect(0, status_bar_height, window_frame->size.w, PBL_DISPLAY_HEIGHT - status_bar_height);

  SwapLayer *swap_layer = &data->swap_layer;
  swap_layer_init(swap_layer, &swap_frame);
  swap_layer_set_callbacks(swap_layer, data,
                           (SwapLayerCallbacks){
                             .get_layout_handler = prv_get_layout_handler,
                             .layout_removed_handler = prv_layout_removed_handler,
                             .layout_did_appear_handler = prv_layout_did_appear_handler,
#if PBL_COLOR
                             .update_colors_handler = prv_update_colors_handler,
#endif
                             .interaction_handler = prv_interaction_handler,
#ifdef CONFIG_TOUCH
                             .press_handler = prv_press_handler,
                             .tap_handler = prv_tap_handler,
#endif
                             .click_config_provider = prv_click_config_provider,
                           });
  swap_layer_set_click_config_onto_window(swap_layer, window);
  layer_add_child(root_layer, swap_layer_get_layer(swap_layer));

  // Add the status bar after the swap layer so it renders on top.
  layer_add_child(root_layer, (Layer *)status_layer);

  // bubble on right for action button
  layer_init(&data->action_button_layer, &data->window.layer.bounds);
  data->action_button_layer.update_proc = action_button_update_proc;
  layer_add_child(root_layer, &data->action_button_layer);
#ifdef CONFIG_TOUCH
  layer_set_contains_point_override(&data->action_button_layer,
                                    prv_action_button_touch_transparent);
#endif

  layer_set_hidden((Layer *)&data->action_button_layer, true);

  // Ideally this gets moved into the status layer in the future. See data struct comment
  gbitmap_init_with_resource(&data->dnd_icon, RESOURCE_ID_QUIET_TIME_STATUS_BAR);

  // actual frame of the icon layer is calculated in prv_set_dnd_icon_visible()
  layer_init(&data->dnd_icon_layer, &GRectZero);
  layer_set_update_proc(&data->dnd_icon_layer, prv_draw_dnd_icon);
  layer_add_child(root_layer, &data->dnd_icon_layer);
  prv_dnd_status_changed(do_not_disturb_is_active());

  // set up the notification presented list service
  notifications_presented_list_init();

fail:
  pbl_mutex_unlock(&s_notification_window_mutex);
}

void notification_window_init(bool is_modal) {
  prv_init_notification_window(is_modal, true);

  if (is_modal && notification_window_is_modal()) {
    // If we didn't ask for a modal window, it means some other task already created it,
    // so no need to push it
    modal_window_push(&s_notification_window_data.window, NOTIFICATION_PRIORITY,
                      true /* animated */);
  }
}

void notification_window_init_history(bool allow_dismiss_all) {
  prv_init_notification_window(false, allow_dismiss_all);
}

void notification_window_show() {
  if (s_notification_window_data.is_modal) {
    return;
  }

  const bool animated = true;
  app_window_stack_push(&s_notification_window_data.window, animated);
}

bool notification_window_is_modal(void) {
  return s_notification_window_data.is_modal;
}

void notification_window_add_notification_by_id(Uuid *id) {
  prv_notification_window_add_notification(id, NotificationMobile);
}

void notification_window_fold_conversations(void) {
  // Newest first, so a message goes only when a card that stays shows it
  for (Uuid *card = notifications_presented_list_first(); card;
       card = notifications_presented_list_relative(card, 1)) {
    if (notifications_presented_list_get_type(card) == NotificationMobile) {
      applib_free(prv_fold_conversation(&s_notification_window_data, card));
    }
  }
}

//! The animate mode slides the notification in from the top as if it was a new notification.
void notification_window_focus_notification(Uuid *id, bool animated) {
  NotificationWindowData *data = &s_notification_window_data;
#ifdef CONFIG_TOUCH
  prv_stop_hold(data);
#endif
  if (!notifications_presented_list_relative(id, 0)) {
    Uuid *card = prv_card_folding(id);
    if (card) {
      // The card opens at the message picked
      data->open_at = *id;
      data->open_card = *card;
      data->has_open_at = true;
    }
    id = card ?: notifications_presented_list_first();
    if (!id) {
      return;
    }
  }

  if (animated) {
#if PBL_RECT
    Uuid *second_id =
        notifications_presented_list_relative(notifications_presented_list_first(), +1);
    if (second_id) {
      // On rectangular displays, get the notification below the one we want to focus,
      // set it as the current notification, then swap up. This allows us
      // to accomplish the animation effect, while still pleasing the SwapLayer
      // when it wants to retrieve the layouts it wants to.
      notifications_presented_list_set_current(second_id);
      swap_layer_attempt_layer_swap(&data->swap_layer, ScrollDirectionUp);
      return;
    }
#else
    // On round displays, just set the new notification as the current one and show
    // the peek animation
    notifications_presented_list_set_current(id);
    prv_show_peek_for_notification(data, id, false /* is_first_notification */);
    return;
#endif
  }

  // Animated was set to false or there was no notification after the focusing one.
  // Just set the current notification and reload data.
  notifications_presented_list_set_current(id);
  prv_reload_swap_layer(data);
}

void notification_window_service_init(void) {
  pbl_mutex_init(&s_notification_window_mutex);
  s_notification_window_data.pop_timer_id = EVENTED_TIMER_INVALID_ID;
  pbl_wallclock_work_init(&s_notification_window_data.reminder_watchdog,
                          prv_clear_stale_reminders_timer_cb);
  // Unconditional: prv_window_unload clears the slot on every platform, so the lock has to exist
  // even where images are never fetched.
  notification_image_service_init();
#if NOTIFICATION_IMAGE_SUPPORTED
  imaging_register_handler(ImagingImageTypeNotification, prv_imaging_notification_received);
  imaging_register_transfer_handlers(ImagingImageTypeNotification, nullptr,
                                     prv_imaging_notification_transfer_failed);
#endif
}

//////////////////
// Event Handlers
//////////////////

static void prv_handle_action_result(PebbleSysNotificationActionResult *action_result) {
  if (action_result->type != ActionResultTypeSuccess &&
      action_result->type != ActionResultTypeSuccessANCSDismiss) {
    return;
  }

  // the notification has been acted on. Remove it.
  NotificationWindowData *data = &s_notification_window_data;
  notification_storage_set_status(&action_result->id, TimelineItemStatusActioned);
  data->notifications_modified = true;

  if (data->is_modal) {
    // Don't remove the action menu here. The timeline actions module also handles this event
    // and will remove it as well as put a result dialog
    prv_remove_notification(data, &action_result->id, false /* close am */);
    prv_refresh_pop_timer(data);
  }
}

static void prv_handle_notification_removed_common(Uuid *id, NotificationType type) {
  NotificationWindowData *data = &s_notification_window_data;

  if (s_in_use && data->is_modal && !data->window_frozen) {
    prv_remove_notification(data, id, true /* close am */);
  }
}

static void prv_handle_notification_acted_upon(Uuid *id) {
  NotificationWindowData *data = &s_notification_window_data;

  if (data->is_modal) {
    prv_remove_notification(data, id, true /* close am */);
  } else {
    data->notifications_modified = true;
  }
}

static void prv_do_notification_vibe(NotificationWindowData *data, Uuid *id) {
  prv_log_notification_vibe("play requested", id);
#ifdef CONFIG_TOUCH
  prv_stop_hold(data); // its vibration would cut this one short
  data->pill_pulse_playing = false;
#endif
  TimelineItem *item = prv_get_current_notification(data);
  // Check if the current notification is the one we want to vibe for - if not then reload to make
  // sure it is, before reading the attributes.
  if (!item || !uuid_equal(&item->header.id, id)) {
    prv_reload_swap_layer(data);
    item = prv_get_current_notification(data);
  }
  if (!item) {
    prv_log_notification_vibe("skipped: no item after reload", id);
    return;
  }
  if (!uuid_equal(&item->header.id, id)) {
    prv_log_notification_vibe("current item differs from requested", &item->header.id);
  }
  bool did_vibrate = false;
  Uint32List *vibeDurations =
      attribute_get_uint32_list(&item->attr_list, AttributeIdVibrationPattern);
  if (vibeDurations && vibeDurations->num_values > 0) {
    VibePattern patt;

    PBL_LOG_DBG("Notification vibe: custom pattern, %" PRIu16 " segments",
                vibeDurations->num_values);

    patt.durations = vibeDurations->values;
    patt.num_segments = vibeDurations->num_values;
    vibes_enqueue_custom_pattern(patt);
    did_vibrate = true;
  } else {
    VibeScore *score = vibe_client_get_score(VibeClient_Notifications);
    if (score) {
      VibeScoreId id = alerts_preferences_get_vibe_score_for_client(VibeClient_Notifications);
      PBL_LOG_DBG("Notification vibe: using score=%d (%s)", (int)id, vibe_score_info_get_name(id));

      vibe_score_do_vibe(score);
      vibe_score_destroy(score);
      did_vibrate = true;
    } else {
      prv_log_notification_vibe("skipped: no score", id);
    }
  }
  // Timestamp set after call to vibrate since if something fails,
  // its better to have no vibe blocking then vibe blocking and no vibrations.
  if (did_vibrate) {
    alerts_set_notification_vibe_timestamp();
  }
}

static bool prv_notification_is_phone_silent(Uuid *id) {
  TimelineItem item = {};
  if (!notification_storage_get(id, &item)) {
    return false;
  }
  const bool is_phone_silent = item.header.silent;
  timeline_item_free_allocated_buffer(&item);
  return is_phone_silent;
}

static void prv_handle_notification_added_common(Uuid *id, NotificationType type) {
  NotificationWindowData *data = &s_notification_window_data;
  prv_log_notification_vibe("received", id);

  if (!alerts_should_notify_for_type(prv_alert_type_for_notification_type(type))) {
    return;
  }

  alerts_incoming_alert_analytics();

  if (do_not_disturb_is_active() &&
      alerts_preferences_dnd_get_show_notifications() == DndNotificationModeHide) {
    prv_log_notification_vibe("skipped: hidden by DND", id);
    return;
  }

  if (type == NotificationMobile && alerts_preferences_get_notification_respect_phone_silence() &&
      prv_notification_is_phone_silent(id)) {
    prv_log_notification_vibe("skipped: silenced on the phone", id);
    return;
  }

  // will fail and return early if already init'ed.
  prv_init_notification_window(true /*is_modal*/, true /*allow_dismiss_all*/);

  if (!data->is_modal) {
    prv_log_notification_vibe("skipped: history window", id);
    return;
  }

  WindowStack *window_stack = modal_manager_get_window_stack(NOTIFICATION_PRIORITY);
  bool is_new = !window_stack_contains_window(window_stack, &data->window);
  bool in_view = window_is_on_screen(&data->window);

  prv_notification_window_add_notification(id, type);
  if (type == NotificationMobile) {
    // Whatever lays out the new card below takes this conversation, so it shows what was folded
    data->folded_conversation = prv_fold_conversation(data, id);
    data->folded_id = *id;
  }

  if (is_new) {
    data->first_notif_loaded = false;
    prv_show_peek_for_notification(data, id, true /* is_first_notification */);
    if (swap_layer_get_current_layout(&data->swap_layer)) {
      modal_window_push(&data->window, NOTIFICATION_PRIORITY, true /* animated */);
    } else {
      // No layout means the backing record couldn't be read. Pushing anyway puts
      // an empty window on screen (white, no vibe) that only Back can dismiss.
      PBL_LOG_WRN("No layout for notification; not showing the window");
    }
  } else if (in_view) {
    // Only focus the new notification if it becomes the new front of the list.
    // In DND mode notifications can get inserted into the middle of the list and we don't
    // want to change focus in this use case
    if (notifications_presented_list_current() != notifications_presented_list_first()) {
      const bool should_animate = !do_not_disturb_is_active();
      notification_window_focus_notification(id, should_animate);
    } else {
      // If we are inserting into the middle of this list, just reload the swap layer so the
      // number of notifications displayed is correct
      prv_reload_swap_layer(data);
    }
  } else {
    data->notifications_modified = true;
  }
  applib_free(data->folded_conversation);
  data->folded_conversation = nullptr;

  if (alerts_should_vibrate_for_type(prv_alert_type_for_notification_type(type))) {
    // Check if we should delay the vibration until the animation completes
    if (alerts_preferences_get_notification_vibe_delay() && data->peek_layer) {
      // Delay vibration until peek animation finishes
      if (data->pending_vibe) {
        prv_log_notification_vibe("replaced by newer notification", &data->pending_vibe_id);
      }
      prv_log_notification_vibe("deferred until peek reveal", id);
      data->pending_vibe = true;
      data->pending_vibe_id = *id;
    } else {
      // Vibe immediately
      prv_do_notification_vibe(data, id);
    }
  }

  if (alerts_should_enable_backlight_for_type(prv_alert_type_for_notification_type(type))) {
    // Check if we should delay the backlight until the animation completes (same as vibe delay)
    if (alerts_preferences_get_notification_vibe_delay() && data->peek_layer) {
      data->pending_backlight = true;
    } else {
      if (!data->color_preempted) {
        data->color_preempted = true;
        light_system_color_request();
      }
      light_enable_interaction();
    }
  }

  prv_refresh_pop_timer(data);
}

static bool prv_is_item_loaded(Uuid *id) {
  return (uuid_equal(id, notifications_presented_list_current()) ||
          uuid_equal(id, notifications_presented_list_next()));
}

static void prv_handle_reminder_updated(Uuid *id) {
  NotificationWindowData *data = &s_notification_window_data;

  // We only need to reload from flash if the item is already in memory
  // (ie. the current item or the next/peek item)
  if (data->is_modal && prv_is_item_loaded(id)) {
    prv_reload_swap_layer(data);
  }
}

void notification_window_handle_reminder(ReminderEventType type, Uuid *id) {
  switch (type) {
    case ReminderTriggered:
      prv_handle_notification_added_common(id, NotificationReminder);
      break;
    case ReminderRemoved:
      prv_handle_notification_removed_common(id, NotificationReminder);
      break;
    case ReminderUpdated:
      prv_handle_reminder_updated(id);
      break;
  }
}

static void prv_remove_if_stale(Uuid *id, NotificationType type, void *cb_data) {
  NotificationWindowData *data = cb_data;
  uint8_t status;
  if ((type == NotificationMobile) &&
      (!notification_storage_get_status(id, &status) ||
       (status & (TimelineItemStatusActioned | TimelineItemStatusDismissed)))) {
    // The id is freed with its entry
    Uuid stale_id = *id;
    prv_remove_notification(data, &stale_id, true /* close am */);
  }
}

// Notification changes were lost: drops what was removed or acted upon meanwhile. Notifications
// added meanwhile are not presented.
static void prv_handle_notifications_lost(void) {
  NotificationWindowData *data = &s_notification_window_data;
  if (!s_in_use) {
    return;
  }
  if (!data->is_modal) {
    data->notifications_modified = true;
  } else if (!data->window_frozen) {
    notifications_presented_list_each(prv_remove_if_stale, data);
  }
}

void notification_window_handle_notification(PebbleSysNotificationEvent *e) {
  if (e->lost) {
    prv_handle_notifications_lost();
    return;
  }
  if (!s_in_use && e->type != NotificationAdded) {
    return;
  }
  switch (e->type) {
    case NotificationActionResult:
      if (e->action_result) {
        prv_handle_action_result(e->action_result);
      }
      break;
    case NotificationAdded:
      prv_handle_notification_added_common(&e->notification_id, NotificationMobile);
      break;
    case NotificationActedUpon:
      prv_handle_notification_acted_upon(&e->notification_id);
      break;
    case NotificationRemoved:
      prv_handle_notification_removed_common(&e->notification_id, NotificationMobile);
      break;
  }
}

void notification_window_handle_dnd_event(bool is_active) {
  if (!s_notification_window_data.is_modal || !s_in_use) {
    return;
  }

  prv_dnd_status_changed(is_active);

  if (is_active) {
    prv_setup_reminder_watchdog(&s_notification_window_data);
  } else {
    prv_cancel_reminder_watchdog(&s_notification_window_data);
  }

  if (prv_should_pop_due_to_inactivity()) {
    // Re-schedule the window pop timer after leaving DND mode
    prv_refresh_pop_timer(&s_notification_window_data);
  }
}

// This function is only used by the notifications_app.
// When it calls this function, it knows it is a valid notification already.
void app_notification_window_add_new_notification_by_id(Uuid *id) {
  if (do_not_disturb_is_active()) {
    return;
  }

  NotificationWindowData *data = &s_notification_window_data;
  if (!s_in_use || data->is_modal) {
    return;
  }

  bool should_focus = (app_window_stack_get_top_window() == &data->window);
  notification_window_add_notification_by_id(id);
  applib_free(prv_fold_conversation(data, id));
  // Folding may have dropped the card shown under an action menu
  data->notifications_modified = true;
  if (should_focus) {
    const bool animated = true;
    notification_window_focus_notification(id, animated);
  }
}

// This function is only used by the notifications_app.
// When it calls this function, it knows it is a valid notification already.
void app_notification_window_remove_notification_by_id(Uuid *id) {
  NotificationWindowData *data = &s_notification_window_data;
  if (!s_in_use || data->is_modal) {
    return;
  }

  prv_remove_notification(data, id, true /* close am */);
}
