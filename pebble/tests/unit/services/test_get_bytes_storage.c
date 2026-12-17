/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fff.h>
#include <pbl_test.h>
#include <pebble/services/get_bytes/get_bytes_storage.h>
#include <pebble/services/get_bytes/get_bytes_storage_coredump.h>
#include <pebble/services/get_bytes/get_bytes_storage_file.h>
#include <pebble/services/get_bytes/get_bytes_storage_flash.h>

#define BACKEND_FAKES(name)                                                                \
  FAKE_VALUE_FUNC(bool, gb_storage_##name##_setup, GetBytesStorage *, GetBytesObjectType,  \
                  GetBytesStorageInfo *);                                                  \
  FAKE_VALUE_FUNC(GetBytesInfoErrorCode, gb_storage_##name##_get_size, GetBytesStorage *,  \
                  uint32_t *);                                                             \
  FAKE_VALUE_FUNC(bool, gb_storage_##name##_read_next_chunk, GetBytesStorage *, uint8_t *, \
                  uint32_t);                                                               \
  FAKE_VOID_FUNC(gb_storage_##name##_cleanup, GetBytesStorage *, bool);

BACKEND_FAKES(coredump)
BACKEND_FAKES(file)
BACKEND_FAKES(flash)

#define RESET_BACKEND(name)                        \
  RESET_FAKE(gb_storage_##name##_setup);           \
  RESET_FAKE(gb_storage_##name##_get_size);        \
  RESET_FAKE(gb_storage_##name##_read_next_chunk); \
  RESET_FAKE(gb_storage_##name##_cleanup);

PBL_TEST_SETUP(get_bytes_storage) {
  RESET_BACKEND(coredump);
  RESET_BACKEND(file);
  RESET_BACKEND(flash);
  FFF_RESET_HISTORY();
}

PBL_TEST(get_bytes_storage, coredump) {
  GetBytesStorage storage = {0};
  GetBytesStorageInfo info = {.only_get_new_coredump = true};
  gb_storage_coredump_setup_fake.return_val = true;
  pbl_test_assert(gb_storage_setup(&storage, GetBytesObjectCoredump, &info));
  pbl_test_assert_eq(gb_storage_coredump_setup_fake.call_count, 1);
  pbl_test_assert_ptr_eq(gb_storage_coredump_setup_fake.arg0_val, &storage);
  pbl_test_assert_eq(gb_storage_coredump_setup_fake.arg1_val, GetBytesObjectCoredump);
  pbl_test_assert_ptr_eq(gb_storage_coredump_setup_fake.arg2_val, &info);
  pbl_test_assert_eq(gb_storage_file_setup_fake.call_count, 0);
  pbl_test_assert_eq(gb_storage_flash_setup_fake.call_count, 0);

  uint32_t size = 0;
  gb_storage_coredump_get_size_fake.return_val = GET_BYTES_DOESNT_EXIST;
  pbl_test_assert_eq(gb_storage_get_size(&storage, &size), GET_BYTES_DOESNT_EXIST);
  pbl_test_assert_ptr_eq(gb_storage_coredump_get_size_fake.arg1_val, &size);

  uint8_t buf[8];
  gb_storage_coredump_read_next_chunk_fake.return_val = true;
  pbl_test_assert(gb_storage_read_next_chunk(&storage, buf, sizeof(buf)));
  pbl_test_assert_ptr_eq(gb_storage_coredump_read_next_chunk_fake.arg1_val, buf);
  pbl_test_assert_eq(gb_storage_coredump_read_next_chunk_fake.arg2_val, sizeof(buf));

  gb_storage_cleanup(&storage, true);
  pbl_test_assert_eq(gb_storage_coredump_cleanup_fake.call_count, 1);
  pbl_test_assert(gb_storage_coredump_cleanup_fake.arg1_val);
}

PBL_TEST(get_bytes_storage, file) {
  GetBytesStorage storage = {0};
  GetBytesStorageInfo info = {.filename = "foo"};
  gb_storage_file_setup_fake.return_val = false;
  pbl_test_assert(!gb_storage_setup(&storage, GetBytesObjectFile, &info));
  pbl_test_assert_eq(gb_storage_file_setup_fake.call_count, 1);

  gb_storage_file_setup_fake.return_val = true;
  pbl_test_assert(gb_storage_setup(&storage, GetBytesObjectFile, &info));

  gb_storage_file_get_size_fake.return_val = GET_BYTES_OK;
  uint32_t size;
  pbl_test_assert_eq(gb_storage_get_size(&storage, &size), GET_BYTES_OK);
  pbl_test_assert_eq(gb_storage_file_get_size_fake.call_count, 1);

  uint8_t buf[4];
  pbl_test_assert(!gb_storage_read_next_chunk(&storage, buf, sizeof(buf)));
  pbl_test_assert_eq(gb_storage_file_read_next_chunk_fake.call_count, 1);

  gb_storage_cleanup(&storage, false);
  pbl_test_assert_eq(gb_storage_file_cleanup_fake.call_count, 1);
  pbl_test_assert(!gb_storage_file_cleanup_fake.arg1_val);
  pbl_test_assert_eq(gb_storage_coredump_cleanup_fake.call_count, 0);
}

PBL_TEST(get_bytes_storage, flash) {
  GetBytesStorage storage = {0};
  GetBytesStorageInfo info = {.flash_start_addr = 0x1000, .flash_len = 16};
  gb_storage_flash_setup_fake.return_val = true;
  pbl_test_assert(gb_storage_setup(&storage, GetBytesObjectFlash, &info));
  pbl_test_assert_eq(gb_storage_flash_setup_fake.call_count, 1);

  gb_storage_flash_get_size_fake.return_val = GET_BYTES_CORRUPTED;
  uint32_t size;
  pbl_test_assert_eq(gb_storage_get_size(&storage, &size), GET_BYTES_CORRUPTED);

  uint8_t buf[4];
  gb_storage_flash_read_next_chunk_fake.return_val = true;
  pbl_test_assert(gb_storage_read_next_chunk(&storage, buf, sizeof(buf)));

  gb_storage_cleanup(&storage, true);
  pbl_test_assert_eq(gb_storage_flash_cleanup_fake.call_count, 1);
  pbl_test_assert_eq(gb_storage_file_cleanup_fake.call_count, 0);
}

PBL_TEST(get_bytes_storage, unknown_object) {
  GetBytesStorage storage = {0};
  GetBytesStorageInfo info = {0};
  pbl_test_assert_panic(gb_storage_setup(&storage, GetBytesObjectUnknown, &info));
}
