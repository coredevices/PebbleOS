/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "prefs_sync.h"

#include <pbl/logging/logging.h>

#include <pebble/observers/observers.h>
#include <pebble/services/app_session.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/settings_blob_db.h>
#include <pebble/services/blob_db/sync.h>
#include <pebble/services/debounced_connection_service.h>

//! Prefs Sync using BlobDB
//!
//! Settings are now synced via BlobDB with database ID 0x0F (BlobDBIdSettings).
//!
//! The whitelist filtering and sync logic are implemented in:
//!   services/blob_db/settings_blob_db.c
//!
//! This module simply triggers BlobDB sync when the phone connects.

static bool s_sync_initialized = false;
static bool s_is_connected = false;
static struct observer s_connection_observer;
static struct observer s_capabilities_observer;
static bool s_settings_sync_supported;

//! Try to start settings sync if conditions are met
static void prv_try_start_sync(void) {
  if (!s_is_connected) {
    return;
  }

  if (!settings_blob_db_phone_supports_sync()) {
    PBL_LOG_DBG("Phone doesn't support settings sync");
    return;
  }

  blob_db_sync_db(BlobDBIdSettings);
}

//! Connection state change callback
static void prv_connection_handler(void *data, void *context) {
  bool connected = comm_session_event_unpack(data).is_open;
  s_is_connected = connected;

  if (connected) {
    // Try to sync - capabilities may already be cached from previous connection
    prv_try_start_sync();
  }
}

static bool prv_settings_sync_supported(void) {
  struct pbl_pp_capabilities capabilities;

  app_session_get_system_capabilities(&capabilities);
  return capabilities.settings_sync_support;
}

//! Capabilities changed callback - triggers sync when phone reports settings_sync_support
static void prv_capabilities_handler(void *data, void *context) {
  // Check if the settings_sync_support capability changed
  const bool supported = prv_settings_sync_supported();
  if (supported != s_settings_sync_supported) {
    s_settings_sync_supported = supported;
    prv_try_start_sync();
  }
}

// Public API

void prefs_sync_init(void) {
  if (s_sync_initialized) {
    return;
  }

  // Subscribe to connection events
  s_connection_observer = (struct observer){
    .observers = &debounced_connection_observers,
    .fn = prv_connection_handler,
  };
  observer_add(&s_connection_observer);

  // Observe capabilities changes - notified when phone sends version response
  s_capabilities_observer = (struct observer){
    .observers = &app_session_system_capabilities_observers,
    .fn = prv_capabilities_handler,
  };
  s_settings_sync_supported = prv_settings_sync_supported();
  observer_add(&s_capabilities_observer);

  // Start with disconnected state - will be updated when we receive connection events
  s_is_connected = false;

  s_sync_initialized = true;
}

void prefs_sync_deinit(void) {
  if (!s_sync_initialized) {
    return;
  }

  // Unsubscribe from events
  observer_remove(&s_connection_observer);
  observer_remove(&s_capabilities_observer);

  s_sync_initialized = false;
  s_is_connected = false;
}

void prefs_sync_trigger(void) {
  if (!s_sync_initialized) {
    PBL_LOG_WRN("Prefs sync not initialized");
    return;
  }

  if (!s_is_connected) {
    PBL_LOG_WRN("Not connected to phone, cannot sync");
    return;
  }

  // Check if the phone supports settings sync
  if (!settings_blob_db_phone_supports_sync()) {
    PBL_LOG_WRN("Phone doesn't support settings sync");
    return;
  }

  PBL_LOG_DBG("Manually triggering settings sync via BlobDB");

  blob_db_sync_db(BlobDBIdSettings);
}
