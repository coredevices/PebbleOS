# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_ancs_pebble_actions
  MODULES settings timeline_item time rand
  SOURCES
    pebble/src/ui/preferred_durations.c
    pebble/src/services/blob_db/ios_notif_pref_db.c
    pebble/src/services/notifications/ancs/ancs_filtering.c
    pebble/src/services/notifications/ancs/ancs_item.c
    pebble/src/services/notifications/ancs/ancs_notifications.c
    pebble/src/services/notifications/ancs/ancs_notifications_util.c
    pebble/src/services/notifications/ancs/ancs_phone_call.c
    pebble/src/services/timeline/actions_endpoint.c
    pebble/src/services/timeline/timeline.c
    pebble/src/services/timeline/timeline_actions.c
)

pebble_unit_test(test_timeline_actions
  MODULES timeline_item time
  SOURCES
    pebble/src/ui/preferred_durations.c
    pebble/src/services/timeline/actions_endpoint.c
    pebble/src/services/timeline/timeline.c
    pebble/src/services/timeline/timeline_actions.c
)

pebble_unit_test(test_timeline_actions_flow
  MODULES gtypes timeline_item time
  SOURCES
    pebble/src/subsys/graphics/ui/action_menu_hierarchy.c
    pebble/src/ui/preferred_durations.c
    pebble/src/services/timeline/timeline_actions.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_MIC
)
