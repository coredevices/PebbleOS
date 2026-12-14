/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pebble/services/blob_db/api.h>

#define SHELL_PREFS_FILE_NAME "/shellpref"
// A full page would be ideal, but requesting such a size can end up using two pages
#define SHELL_PREFS_FILE_LEN (2048)

// Keys stored by both the normal and SDK shells
#define PREF_KEY_CLOCK_24H              "clock24h"
#define PREF_KEY_DEFAULT_WATCHFACE      "watchface"
#define PREF_KEY_LEGACY_APP_RENDER_MODE "legacyAppRenderMode"

//! Load the preferences from the backing store.
void shell_prefs_init(void);

//! Update the backing store for the given preference.
//! @param[in] key the preference's name, as defined in prefs.c
//! @param[in] key_len the length of key
//! @param[in] value pointer to the new value
//! @param[in] value_len the length of the value
//! @return true on success, false if failure
bool prefs_private_write_backing(const uint8_t *key, size_t key_len, const void *value,
                                 int value_len);

//! Get the length of a preference's value as stored in the backing store
//! @param[in] key the preference's name, as defined in prefs.c
//! @param[in] key_len the length of key
//! @return the >0 length upon success, or 0 if the preference was not found
int prefs_private_get_backing_len(const uint8_t *key, size_t key_len);

//! Read the value of a preference from the backing store.
//! @param[in] key the preference's name, as defined in prefs.c
//! @param[in] key_len the length of key
//! @param[out] value the value will be written into this pointer
//! @param[in] value_len the length of the value
//! @return true on success, false if failure
bool prefs_private_read_backing(const uint8_t *key, size_t key_len, void *value, int value_len);

//! Lock the prefs mutex. Must be paired with prefs_private_unlock().
void prefs_private_lock(void);

//! Unlock the prefs mutex. Must be paired with prefs_private_lock().
void prefs_private_unlock(void);

//! Process a blobDB event issued for the prefs DB (BlobDBIdPrefs). For BlobDBEventTypeInsert
//! events, this  method will update the internal global copy of that preference based on the
//! new value that was placed into the backing store.
//! @param[in] event pointer to the blob DB event
void prefs_private_handle_blob_db_event(PebbleBlobDBEvent *event);

//! Called from Main when changes of the prefs database were lost, to read every pref again
void prefs_private_handle_blob_db_lost(void);
