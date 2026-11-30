/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/bluetooth/ancs.h>

#include <pebble/services/blob_db/ios_notif_pref_db.h>

/**
 * @defgroup services_notifications_ancs_ancs_filtering ANCS filtering
 * @ingroup services_notifications_ancs
 * @brief Per-app mute schedules and filtering rules for ANCS notifications.
 * @{
 */

/**
 * @brief Record an app in the notification preferences database.
 *
 * Adds or updates the app name, default mute, mute expiration and filtering rules attributes and
 * the last seen timestamp (at most once a day). When anything changes, the entry is written, which
 * syncs it to the phone, and @p app_notif_prefs is replaced with the updated copy.
 *
 * @param[in,out] app_notif_prefs Existing prefs for the app, or NULL. Replaced (and the old copy
 *                                freed) when updated.
 * @param app_id App identifier.
 * @param display_name App display name.
 * @param title Notification title, used as the name when there is no display name (e.g. Apple
 *              Pay).
 */
void ancs_filtering_record_app(iOSNotifPrefs **app_notif_prefs,
                               const struct pbl_bt_ancs_attr *app_id,
                               const struct pbl_bt_ancs_attr *display_name,
                               const struct pbl_bt_ancs_attr *title);

/**
 * @brief Check whether an app is muted now.
 *
 * @param app_notif_prefs Prefs of the app, may be NULL.
 * @return true if today is a muted day of the week or the mute expiration is in the future.
 */
bool ancs_filtering_is_muted(const iOSNotifPrefs *app_notif_prefs);

/**
 * @brief Get the mute days of an app.
 *
 * @param app_notif_prefs Prefs of the app, may be NULL.
 * @return MuteBitfield of muted days, MuteBitfield_None if unset.
 */
uint8_t ancs_filtering_get_mute_type(const iOSNotifPrefs *app_notif_prefs);

/**
 * @brief Check whether a notification matches one of the app's filtering rules.
 *
 * Rules do plain substring matches, optionally case-insensitive (ASCII only), against the title
 * (which includes the subtitle), the body or either. Regex rules never match.
 *
 * @param app_notif_prefs Prefs of the app, may be NULL.
 * @param title Notification title.
 * @param subtitle Notification subtitle, matched as part of the title.
 * @param body Notification body.
 * @return true if the notification should be filtered out.
 */
bool ancs_filtering_matches_rules(const iOSNotifPrefs *app_notif_prefs,
                                  const struct pbl_bt_ancs_attr *title,
                                  const struct pbl_bt_ancs_attr *subtitle,
                                  const struct pbl_bt_ancs_attr *body);

/** @} */
