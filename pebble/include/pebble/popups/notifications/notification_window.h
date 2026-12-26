/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/timeline/reminders.h>

void notification_window_service_init(void);

void notification_window_init(bool is_modal);

void notification_window_init_history(bool allow_dismiss_all);

void notification_window_show(void);

bool notification_window_is_modal(void);

/** @brief Close the notification popup if it is showing; its notifications stay in the list. KernelMain only. */
void notification_window_hide_modal(void);

void notification_window_handle_notification(PebbleSysNotificationEvent *e);

void notification_window_handle_reminder(ReminderEventType type, Uuid *id);

void notification_window_handle_dnd_event(bool is_active);

void notification_window_add_notification_by_id(Uuid *id);

//! Drops the cards of messages a newer card of their conversation shows.
void notification_window_fold_conversations(void);

void notification_window_focus_notification(Uuid *id, bool animated);

void app_notification_window_add_new_notification_by_id(Uuid *id);

void app_notification_window_remove_notification_by_id(Uuid *id);
