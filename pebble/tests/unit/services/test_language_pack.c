/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/i18n/i18n.h>
#include <pbl/notify/notify.h>

#include <pbl_test.h>
#include <pebble/core/events.h>
#include <pebble/resource/language_pack.h>
#include <pebble/services/language_pack.h>
#include <pebble/shell/prefs.h>
#include <resource/resource_ids.auto.h>
#include <support/fixtures/load_test_resources.h>

// Fakes
////////////////////////////////////
#include <fake_pfs.h>
#include <fake_spi_flash.h>

// Stubs
////////////////////////////////////

// Fakes
/////////////////////////
static bool s_is_english = false;
bool shell_prefs_get_language_english(void) {
  return s_is_english;
}
void shell_prefs_set_language_english(bool english) {
  s_is_english = english;
}
static ShellLanguage s_language;
ShellLanguage shell_prefs_get_language(void) {
  return s_language;
}
void shell_prefs_set_language(ShellLanguage language) {
  s_language = language;
  shell_prefs_set_language_english(language == ShellLanguageEnglish);
  const uint8_t slot = shell_language_pack_slot(language);
  language_pack_set_resource(
      language_pack_resource_id(slot, RESOURCE_ID_STRINGS, RESOURCE_ID_STRINGS));
}

void launcher_task_add_callback(void (*callback)(void *data), void *data) {
  callback(data);
}

static int s_num_language_change_events;
static uint32_t s_language_id;
static void prv_language_changed(const struct pbl_notify_channel *chan) {
  s_num_language_change_events++;
  pbl_notify_read(chan, &s_language_id);
}

// Runs the listener's work items as soon as they are submitted
static struct pbl_workq s_inline_q;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  if (q == &s_inline_q) {
    work->fn(work);
  }
  return true;
}

PBL_NOTIFY_LISTENER_DEFINE(test_language, language_pack_language, prv_language_changed,
                           &s_inline_q);

// Setup
/////////////////////////
PBL_TEST_SETUP(language_pack) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, FRENCH_FIXTURE_NAME, "/lang");
  s_language = ShellLanguageInstalledPack;
  shell_prefs_set_language_english(false);
  language_pack_set_resource(RESOURCE_ID_STRINGS);
}

PBL_TEST_TEARDOWN(language_pack) {
}

PBL_TEST(language_pack, music) {
  const char *first = pbl_i18n_get("Music", (void *)0x12345);
  pbl_test_assert(strcmp(first, "Musique") == 0);
  const char *second = pbl_i18n_get("Music", (void *)0x12345);
  pbl_test_assert(first == second);
  const char *third = pbl_i18n_get("Music", (void *)0xdeadbeef);
  pbl_test_assert(first != third);
  pbl_i18n_free_all((void *)0x12345);
  pbl_test_assert(pbl_i18n_get("Music", (void *)0xdeadbeef) == third);
  pbl_i18n_free_all((void *)0xdeadbeef);
  // this should be a no-op
  pbl_i18n_free("Music", __FILE__);
}

PBL_TEST(language_pack, locale) {
  pbl_test_assert(strcmp(pbl_i18n_get_locale(), "fr_FR") == 0);
  pbl_test_assert_eq(pbl_i18n_get_version(), 24);
}

PBL_TEST(language_pack, english_with_installed_pack) {
  shell_prefs_set_language_english(true);
  language_pack_set_resource(RESOURCE_ID_STRINGS);

  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "en_US");
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Music");
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(language_pack, english_without_installed_pack) {
  pbl_test_assert_eq(pbl_fs_unlink("/lang"), 0);
  language_pack_set_resource(RESOURCE_ID_STRINGS);

  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "en_US");
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Music");
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(language_pack, get_with_buffer) {
  const uint32_t LEN = 20;
  char buffer[LEN];
  pbl_i18n_get_with_buffer("Music", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "Musique");

  pbl_i18n_get_with_buffer("abcd abcd abcd abcd", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "abcd abcd abcd abcd");
  pbl_test_assert_eq(buffer[LEN - 1], '\0');

  // copied LEN to buffer, i18n should forcibly NULL terminate the buffer
  pbl_i18n_get_with_buffer("abcd abcd abcd abcdX", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "abcd abcd abcd abcd");
  pbl_test_assert_eq(buffer[LEN - 1], '\0');

  // Make sure we truncate correctly
  pbl_i18n_get_with_buffer("Music", buffer, 3);
  pbl_test_assert_str_eq(buffer, "Mu");
}

PBL_TEST(language_pack, get_length) {
  const char *first = pbl_i18n_get("Music", __FILE__);
  pbl_test_assert_eq(strlen(first), pbl_i18n_get_length("Music"));
  pbl_i18n_free("Music", __FILE__);

  const char *str = "abcd abcd abcd abcd";
  first = pbl_i18n_get(str, __FILE__);
  pbl_test_assert_eq(strlen(first), pbl_i18n_get_length(str));
  pbl_i18n_free(str, __FILE__);
}

PBL_TEST(language_pack, ctxt_get) {
  const char *ctxt_txt_1 = pbl_i18n_ctx_noop("Notifications", "Enabled");
  const char *ctxt_txt_2 = pbl_i18n_ctx_noop("Quiet Time", "Enabled");

  const char *first = pbl_i18n_ctx_get("Notifications", "Enabled", __FILE__);
  pbl_test_assert(strcmp(first, "Activée") == 0);
  const char *second = pbl_i18n_ctx_get("Quiet Time", "Enabled", __FILE__);
  pbl_test_assert(strcmp(second, "Activé") == 0);
  const char *third = pbl_i18n_get(ctxt_txt_1, __FILE__);
  pbl_test_assert(third == first);
  const char *fourth = pbl_i18n_get(ctxt_txt_2, __FILE__);
  pbl_test_assert(fourth == second);

  pbl_i18n_free(ctxt_txt_1, __FILE__);
  pbl_i18n_ctx_free("Quiet Time", "Enabled", __FILE__);
}

PBL_TEST(language_pack, ctxt_get_length) {
  const char *first = pbl_i18n_ctx_get("badctxt", "Disabled", __FILE__);
  const char *second = pbl_i18n_ctx_get("Quiet Time", "Disabled", __FILE__);

  pbl_test_assert_eq(strlen(first), pbl_i18n_ctx_get_length("badctxt", "Disabled"));
  pbl_test_assert_eq(strlen(second), pbl_i18n_ctx_get_length("Quiet Time", "Disabled"));

  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(language_pack, ctxt_notfound) {
  const char *first = pbl_i18n_ctx_get("badctxt", "Disabled", __FILE__);
  pbl_test_assert(strcmp(first, "Disabled") == 0);
  const char *second = pbl_i18n_ctx_get("Quiet Time", "Disabled", __FILE__);
  pbl_test_assert(strcmp(second, "Désactivé") == 0);

  pbl_i18n_ctx_free("badctxt", "Disabled", __FILE__);
  pbl_i18n_ctx_free("Quiet Time", "Disabled", __FILE__);
}

PBL_TEST(language_pack, ctxt_get_with_buffer) {
  const uint32_t LEN = 20;
  char buffer[LEN];
  pbl_i18n_ctx_get_with_buffer("Notifications", "Enabled", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "Activée");

  pbl_i18n_ctx_get_with_buffer("Quiet Time", "Enabled", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "Activé");
}

PBL_TEST(language_pack, reset_language) {
  // allocate some crap, to test that freeing works
  pbl_i18n_get("Music", (void *)0x12345);
  pbl_i18n_get("abcd", (void *)0x12345);
  shell_prefs_set_language_english(true);
  language_pack_set_resource(RESOURCE_ID_STRINGS);
  // reinitialize
  test_language_pack__teardown();
  test_language_pack__setup();
}

PBL_TEST(language_pack, language_change_event) {
  s_num_language_change_events = 0;

  language_pack_set_resource(RESOURCE_ID_STRINGS);
  pbl_test_assert_eq(s_num_language_change_events, 0);

  language_pack_enable(false);
  pbl_test_assert_eq(s_num_language_change_events, 1);
  pbl_test_assert_eq(s_language_id, 0);
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Music");
  pbl_i18n_free_all(__FILE__);

  language_pack_enable(false);
  pbl_test_assert_eq(s_num_language_change_events, 1);

  language_pack_enable(true);
  pbl_test_assert_eq(s_num_language_change_events, 2);
  pbl_test_assert(s_language_id != 0);
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Musique");
  pbl_i18n_free_all(__FILE__);

  shell_prefs_set_language_english(true);
  language_pack_set_resource(RESOURCE_ID_STRINGS);
  pbl_test_assert_eq(s_num_language_change_events, 3);
}

PBL_TEST(language_pack, extra_pack_metadata_preserves_translations) {
  const char *translated = pbl_i18n_get("Music", __FILE__);
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang1");
  struct pbl_i18n_catalog_info pack;
  pbl_test_assert(language_pack_get_info(1, &pack));
  pbl_test_assert_str_eq(pack.locale, "zh_CN");
  for (size_t i = strlen(pack.name); i < sizeof(pack.name); ++i) {
    pbl_test_assert_eq(pack.name[i], 0);
  }
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "fr_FR");
  pbl_test_assert_str_eq(translated, "Musique");
  pbl_test_assert(pbl_i18n_get("Music", __FILE__) == translated);
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(language_pack, select_extra_pack_and_remove) {
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, FRENCH_FIXTURE_NAME, "/lang2");
  shell_prefs_set_language(ShellLanguagePack2);
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "fr_FR");
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Musique");
  pbl_test_assert(language_pack_remove(2));
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "en_US");
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Music");
  struct pbl_i18n_catalog_info pack;
  pbl_test_assert(language_pack_get_info(0, &pack));
  pbl_test_assert(!language_pack_get_info(2, &pack));
}

PBL_TEST(language_pack, remove_resets_selection_with_english_toggled) {
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, FRENCH_FIXTURE_NAME, "/lang2");
  shell_prefs_set_language(ShellLanguagePack2);
  shell_prefs_set_language_english(true);
  pbl_test_assert(language_pack_remove(2));
  pbl_test_assert_eq(shell_prefs_get_language(), ShellLanguageEnglish);
}

PBL_TEST(language_pack, installation_preserves_english) {
  shell_prefs_set_language(ShellLanguageEnglish);
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, FRENCH_FIXTURE_NAME, "/lang");
  pbl_test_assert(shell_prefs_get_language_english());
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "en_US");
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Music");
}

PBL_TEST(language_pack, missing_and_invalid_slots) {
  struct pbl_i18n_catalog_info pack;
  pbl_test_assert(!language_pack_get_info(1, &pack));
  pbl_test_assert(!language_pack_get_info(LANGUAGE_PACK_COUNT, &pack));
  pbl_test_assert(!language_pack_get_info(0, NULL));
  pbl_test_assert(!language_pack_remove(LANGUAGE_PACK_COUNT));
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "fr_FR");
}

PBL_TEST(language_pack, invalid_pack_remains_removable) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(fake_pfs_create(&file, "/lang3", 1), 0);
  const uint8_t invalid = 0;
  pbl_test_assert_eq(pbl_fs_write(&file, &invalid, 1), 1);
  pbl_fs_close(&file);
  struct pbl_i18n_catalog_info pack;
  pbl_test_assert(!language_pack_get_info(3, &pack));
  pbl_test_assert(language_pack_is_installed(3));
  pbl_test_assert(language_pack_remove(3));
  pbl_test_assert(!language_pack_is_installed(3));
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "fr_FR");
}
