# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_alerts_preferences
  MODULES settings
  SOURCES
    pebble/services/notifications/alerts_preferences.c
)

pebble_unit_test(test_notification_storage
  MODULES pfs timeline_item time rand
  SOURCES
    pebble/services/notifications/notification_storage.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_ancs_notifications
  MODULES timeline_item time
  SOURCES
    pebble/services/notifications/ancs/ancs_notifications.c
    pebble/services/notifications/ancs/ancs_notifications_util.c
    pebble/services/notifications/ancs/ancs_item.c
    pebble/services/notifications/ancs/ancs_phone_call.c
    pebble/services/phone_call/util.c
    pebble/applib/fonts/codepoint.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_unit_test(test_ancs_notifications_util
  MODULES time
  SOURCES
    pebble/services/notifications/ancs/ancs_notifications_util.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_ancs_filtering
  MODULES time
  SOURCES
    pebble/services/notifications/ancs/ancs_filtering.c
    pebble/services/timeline/attribute.c
    pebble/services/timeline/attributes_actions.c
    pebble/services/timeline/attribute_group.c
)

pebble_unit_test(test_nexmo
  MODULES time
  SOURCES
    pebble/services/notifications/ancs/nexmo.c
    pebble/services/notifications/ancs/ancs_notifications_util.c
    pebble/services/timeline/attribute.c
    pebble/services/timeline/attributes_actions.c
    pebble/services/timeline/attribute_group.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_ancs
  MODULES timeline_item time rand
  SOURCES
    pebble/services/notifications/ancs/ancs.c
    pebble/services/notifications/ancs/ancs_app_name_storage.c
    subsys/bluetooth/clients/ancs/ancs.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_gattc_service.c
    pebble/tests/unit/support/fakes/fake_kernel_services_notifications.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/services/notifications/ancs/ancs_notifications.c
    pebble/services/notifications/ancs/ancs_notifications_util.c
    pebble/services/notifications/ancs/ancs_item.c
    pebble/services/notifications/ancs/ancs_filtering.c
    pebble/services/notifications/ancs/ancs_phone_call.c
  INCLUDES third_party/nimble/mynewt-nimble/nimble/host/include
)

pebble_unit_test(test_notifications
  SOURCES
    pebble/services/notifications/notifications.c
    pebble/tests/unit/support/fakes/fake_events.c
)
