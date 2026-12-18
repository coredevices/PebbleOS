# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_chat_warp
  SOURCES
    pebble/apps/common/services/timeline/chat_warp_map.c
)

pebble_unit_test(test_kb_words
  SOURCES
    pebble/apps/normal/system/chat/kb_words.c
  INCLUDES pebble/apps/normal/system/chat
  DEFINES PBL_PLATFORM_EMERY=1 RESOURCE_ID_CHAT_KB_WORDS=0
          "KB_WORDS_RAW=\"${PBL_BASE}/pebble/apps/normal/resources/base/raw/chat_kb_words.raw\""
)
