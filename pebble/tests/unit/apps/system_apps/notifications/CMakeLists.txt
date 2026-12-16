# SPDX-FileCopyrightText: 2026 Aliaksandr Karnilovich
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_notifications_history
  SOURCES
    pebble/src/apps/system/notifications_history.c
    pebble/src/services/notifications/notification_conversation.c
    lib/util/string.c
)
