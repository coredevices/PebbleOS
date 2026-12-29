/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>

#include <pbl_test.h>

static uint8_t s_mo[4096];
static size_t s_mo_size;
static int s_read_error;

static int prv_read(void *data, uint32_t offset, void *buf, size_t length) {
  const uint8_t *mo = data;
  if (s_read_error) {
    return s_read_error;
  }
  if (offset > s_mo_size || length > s_mo_size - offset) {
    return -EINVAL;
  }
  memcpy(buf, &mo[offset], length);
  return 0;
}

static struct pbl_i18n_catalog prv_catalog(void) {
  return (struct pbl_i18n_catalog){
    .read = prv_read,
    .data = s_mo,
    .size = s_mo_size,
  };
}

PBL_TEST_SETUP(i18n) {
  FILE *file = fopen(PBL_TEST_FIXTURE_PATH "/i18n/fr_FR.mo", "rb");
  pbl_test_assert(file);
  s_mo_size = fread(s_mo, 1, sizeof(s_mo), file);
  pbl_test_assert(s_mo_size > 0 && s_mo_size < sizeof(s_mo));
  fclose(file);
  s_read_error = 0;

  const struct pbl_i18n_catalog catalog = prv_catalog();
  pbl_test_assert_eq(pbl_i18n_set_catalog(&catalog), 0);
}

PBL_TEST_TEARDOWN(i18n) {
  pbl_test_assert_eq(pbl_i18n_set_catalog(NULL), 0);
}

static void prv_assert_english(void) {
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "en_US");
  pbl_test_assert_str_eq(pbl_i18n_get_lang_name(), "English");
  pbl_test_assert_eq(pbl_i18n_get_version(), 1);
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Music");
  pbl_test_assert_str_eq(pbl_i18n_ctx_get("Quiet Time", "Enabled", __FILE__), "Enabled");
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(i18n, metadata) {
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "fr_FR");
  pbl_test_assert_str_eq(pbl_i18n_get_lang_name(), "Français");
  pbl_test_assert_eq(pbl_i18n_get_version(), 7);
}

PBL_TEST(i18n, get) {
  pbl_test_assert_str_eq(pbl_i18n_get("Music", __FILE__), "Musique");
  pbl_test_assert_str_eq(pbl_i18n_get("Untranslated", __FILE__), "Untranslated");
  pbl_test_assert_str_eq(pbl_i18n_get("", __FILE__), "");
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(i18n, context) {
  pbl_test_assert_str_eq(pbl_i18n_ctx_get("Notifications", "Enabled", __FILE__), "Activées");
  pbl_test_assert_str_eq(pbl_i18n_ctx_get("Quiet Time", "Enabled", __FILE__), "Activé");
  pbl_test_assert_str_eq(pbl_i18n_ctx_get("Alarms", "Enabled", __FILE__), "Enabled");
  pbl_test_assert_str_eq(pbl_i18n_get(pbl_i18n_ctx_noop("Quiet Time", "Enabled"), __FILE__),
                         "Activé");
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(i18n, cache_per_owner) {
  const char *first = pbl_i18n_get("Music", (void *)0x1);
  pbl_test_assert(pbl_i18n_get("Music", (void *)0x1) == first);
  const char *other = pbl_i18n_get("Music", (void *)0x2);
  pbl_test_assert(other != first);
  pbl_i18n_free_all((void *)0x1);
  pbl_test_assert(pbl_i18n_get("Music", (void *)0x2) == other);
  pbl_i18n_free("Music", (void *)0x2);
  pbl_i18n_free("Music", (void *)0x2);
}

PBL_TEST(i18n, get_with_buffer) {
  char buffer[8];
  pbl_i18n_get_with_buffer("Music", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "Musique");
  pbl_i18n_get_with_buffer("Music", buffer, 4);
  pbl_test_assert_str_eq(buffer, "Mus");
  pbl_i18n_get_with_buffer("Untranslated", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "Untrans");
  pbl_i18n_ctx_get_with_buffer("Quiet Time", "Enabled", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "Activé");
  buffer[0] = 'x';
  pbl_i18n_get_with_buffer("Music", buffer, 0);
  pbl_test_assert_eq(buffer[0], 'x');
}

PBL_TEST(i18n, get_long) {
  // 150 two-byte characters, longer than the old 200-byte lookup buffer.
  const char *translated = pbl_i18n_get("Long", __FILE__);
  pbl_test_assert_eq(strlen(translated), 300);
  for (size_t i = 0; i < 300; i += 2) {
    pbl_test_assert(memcmp(&translated[i], "ж", 2) == 0);
  }
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(i18n, get_with_buffer_utf8_boundary) {
  char buffer[8];
  // 7 bytes of room: 3 full characters fit, the 4th would be split.
  pbl_i18n_get_with_buffer("Long", buffer, sizeof(buffer));
  pbl_test_assert_str_eq(buffer, "жжж");
  pbl_i18n_get_with_buffer("Long", buffer, 2);
  pbl_test_assert_str_eq(buffer, "");
}

PBL_TEST(i18n, get_length) {
  pbl_test_assert_eq(pbl_i18n_get_length("Music"), strlen("Musique"));
  pbl_test_assert_eq(pbl_i18n_get_length("Untranslated"), strlen("Untranslated"));
  pbl_test_assert_eq(pbl_i18n_ctx_get_length("Alarms", "Enabled"), strlen("Enabled"));
}

PBL_TEST(i18n, unset) {
  const char *translated = pbl_i18n_get("Music", __FILE__);
  pbl_test_assert_str_eq(translated, "Musique");
  pbl_test_assert_eq(pbl_i18n_set_catalog(NULL), 0);
  prv_assert_english();
}

PBL_TEST(i18n, invalid_catalog) {
  s_mo[0] ^= 0xff;
  const struct pbl_i18n_catalog catalog = prv_catalog();
  pbl_test_assert_eq(pbl_i18n_set_catalog(&catalog), -EINVAL);
  prv_assert_english();
}

PBL_TEST(i18n, truncated_catalog) {
  s_mo_size = 16;
  const struct pbl_i18n_catalog catalog = prv_catalog();
  pbl_test_assert_eq(pbl_i18n_set_catalog(&catalog), -EINVAL);
  prv_assert_english();
}

PBL_TEST(i18n, read_error) {
  s_read_error = -EIO;
  const struct pbl_i18n_catalog catalog = prv_catalog();
  pbl_test_assert_eq(pbl_i18n_set_catalog(&catalog), -EIO);
  prv_assert_english();
}

PBL_TEST(i18n, catalog_info) {
  pbl_test_assert_eq(pbl_i18n_set_catalog(NULL), 0);
  struct pbl_i18n_catalog_info info;
  memset(&info, 0xff, sizeof(info));
  const struct pbl_i18n_catalog catalog = prv_catalog();
  pbl_test_assert_eq(pbl_i18n_catalog_get_info(&catalog, &info), 0);
  pbl_test_assert_str_eq(info.locale, "fr_FR");
  pbl_test_assert_str_eq(info.name, "Français");
  pbl_test_assert_eq(info.version, 7);
  for (size_t i = strlen(info.name); i < sizeof(info.name); ++i) {
    pbl_test_assert_eq(info.name[i], 0);
  }
  pbl_test_assert_str_eq(pbl_i18n_get_locale(), "en_US");

  s_mo[0] ^= 0xff;
  pbl_test_assert_eq(pbl_i18n_catalog_get_info(&catalog, &info), -EINVAL);
  s_read_error = -EIO;
  pbl_test_assert_eq(pbl_i18n_catalog_get_info(&catalog, &info), -EIO);
}

// A translation is only used if printf can take it with the arguments of the original
PBL_TEST(i18n, format_arguments_match) {
  pbl_test_assert_str_eq(pbl_i18n_get("%s is not responding", __FILE__), "%s ne répond pas");
  pbl_test_assert_str_eq(pbl_i18n_get("%d of %s", __FILE__), "%d sur %s");
  pbl_test_assert_str_eq(pbl_i18n_get("Battery at %d%%", __FILE__), "Batterie à %d %%");
  // The last arguments may be left out
  pbl_test_assert_str_eq(pbl_i18n_get("%lu steps and %d naps", __FILE__), "%lu pas");
  pbl_i18n_free_all(__FILE__);
}

PBL_TEST(i18n, format_arguments_mismatch) {
  static const char *const MSGIDS[] = {
    "Open %s?", "%d apps", "Count %d of %s", "Plain", "Wide %d", "Stored %d", "Half",
  };
  for (size_t i = 0; i < sizeof(MSGIDS) / sizeof(MSGIDS[0]); i++) {
    const char *msgid = MSGIDS[i];
    pbl_test_assert_str_eq(pbl_i18n_get(msgid, __FILE__), msgid);
    // From the cache too
    pbl_test_assert_str_eq(pbl_i18n_get(msgid, __FILE__), msgid);
    pbl_test_assert_eq(pbl_i18n_get_length(msgid), strlen(msgid));
    char buffer[32];
    pbl_i18n_get_with_buffer(msgid, buffer, sizeof(buffer));
    pbl_test_assert_str_eq(buffer, msgid);
  }
  pbl_test_assert_str_eq(pbl_i18n_ctx_get("Units", "%d km", __FILE__), "%d km");
  pbl_i18n_free_all(__FILE__);
}

// Originals that are not printf formats, e.g. time formats, keep any translation
PBL_TEST(i18n, format_not_printf) {
  pbl_test_assert_str_eq(pbl_i18n_get("%B %e", __FILE__), "%e %B");
  pbl_test_assert_str_eq(pbl_i18n_get("%l:%M %p", __FILE__), "%H:%M");
  pbl_test_assert_eq(pbl_i18n_get_length("%l:%M %p"), strlen("%H:%M"));
  pbl_i18n_free_all(__FILE__);
}
