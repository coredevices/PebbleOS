/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>

#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/text/resources.h>
#include <pebble/resource/language_pack.h>
#include <pebble/resource/resource.h>
#include <pebble/resource/system_resource.h>
#include <pebble/shell/prefs.h>
#include <pebble/syscall/syscall.h>
#include <resource/resource_ids.auto.h>
#include <stubs_kernel_syscall.h>
#include <stubs_logging.h>
#include <stubs_pbl_malloc.h>
#include <stubs_process_regions.h>
#include <support/fixtures/load_test_resources.h>

static ShellLanguage s_language;

ShellLanguage shell_prefs_get_language(void) {
  return s_language;
}

bool shell_prefs_get_language_english(void) {
  return s_language == ShellLanguageEnglish;
}

void main_work_call(void (*callback)(void *data), void *data) {
  callback(data);
}

void fw_reset_into_prf(void) {
  pbl_test_fail("fw_reset_into_prf");
}

void launcher_panic(uint32_t error_code) {
  pbl_test_fail("launcher_panic");
}

extern FontInfo s_system_fonts_info_table[];

static uint32_t prv_extension(uint8_t slot) {
  return language_pack_resource_id(slot, RESOURCE_ID_GOTHIC_18_EXTENDED, RESOURCE_ID_STRINGS);
}

PBL_TEST_SETUP(system_resource_language_fonts) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();
  s_language = ShellLanguageEnglish;
  pbl_test_assert_eq(system_resource_init(), 0);
  system_resource_language_changed();
}

PBL_TEST_TEARDOWN(system_resource_language_fonts) {
  // Pack fonts outlive pbl_fs_format(); removing the files drops them.
  for (uint8_t slot = 0; slot < LANGUAGE_PACK_COUNT; ++slot) {
    pbl_fs_unlink(language_pack_filename(slot));
  }
}

PBL_TEST(system_resource_language_fonts, no_packs) {
  FontInfo font;
  for (uint8_t slot = 0; slot <= LANGUAGE_PACK_COUNT; ++slot) {
    pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, slot, &font));
  }
}

PBL_TEST(system_resource_language_fonts, finds_fonts_per_slot) {
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang1");
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang3");
  FontInfo font;
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 0, &font));
  pbl_test_assert(system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 1, &font));
  pbl_test_assert_eq(font.base.resource_id, prv_extension(1));
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 2, &font));
  pbl_test_assert(system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 3, &font));
  pbl_test_assert_eq(font.base.resource_id, prv_extension(3));
  // A second lookup is served from the loaded table
  pbl_test_assert(system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 3, &font));
  pbl_test_assert_eq(font.base.resource_id, prv_extension(3));
  pbl_test_assert(
      !system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, LANGUAGE_PACK_COUNT, &font));
}

PBL_TEST(system_resource_language_fonts, skips_primary_pack) {
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang2");
  s_language = ShellLanguagePack2;
  system_resource_language_changed();
  FontInfo font;
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 2, &font));
  s_language = ShellLanguageEnglish;
  system_resource_language_changed();
  pbl_test_assert(system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 2, &font));
}

PBL_TEST(system_resource_language_fonts, font_without_extension) {
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang1");
  FontInfo font;
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_24, 1, &font));
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_14, 1, &font));
}

PBL_TEST(system_resource_language_fonts, pack_changes_invalidate) {
  FontInfo font;
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 1, &font));
  GFont system_font = system_resource_get_font(FONT_KEY_GOTHIC_18);
  pbl_test_assert(system_font && system_font->loaded);
  const uint32_t generation = g_font_language_generation;

  // The absent pack was cached; installing it must be noticed.
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang1");
  pbl_test_assert(g_font_language_generation != generation);
  pbl_test_assert(!system_font->loaded);
  pbl_test_assert(system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 1, &font));

  pbl_test_assert_eq(pbl_fs_unlink("/lang1"), 0);
  pbl_test_assert(!system_resource_get_language_font(RESOURCE_ID_GOTHIC_18, 1, &font));
}

PBL_TEST(system_resource_language_fonts, pack_changes_drop_cached_resources) {
  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang1");
  s_language = ShellLanguagePack1;
  system_resource_language_changed();
  pbl_test_assert(system_resource_get_font(FONT_KEY_GOTHIC_18));
  pbl_test_assert(resource_size(SYSTEM_APP, prv_extension(1)) > 0);
  pbl_test_assert_eq(pbl_fs_unlink("/lang1"), 0);
  pbl_test_assert_eq(resource_size(SYSTEM_APP, prv_extension(1)), 0);
}

PBL_TEST(system_resource_language_fonts, fallback_font_stays_loaded) {
  GFont fallback = system_resource_get_font(nullptr);
  pbl_test_assert(fallback->loaded);

  load_resource_fixture_on_pfs(RESOURCES_FIXTURE_PATH, CHINESE_FIXTURE_NAME, "/lang1");
  s_language = ShellLanguagePack1;
  system_resource_language_changed();
  pbl_test_assert(system_resource_get_font(nullptr) == fallback);
  pbl_test_assert(fallback->loaded);
}

PBL_TEST(system_resource_language_fonts, generation_is_a_plain_read) {
  const uint32_t generation = g_font_language_generation;
  s_language = ShellLanguagePack1;
  pbl_test_assert_eq(g_font_language_generation, generation);
  system_resource_language_changed();
  pbl_test_assert(g_font_language_generation != generation);
}
