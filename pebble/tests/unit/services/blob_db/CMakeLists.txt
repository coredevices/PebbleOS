# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_timeline
  MODULES timeline_item time
  SOURCES
    pebble/apps/common/services/blob_db/pin_db.c
    pebble/apps/common/services/blob_db/sync_util.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/timeline/timeline.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
  OVERRIDES applib_malloc
)

pebble_unit_test(test_pin_db
  MODULES timeline_item time
  SOURCES
    pebble/apps/common/services/blob_db/pin_db.c
    pebble/apps/common/services/blob_db/sync_util.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/blob_db/util.c
    pebble/tests/unit/support/fakes/fake_blobdb.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_session.c
    pebble/tests/unit/support/fakes/fake_settings.c
    pebble/tests/unit/support/fakes/ram_storage.c
    pebble/tests/unit/support/fakes/test_db.c
)

pebble_unit_test(test_timeline_item_storage
  MODULES settings timeline_item time
  SOURCES
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    tests/unit/support/fakes/fake_rtc.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_blob_db_sync
  SOURCES
    pebble/apps/common/services/blob_db/util.c
    pebble/apps/common/services/blob_db/sync.c
    pebble/tests/unit/support/fakes/ram_storage.c
    pebble/tests/unit/support/fakes/test_db.c
    pebble/tests/unit/support/fakes/fake_blobdb.c
)

pebble_unit_test(test_blob_db_endpoint
  MODULES timeline_item
  SOURCES
    pebble/apps/common/services/blob_db/api.c
    pebble/apps/common/services/blob_db/endpoint.c
    pebble/apps/common/services/blob_db/endpoint_private.c
    pebble/apps/common/services/blob_db/util.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_blob_db2_endpoint
  SOURCES
    pebble/apps/common/services/blob_db/api.c
    pebble/apps/common/services/blob_db/endpoint2.c
    pebble/apps/common/services/blob_db/endpoint_private.c
    pebble/apps/common/services/blob_db/util.c
)

pebble_unit_test(test_blob_db_api
  SOURCES
    pebble/apps/common/services/blob_db/api.c
)

pebble_unit_test(test_app_db
  MODULES settings rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/app_db.c
)

pebble_unit_test(test_app_glance_db
  SOURCES
    pebble/apps/common/services/blob_db/app_glance_db.c
    pebble/apps/common/services/timeline/attribute.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_contacts_db
  MODULES settings rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/contacts_db.c
)

pebble_unit_test(test_watch_app_prefs_db
  MODULES settings rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/watch_app_prefs_db.c
)

pebble_unit_test(test_reminder_db
  MODULES timeline_item time rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
    pebble/apps/common/services/blob_db/reminder_db.c
    pebble/apps/common/services/blob_db/sync_util.c
    pebble/apps/common/services/blob_db/api.c
    pebble/apps/common/services/blob_db/endpoint.c
    pebble/apps/common/services/blob_db/endpoint_private.c
    pebble/apps/common/services/blob_db/util.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_notif_db
  MODULES pfs timeline_item time rand
  SOURCES
    pebble/tests/unit/support/fakes/fake_kernel_services_notifications.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/notifications/notification_storage.c
    pebble/apps/common/services/blob_db/notif_db.c
)

pebble_unit_test(test_weather_db
  MODULES settings time
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/weather_db.c
    pebble/tests/unit/services/blob_db/weather_data_shared.c
)

pebble_unit_test(test_prefs_db
  MODULES settings time rand
  SOURCES
    pebble/apps/common/services/blob_db/prefs_db.c
    pebble/apps/normal/shell/normal/prefs.c
    pebble/tests/unit/support/stubs/stubs_system_resource.c
    pebble/tests/unit/support/fakes/fake_accel_service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES
    CONFIG_ALS_BITS=12
    CONFIG_SERVICE_LIGHT_DARK_THRESHOLD=0
    CONFIG_SERVICE_ACCEL_MANAGER_DEFAULT_SENSITIVITY=55
)

pebble_unit_test(test_ios_notif_pref_db
  MODULES timeline_item time rand
  SOURCES
    lib/util/uuid.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
    pebble/apps/common/services/blob_db/sync_util.c
    pebble/apps/common/services/blob_db/ios_notif_pref_db.c
)

pebble_unit_test(test_health_db
  MODULES time
  SOURCES
    pebble/tests/unit/support/fakes/fake_settings.c
    pebble/apps/common/services/blob_db/health_db.c
)

pebble_unit_test(test_settings_blob_db
  MODULES settings time
  SOURCES
    pebble/apps/common/services/blob_db/settings_blob_db.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_chat
  MODULES settings rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/chat_db.c
    pebble/apps/common/services/blob_db/chat_wire.c
)

pebble_unit_test(test_chat_endpoint
  SOURCES
    tests/unit/support/fakes/fake_session.c
    pebble/apps/common/services/blob_db/chat_wire.c
    pebble/apps/common/services/send_text_service/chat.c
)
