/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/pp/send.h>

#include <pbl_test.h>
#include <pebble/resource/language_pack.h>
#include <pebble/services/language_pack_protocol.h>
#include <pebble/services/system_message.h>
#include <pebble/shell/prefs.h>

static bool s_present[4];
static bool s_valid[4];
static bool s_fonts[4];
static uint8_t s_response[164];
static size_t s_length;
static ShellLanguage s_language;
static int s_removed;

bool language_pack_get_info(uint8_t slot, struct pbl_i18n_catalog_info *info) {
  if (slot >= 4 || !s_valid[slot]) {
    return false;
  }
  *info = (struct pbl_i18n_catalog_info){.locale = "fr_FR", .name = "Français", .version = 0x1234};
  return true;
}

bool language_pack_has_fonts(uint8_t slot) {
  return slot < 4 && s_fonts[slot];
}

bool language_pack_is_installed(uint8_t slot) {
  return slot < 4 && s_present[slot];
}

bool language_pack_remove(uint8_t slot) {
  if (!language_pack_is_installed(slot)) {
    return false;
  }
  s_present[slot] = false;
  s_valid[slot] = false;
  s_fonts[slot] = false;
  s_removed = slot;
  return true;
}

ShellLanguage shell_prefs_get_language(void) {
  return s_language;
}

bool shell_prefs_get_language_english(void) {
  return s_language == ShellLanguageEnglish;
}

void shell_prefs_set_language(ShellLanguage language) {
  s_language = language;
}

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                size_t length, uint32_t timeout) {
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_SYSTEM_MESSAGE);
  pbl_test_assert(length <= sizeof(s_response));
  memcpy(s_response, data, length);
  s_length = length;
  return 0;
}

PBL_TEST_SETUP(language_pack_protocol) {
  memset(s_present, 0, sizeof(s_present));
  memset(s_valid, 0, sizeof(s_valid));
  memset(s_fonts, 0, sizeof(s_fonts));
  s_present[0] = s_valid[0] = true;
  s_present[2] = true;
  s_language = ShellLanguageEnglish;
  s_removed = -1;
  s_length = 0;
}

PBL_TEST(language_pack_protocol, lists_valid_invalid_and_empty_slots) {
  const uint8_t request[] = {0, SysMsgLanguagePacks, 7};
  language_pack_protocol_handle_list(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 164);
  pbl_test_assert_eq(s_response[1], SysMsgLanguagePacksResponse);
  pbl_test_assert_eq(s_response[2], 7);
  pbl_test_assert_eq(s_response[3], 0xff);
  pbl_test_assert_eq(s_response[5], 7);
  pbl_test_assert_eq(s_response[6], 0x34);
  pbl_test_assert_eq(s_response[7], 0x12);
  pbl_test_assert_str_eq((char *)s_response + 8, "fr_FR");
  pbl_test_assert_str_eq((char *)s_response + 14, "Français");
  pbl_test_assert_eq(s_response[45], 0);
  pbl_test_assert_eq(s_response[84], 2);
  pbl_test_assert_eq(s_response[85], 1);
}

PBL_TEST(language_pack_protocol, lists_font_only_pack_as_readable) {
  s_present[1] = s_fonts[1] = true;
  s_language = ShellLanguagePack1;
  const uint8_t request[] = {0, SysMsgLanguagePacks, 7};
  language_pack_protocol_handle_list(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[3], 0xff);
  pbl_test_assert_eq(s_response[45], 3);
  pbl_test_assert_eq(s_response[46], 0);
  pbl_test_assert_eq(s_response[47], 0);
  pbl_test_assert_str_eq((char *)s_response + 48, "");
}

PBL_TEST(language_pack_protocol, removes_font_only_pack) {
  s_present[1] = s_fonts[1] = true;
  const uint8_t request[] = {0, SysMsgLanguagePackRemove, 9, 1, 0, 0, 0, 0, 0, 0, 0, 0};
  language_pack_protocol_handle_remove(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert_eq(s_removed, 1);
}

PBL_TEST(language_pack_protocol, rejects_selecting_font_only_pack) {
  s_present[1] = s_fonts[1] = true;
  const uint8_t request[] = {0, SysMsgLanguageSelect, 12, 1, 0, 0, 0, 0, 0, 0, 0, 0};
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[4], 0);
  pbl_test_assert_eq(s_language, ShellLanguageEnglish);
}

PBL_TEST(language_pack_protocol, reports_active_translation_slot) {
  s_present[3] = s_valid[3] = true;
  s_language = ShellLanguagePack3;
  const uint8_t request[] = {0, SysMsgLanguagePacks, 8};
  language_pack_protocol_handle_list(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[3], 3);
}

PBL_TEST(language_pack_protocol, removes_matching_pack) {
  const uint8_t request[] = {0, SysMsgLanguagePackRemove, 9, 0, 0x34, 0x12, 'f', 'r', '_', 'F', 'R',
                             0};
  language_pack_protocol_handle_remove(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[2], 9);
  pbl_test_assert_eq(s_response[3], 0);
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert_eq(s_removed, 0);
}

PBL_TEST(language_pack_protocol, rejects_stale_metadata) {
  const uint8_t request[] = {0, SysMsgLanguagePackRemove, 9, 0, 1, 0, 'f', 'r', '_', 'F', 'R', 0};
  language_pack_protocol_handle_remove(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[4], 0);
  pbl_test_assert_eq(s_removed, -1);
}

PBL_TEST(language_pack_protocol, removes_with_future_trailing_fields) {
  const uint8_t request[] = {
    0, SysMsgLanguagePackRemove, 9, 0, 0x34, 0x12, 'f', 'r', '_', 'F', 'R', 0, 0xab, 0xcd
  };
  language_pack_protocol_handle_remove(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[1], SysMsgLanguagePackRemoveResponse);
  pbl_test_assert_eq(s_response[2], 9);
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert_eq(s_removed, 0);
}

PBL_TEST(language_pack_protocol, selects_with_future_trailing_fields) {
  const uint8_t request[] = {
    0, SysMsgLanguageSelect, 10, 0, 0x34, 0x12, 'f', 'r', '_', 'F', 'R', 0, 0xab, 0xcd
  };
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[1], SysMsgLanguageSelectResponse);
  pbl_test_assert_eq(s_response[2], 10);
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert_eq(s_language, ShellLanguageInstalledPack);
}

PBL_TEST(language_pack_protocol, removes_invalid_pack) {
  const uint8_t request[] = {0, SysMsgLanguagePackRemove, 9, 2, 0, 0, 0, 0, 0, 0, 0, 0};
  language_pack_protocol_handle_remove(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert_eq(s_removed, 2);
}

PBL_TEST(language_pack_protocol, answers_malformed_removal) {
  uint8_t request[] = {0, SysMsgLanguagePackRemove, 9, 4, 0, 0, 0, 0, 0, 0, 0, 0};
  language_pack_protocol_handle_remove(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[1], SysMsgLanguagePackRemoveResponse);
  pbl_test_assert_eq(s_response[2], 9);
  pbl_test_assert_eq(s_response[3], 4);
  pbl_test_assert_eq(s_response[4], 0);
  request[3] = 0;
  s_length = 0;
  language_pack_protocol_handle_remove(NULL, request, sizeof(request) - 1);
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[4], 0);
  s_length = 0;
  language_pack_protocol_handle_remove(NULL, request, 2);
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[2], 0);
  pbl_test_assert_eq(s_response[3], 0xff);
  pbl_test_assert_eq(s_removed, -1);
}

PBL_TEST(language_pack_protocol, lists_without_token) {
  const uint8_t request[] = {0, SysMsgLanguagePacks};
  language_pack_protocol_handle_list(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 164);
  pbl_test_assert_eq(s_response[2], 0);
}

PBL_TEST(language_pack_protocol, selects_pack_without_removing_fonts) {
  s_present[3] = s_valid[3] = true;
  const uint8_t request[] = {0, SysMsgLanguageSelect, 10, 3, 0x34, 0x12, 'f', 'r', '_', 'F', 'R',
                             0};
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_language, ShellLanguagePack3);
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[1], SysMsgLanguageSelectResponse);
  pbl_test_assert_eq(s_response[2], 10);
  pbl_test_assert_eq(s_response[3], 3);
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert(s_present[0] && s_present[2] && s_present[3]);
  pbl_test_assert_eq(s_removed, -1);
}

PBL_TEST(language_pack_protocol, selects_english_without_removing_fonts) {
  s_language = ShellLanguageInstalledPack;
  const uint8_t request[] = {0, SysMsgLanguageSelect, 11, 0xff, 0, 0, 0, 0, 0, 0, 0, 0};
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_language, ShellLanguageEnglish);
  pbl_test_assert_eq(s_response[4], 1);
  pbl_test_assert(s_present[0] && s_present[2]);
}

PBL_TEST(language_pack_protocol, rejects_invalid_and_stale_language_selection) {
  uint8_t request[] = {0, SysMsgLanguageSelect, 12, 0, 1, 0, 'f', 'r', '_', 'F', 'R', 0};
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_language, ShellLanguageEnglish);
  pbl_test_assert_eq(s_response[4], 0);
  memset(request + 4, 0, 8);
  request[3] = 2;
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_response[4], 0);
  pbl_test_assert_eq(s_language, ShellLanguageEnglish);
}

PBL_TEST(language_pack_protocol, answers_malformed_language_selection) {
  uint8_t request[] = {0, SysMsgLanguageSelect, 13, 4, 0, 0, 0, 0, 0, 0, 0, 0};
  language_pack_protocol_handle_select(NULL, request, sizeof(request));
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[1], SysMsgLanguageSelectResponse);
  pbl_test_assert_eq(s_response[4], 0);
  request[3] = 0xff;
  s_length = 0;
  language_pack_protocol_handle_select(NULL, request, sizeof(request) - 1);
  pbl_test_assert_eq(s_length, 5);
  pbl_test_assert_eq(s_response[2], 13);
  pbl_test_assert_eq(s_response[4], 0);
  pbl_test_assert_eq(s_language, ShellLanguageEnglish);
}
