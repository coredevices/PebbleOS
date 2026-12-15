# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_app_message_receiver
  SOURCES
    pebble/apps/common/applib/app_inbox.c
    pebble/apps/common/applib/app_message/app_message_receiver.c
    pebble/apps/common/services/app_message/app_message_receiver.c
    pebble/apps/common/services/app_inbox_service/service.c
  OVERRIDES applib_malloc
)

pebble_unit_test(test_app_message_sender
  SOURCES
    pebble/apps/common/services/app_message/app_message_sender.c
    subsys/pp/send_queue.c
)

pebble_unit_test(test_app_session_capabilities
  SOURCES
    pebble/apps/common/services/app_session/capabilities.c
)

pebble_unit_test(test_app_session_syscalls
  SOURCES
    pebble/apps/common/services/app_session/app_session_syscalls.c
    pebble/apps/common/services/app_session/send.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
  FUZZ
)
