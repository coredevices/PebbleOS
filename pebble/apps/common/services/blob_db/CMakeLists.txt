# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sources
  api.c
  app_db.c
  app_glance_db.c
  contacts_db.c
  endpoint.c
  endpoint2.c
  endpoint_private.c
  faithful.c
  health_db.c
  ios_notif_pref_db.c
  notif_db.c
  pin_db.c
  prefs_db.c
  reminder_db.c
  settings_blob_db.c
  sync.c
  sync_util.c
  timeline_item_storage.c
  util.c
  watch_app_prefs_db.c
)
if(CONFIG_SERVICE_WEATHER)
  list(APPEND sources weather_db.c)
endif()
if(CONFIG_SERVICE_SEND_TEXT_SERVICE)
  list(APPEND sources chat_wire.c chat_db.c)
endif()
pbl_library()
pbl_library_sources(${sources})
