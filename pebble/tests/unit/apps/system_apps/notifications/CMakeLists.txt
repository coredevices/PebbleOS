# SPDX-FileCopyrightText: 2026 Aliaksandr Karnilovich
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_notifications_history
  SOURCES
    pebble/apps/normal/system/notifications_history.c
    pebble/apps/common/services/notifications/notification_conversation.c
    lib/util/string.c
)
