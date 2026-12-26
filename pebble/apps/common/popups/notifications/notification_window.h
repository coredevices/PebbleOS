/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/work.h>

#include <pebble/apps/system/timeline/peek_layer.h>
#include <pebble/graphics/ui/action_menu_window.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/timeline/notification_layout.h>
#include <pebble/services/timeline/swap_layer.h>

typedef struct NotificationWindowData {
  Window window;

  struct pbl_wallclock_work reminder_watchdog; // Clear stale reminders once a minute

  EventedTimerID pop_timer_id; //!< Timer that automatically pops us in case of inactivity.
  bool pop_timer_is_final;     // true, if pop_timer_id cannot be rescheduled anymore

  bool is_modal;
  bool allow_dismiss_all;
  bool window_frozen; // Don't pop when performing an action via a hotkey until the action completes
  bool first_notif_loaded;
  bool pills_shown;

  // Conversation gathered to fold a new notification's earlier cards, handed to its layout
  NotificationConversation *folded_conversation;
  Uuid folded_id;
  //! A message picked in the Notifications app that open_card shows
  Uuid open_at;
  Uuid open_card;
  bool has_open_at;

  // Used to keep track of when a notification is modified from a different (event)
  // task, so the reload only occurs in the correct task when something changes
  bool notifications_modified;

  // nothing but rendering the action button
  Layer action_button_layer;

  Uuid notification_app_id; //!< app id for loading custom notification icons

  PeekLayer *peek_layer;
  //! Banner title drawn in the peek layer while it collapses into the banner
  Layer peek_banner_title_layer;
  //! Layout the active peek was built for; cleared if swapped out mid-peek
  LayoutLayer *peek_banner_layout;
#if PBL_ROUND
  //! Where the name waits on the splash, and where its line is in the card
  int16_t peek_name_splash_y;
  int16_t peek_name_line_y;
#endif
  TimelineResourceInfo peek_icon_info;
  EventedTimerID peek_layer_timer;
  Animation *peek_animation;

  // Handles the multiple layers
  SwapLayer swap_layer;
#ifdef CONFIG_TOUCH
  EventedTimerID pill_hold_timer; //!< Fills the held pill; it acts when full
  uint16_t pill_hold_ms;
  /** A pill just acted and its closing pulse is playing: unload leaves it be. */
  bool pill_pulse_playing;
#endif
  StatusBarLayer status_layer;
  ActionMenu *action_menu;

  // Icon in status bar if in DND.
  // TODO: move into StatusBarLayer once it supports icons
  Layer dnd_icon_layer;
  GBitmap dnd_icon;
  bool dnd_icon_visible;

  // Delayed vibration support - vibe at end of animation instead of immediately
  bool pending_vibe;
  Uuid pending_vibe_id;
  bool pending_backlight;

  // Set once we've pushed a modal color preempt for this notification's
  // backlight pulse, so window_unload knows to balance it with a pop.
  bool color_preempted;
} NotificationWindowData;
