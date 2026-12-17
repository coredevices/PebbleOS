/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/logging/logging.h>

#include <pbl_test.h>
#include <pebble/applib/persist.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/persist.h>

// Stubs
////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>

static PebbleProcessMd __pbl_app_info;

const PebbleProcessMd *sys_process_manager_get_current_process_md(void) {
  return &__pbl_app_info;
}

// Tests
////////////////////////////////////
#define TEST_UUID_A \
  {0x2F, 0xF7, 0xFA, 0x04, 0x60, 0x11, 0x4A, 0x98, 0x8A, 0x3B, 0xA8, 0x26, 0xA4, 0xB8, 0x99, 0xF8}

static const Uuid test_uuid_a = TEST_UUID_A;
static const Uuid test_uuid_b = {0xC3, 0x0D, 0xBA, 0xF1, 0x5F, 0x6F, 0x4F, 0x22,
                                 0xBA, 0xAA, 0x8C, 0x2A, 0x96, 0x8C, 0xFC, 0x28};

static PebbleProcessMd __pbl_app_info = {
  .uuid = TEST_UUID_A,
};

const char lipsum[] =
    "Lorem ipsum dolor sit amet, consectetur "
    "adipiscing elit. Nam dignissim ullamcorper sollicitudin. Suspendisse at "
    "urna suscipit, congue purus a, posuere eros. Nulla eros urna, vestibulum "
    "a dictum a, maximus sed nibh. Ut ut dui finibus, tincidunt ligula quis, "
    "ornare mi. Pellentesque sagittis suscipit lacus nec consectetur. Nunc et "
    "commodo neque. Vestibulum vitae dignissim sapien. Nulla scelerisque "
    "finibus nisl. Suspendisse ac massa lacus. In hac habitasse platea "
    "dictumst. Ut condimentum urna eros. Fusce ipsum metus, vehicula eu tortor "
    "sed, congue tempus mauris. Maecenas mollis lacus non cursus bibendum. "
    "Etiam id dolor lorem. Aenean scelerisque nulla sed tristique posuere. "
    "Proin dui magna, gravida faucibus ultricies non, tincidunt id metus. "
    "Integer a laoreet dolor, eu vulputate enim. Ut vitae hendrerit nunc, in "
    "bibendum eros. Pellentesque congue ut quam id sollicitudin. Cras "
    "malesuada arcu nec imperdiet cursus. Donec vitae ex eget mi imperdiet "
    "efficitur id eu velit. Proin pretium ipsum sed convallis efficitur. Morbi "
    "non feugiat erat. Ut ut efficitur massa. Sed eu auctor felis. Vestibulum "
    "magna orci, placerat nec risus nec, ultricies congue ex. Morbi in "
    "vestibulum leo. Nullam non dapibus lorem. Suspendisse blandit diam "
    "posuere suscipit malesuada. Maecenas vehicula felis eu posuere euismod. "
    "Fusce at velit ultrices, sagittis enim ac, ultrices lorem. Quisque "
    "tincidunt fringilla suscipit. Curabitur tempus lorem metus, sed venenatis "
    "augue maximus a. Duis venenatis tortor sit amet justo sodales suscipit. "
    "Morbi tincidunt rutrum nisl, eget placerat nisi condimentum a. Vestibulum "
    "ante ipsum primis in faucibus orci luctus et ultrices posuere cubilia "
    "Curae; Cras varius sagittis mauris, in consequat sapien tincidunt vitae. "
    "Duis ipsum nunc, tristique sit amet blandit non, scelerisque non diam. "
    "Etiam condimentum aliquam dictum. Nam nisi ex, cursus in ligula sit amet, "
    "ultricies egestas libero. Aliquam luctus, metus quis ultricies sagittis, "
    "nisi orci viverra felis, vitae luctus massa dolor sit amet dolor. Cras "
    "mattis velit vitae pretium pulvinar. Pellentesque auctor, turpis at cras "
    "amet.";
static_assert(sizeof(lipsum) > PERSIST_STRING_MAX_LENGTH,
              "lipsum string is not long enough for persist tests");

PBL_TEST_SETUP(persist) {
  fake_spi_flash_init(0, 0x1000000);

  fake_pfs_mount();
  persist_service_init();

  persist_service_client_open(&test_uuid_a);
}

PBL_TEST_TEARDOWN(persist) {
  persist_service_client_close(&test_uuid_a);
}

PBL_TEST(persist, int) {
  const uint32_t key = 0;
  const int32_t value = -1;
  pbl_test_assert_eq(persist_read_int(key), 0);
  pbl_test_assert_eq(persist_write_int(key, value), sizeof(int));
  pbl_test_assert_eq(persist_get_size(key), sizeof(int));
  pbl_test_assert_eq(persist_read_int(key), value);
}

PBL_TEST(persist, bool) {
  const uint32_t key = 0;
  pbl_test_assert_eq(persist_read_bool(key), false);
  pbl_test_assert_eq(persist_write_bool(key, true), sizeof(bool));
  pbl_test_assert_eq(persist_get_size(key), sizeof(bool));
  pbl_test_assert_eq(persist_read_bool(key), true);
}

PBL_TEST(persist, data) {
  const uint32_t key = 0;
  const int size = sizeof(test_uuid_a);
  Uuid uuid_buffer;
  pbl_test_assert_eq(persist_read_data(key, &uuid_buffer, sizeof(uuid_buffer)), E_DOES_NOT_EXIST);

  pbl_test_assert_eq(persist_write_data(key, &test_uuid_a, sizeof(test_uuid_a)), size);

  pbl_test_assert_eq(persist_get_size(key), size);

  pbl_test_assert_eq(persist_read_data(key, &uuid_buffer, sizeof(uuid_buffer)), size);

  pbl_test_assert(uuid_equal(&test_uuid_a, &uuid_buffer));
}

PBL_TEST(persist, data_too_big) {
  char buf[PERSIST_DATA_MAX_LENGTH + 2];
  memset(buf, '~', sizeof(buf));

  pbl_test_assert_eq(persist_write_data(0, lipsum, sizeof(lipsum)), PERSIST_DATA_MAX_LENGTH);
  pbl_test_assert_eq(persist_read_data(0, buf, sizeof(buf)), PERSIST_DATA_MAX_LENGTH);
  pbl_test_assert(memcmp(lipsum, buf, PERSIST_DATA_MAX_LENGTH) == 0);
  for (size_t i = PERSIST_DATA_MAX_LENGTH; i < sizeof(buf); ++i) {
    pbl_test_assert_msg(buf[i] == '~',
                        "persist_read_data writes past the end of destination buffer");
  }
}

PBL_TEST(persist, string_does_not_exist) {
  char string_buffer[PERSIST_STRING_MAX_LENGTH];
  memset(string_buffer, '~', sizeof(string_buffer));

  pbl_test_assert_eq(persist_read_string(0, string_buffer, sizeof(string_buffer)),
                     E_DOES_NOT_EXIST);

  for (size_t i = 0; i < sizeof(string_buffer); ++i) {
    if (string_buffer[i] != '~') {
      char error_msg[132];
      snprintf(error_msg, sizeof(error_msg),
               "persist_read_string clobbers "
               "destination buffer at %zd when key does not exist",
               i);
      pbl_test_fail("%s", error_msg);
    }
  }
}

PBL_TEST(persist, string_write_unterminated_string) {
  char string_buffer[PERSIST_STRING_MAX_LENGTH + 2];
  memset(string_buffer, '~', sizeof(string_buffer));

  pbl_test_assert_eq(persist_write_string(0, lipsum), PERSIST_STRING_MAX_LENGTH);
  pbl_test_assert_eq(persist_get_size(0), PERSIST_STRING_MAX_LENGTH);

  pbl_test_assert_eq(persist_read_string(0, string_buffer, sizeof(string_buffer)),
                     PERSIST_STRING_MAX_LENGTH);

  pbl_test_assert_eq(string_buffer[PERSIST_STRING_MAX_LENGTH - 1], '\0');
  pbl_test_assert(strncmp(lipsum, string_buffer, PERSIST_STRING_MAX_LENGTH - 1) == 0);

  for (size_t i = PERSIST_STRING_MAX_LENGTH; i < sizeof(string_buffer); ++i) {
    pbl_test_assert_msg(string_buffer[i] == '~',
                        "persist_read_string writes past the end of destination buffer");
  }
}

PBL_TEST(persist, size_of_nonexistent_key) {
  pbl_test_assert_eq(persist_get_size(0), E_DOES_NOT_EXIST);
}

PBL_TEST(persist, size) {
  char data[] = {1, 2, 3, 4, 5, 6};
  pbl_test_assert_eq(persist_write_data(0, data, sizeof(data)), sizeof(data));
  pbl_test_assert_eq(persist_get_size(0), sizeof(data));
}

PBL_TEST(persist, exists) {
  pbl_test_assert(!persist_exists(0));
  pbl_test_assert(persist_write_int(0, 0) >= 0);
  pbl_test_assert_eq(persist_exists(0), S_TRUE);
}

PBL_TEST(persist, delete) {
  pbl_test_assert_eq(persist_delete(0), E_DOES_NOT_EXIST);
  pbl_test_assert(persist_write_int(0, 0) >= 0);
  pbl_test_assert_eq(persist_delete(0), S_TRUE);
  pbl_test_assert_eq(persist_delete(0), E_DOES_NOT_EXIST);
}

/*
 * Confirm that fields can be reassigned values.
 */
PBL_TEST(persist, overwrite) {
  const uint32_t key = 0;
  pbl_test_assert_eq(persist_write_int(key, 1), sizeof(int));
  pbl_test_assert_eq(persist_read_int(key), 1);
  pbl_test_assert_eq(persist_write_int(key, 2), sizeof(int));
  pbl_test_assert_eq(persist_read_int(key), 2);
}

/*
 * Confirm that overwriting with a smaller data size does not break tuple finding.
 */
PBL_TEST(persist, overwrite_shrink) {
  pbl_test_assert(persist_write_int(0, 1) >= 0);
  pbl_test_assert(persist_write_bool(0, false) >= 0);
  pbl_test_assert(persist_write_int(1, 2) >= 0);
  pbl_test_assert(persist_read_int(1) == 2);
}

/*
 * Confirm that loading a smaller amount of data, then a larger amount of data,
 * always returns the appropriate amount of data.
 */
PBL_TEST(persist, partial_read_extension) {
  char buffer[] = "Hello thar";

  // Write out data
  pbl_test_assert_eq(persist_write_string(0, buffer), sizeof(buffer));
  // Clear the cache (which has the entire string right now)
  persist_service_client_close(&test_uuid_a);
  persist_service_client_open(&test_uuid_a);
  // Reset out buffer so we can check the read's honesty.
  memset(buffer, 0, strlen(buffer));
  // Read part of the data we wrote
  pbl_test_assert_eq(persist_read_string(0, buffer, 2), 2);
  pbl_test_assert_eq(strlen(buffer), 2 - 1); // -1 because null termination
  pbl_test_assert_eq(buffer[0], 'H');
  // Then attempt to read back the entire thing
  pbl_test_assert_eq(persist_read_string(0, buffer, sizeof(buffer)), sizeof(buffer));
  pbl_test_assert_eq(strlen(buffer), 10);
  pbl_test_assert(strcmp(buffer, "Hello thar") == 0);
}

PBL_TEST(persist, legacy2_max_usage) {
  uint8_t buffer[256];
  memset(buffer, 1, sizeof(buffer));

  // The maximum amount of 'buffer' sized fields allowed by the old persist
  // storage backend.
  int n = (4 * 1024) / (9 + sizeof(buffer));

  PBL_LOG_VERBOSE("n = %d", n);
  for (int i = 0; i < n; ++i) {
    PBL_LOG_DBG("i = %d", i);
    pbl_test_assert_eq(persist_write_data(i, &buffer, sizeof(buffer)), sizeof(buffer));
  }

  // Don't be too strict about preventing apps from using more persist than they
  // had available under the old implementation.
  // pbl_test_assert_eq(persist_write_data(n + 1, &buffer, sizeof(buffer)),
  //                    E_OUT_OF_STORAGE);
}

PBL_TEST(persist, file_cannot_be_opened) {
  char name[16];
  int n = 0;
  for (size_t len = 1024 * 1024; len >= 64;) {
    struct pbl_fs_file file;
    snprintf(name, sizeof(name), "/fill%d", n);
    if (fake_pfs_create(&file, name, len) == 0) {
      pbl_fs_close(&file);
      n++;
    } else {
      len /= 2;
    }
  }

  const uint32_t key = 0;
  const int32_t value = 1;
  uint8_t buffer[4];
  pbl_test_assert_eq(persist_write_int(key, value), E_INTERNAL);
  pbl_test_assert_eq(persist_write_bool(key, true), E_INTERNAL);
  pbl_test_assert_eq(persist_write_data(key, buffer, sizeof(buffer)), E_INTERNAL);
  pbl_test_assert_eq(persist_read_data(key, buffer, sizeof(buffer)), E_INTERNAL);
  pbl_test_assert_eq(persist_get_size(key), E_INTERNAL);
  pbl_test_assert_eq(persist_delete(key), E_INTERNAL);
  pbl_test_assert(!persist_exists(key));
  pbl_test_assert_eq(persist_read_int(key), 0);
  pbl_test_assert(!persist_read_bool(key));
}

// Legacy persist_map layout, used to seed a migration scenario.
typedef struct PBL_PACKED {
  uint16_t version;
} LegacyPmapHeader;

typedef struct PBL_PACKED {
  int id;
  Uuid uuid;
} LegacyPmapField;

static void prv_write_raw_file(const char *name, const void *data, size_t len) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(fake_pfs_create(&file, name, len), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, data, len), (int)len);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

static void prv_uuid_file_name(char *name, const Uuid *uuid) {
  const uint8_t *b = (const uint8_t *)uuid;
  char *p = name;
  p += snprintf(p, sizeof("/ps"), "/ps");
  for (int i = 0; i < 16; ++i) {
    p += snprintf(p, 3, "%02x", b[i]);
  }
}

// Persist files written under the legacy "ps%06d" scheme (indexed by the pmap
// UUID->id table) must be migrated to the "ps<uuid-hex>" scheme on boot.
PBL_TEST(persist, legacy_migration) {
  const int legacy_id = 42;
  const Uuid uuid = test_uuid_b;
  const uint8_t content[] = "legacy persist payload";

  char legacy_name[sizeof("/ps000001")];
  snprintf(legacy_name, sizeof(legacy_name), "/ps%06d", legacy_id);
  prv_write_raw_file(legacy_name, content, sizeof(content));

  uint8_t pmap[sizeof(LegacyPmapHeader) + 2 * sizeof(LegacyPmapField)];
  LegacyPmapHeader *hdr = (LegacyPmapHeader *)pmap;
  hdr->version = 1;
  LegacyPmapField *fields = (LegacyPmapField *)(pmap + sizeof(LegacyPmapHeader));
  fields[0] = (LegacyPmapField){.id = legacy_id, .uuid = uuid};
  fields[1] = (LegacyPmapField){.id = ~0}; // EOF entry
  prv_write_raw_file("/pmap", pmap, sizeof(pmap));

  persist_service_init();

  // The file now lives under the new scheme with identical content.
  char new_name[sizeof("/ps") + 32];
  prv_uuid_file_name(new_name, &uuid);
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, new_name, PBL_FS_O_READ), 0);
  uint8_t readback[sizeof(content)];
  pbl_test_assert_eq(pbl_fs_read(&file, readback, sizeof(readback)), (int)sizeof(readback));
  pbl_test_assert(memcmp(readback, content, sizeof(content)) == 0);
  pbl_fs_close(&file);

  // The legacy file and the pmap are gone.
  struct pbl_fs_dirent entry;
  pbl_test_assert_eq(pbl_fs_stat(legacy_name, &entry), -ENOENT);
  pbl_test_assert_eq(pbl_fs_stat("/pmap", &entry), -ENOENT);
}
