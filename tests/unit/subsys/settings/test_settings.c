/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/crc/crc.h>
#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/settings/settings.h>

#include <pbl_test.h>
#include <settings/raw_iter.h>

// Stubs
////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <stubs_pbl_malloc.h>

// Tests
////////////////////////////////////
extern int pbl_settings_compact(struct pbl_settings_file *file);

PBL_TEST_SETUP(settings) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
}

PBL_TEST_TEARDOWN(settings) {
  stub_pbl_malloc_set_should_fail(false);
  stub_pbl_malloc_set_max_size(0);
}

#include <stdio.h>

#define BIN8_FMT "%d%d%d%d%d%d%d%d"
#define TO_BINARY(byte)                                                                       \
  (byte & 0x80 ? 1 : 0), (byte & 0x40 ? 1 : 0), (byte & 0x20 ? 1 : 0), (byte & 0x10 ? 1 : 0), \
      (byte & 0x08 ? 1 : 0), (byte & 0x04 ? 1 : 0), (byte & 0x02 ? 1 : 0), (byte & 0x01 ? 1 : 0)

void settings_file_dump(struct pbl_settings_file *file) {
  for (pbl_settings__raw_iter_begin(&file->iter); !pbl_settings__raw_iter_end(&file->iter);
       pbl_settings__raw_iter_next(&file->iter)) {
    struct pbl_settings_record_hdr hdr = file->iter.hdr;
    printf("Record { last_modified: %" PRId64 ", ", hdr.last_modified);
    printf("flags: " BIN8_FMT ", ", TO_BINARY(hdr.flags));
    printf("key_hash: %" PRIu8 ", key_len: %d, val_len: %d }\n", hdr.key_hash, hdr.key_len,
           hdr.val_len);
  }
}

static void verify(struct pbl_settings_file *file, uint8_t *key, int key_len, uint8_t *val,
                   int val_len) {
  int val_len_out = pbl_settings_get_len(file, key, key_len);
  pbl_test_assert_ok(val_len_out);
  pbl_test_assert_eq(val_len, val_len_out);

  const bool is_immediate_delete = (val_len == 0);
  uint8_t *val_out = malloc(val_len_out);
  pbl_test_assert_eq(pbl_settings_get(file, key, key_len, val_out, val_len_out),
                     is_immediate_delete ? -ENOENT : 0);
  if (!is_immediate_delete) {
    pbl_test_assert_mem_eq(val, val_out, val_len);
  }
  free(val_out);
}

static void set_and_verify(struct pbl_settings_file *file, uint8_t *key, int key_len, uint8_t *val,
                           int val_len) {
  pbl_test_assert_ok(pbl_settings_set(file, key, key_len, val, val_len));
  verify(file, key, key_len, val, val_len);
}

PBL_TEST(settings, set_get_one) {
  printf("\nTesting setting and retrieving a single key a single time...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_set_get_one", 4096));
  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));
  uint8_t val[4];
  int val_len = sizeof(val) - 1;
  memcpy(val, "val", sizeof(val));

  set_and_verify(&file, key, key_len, val, val_len);
}

PBL_TEST(settings, set_get_one_many_times) {
  printf("\nTesting setting and retrieving a key several times...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_set_get_one_many_times", 4096));
  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));
  uint8_t val[7];
  int val_len = 6;
  printf("Setting key 10 times and verifying we get the same value back...\n");
  for (int i = 0; i < 10; i++) {
    snprintf((char *)val, 7, "val%03d", i);
    printf("Iteration %d val %s\n", i, val);

    set_and_verify(&file, key, key_len, val, val_len);
  }

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_set_get_one_many_times", 4096));

  printf("Making sure we still get the right value after closing & reopening the file...\n");
  verify(&file, key, key_len, val, val_len);
}

static bool prv_each_check_all_values(struct pbl_settings_file *file,
                                      struct pbl_settings_record *info, void *context) {
  uint32_t desired_value = *(uint32_t *)context;

  uint32_t key;
  uint32_t value;
  pbl_settings_read_key(file, (uint8_t *)&key, sizeof(uint32_t));
  pbl_settings_read_val(file, (uint8_t *)&value, sizeof(uint32_t));
  pbl_test_assert(value == desired_value);
  return true;
}

static void prv_test_settings_file_compaction(const bool manual) {
  // If manual is enabled, then the test will force a compaction every so often
  // If manual is disabled, then the test will only compact when it is required to do so.

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_compaction", 2048));

  uint32_t value = 0;
  static const uint32_t LOOPS = 10;
  static const uint32_t NUMBER_ENTRIES = 50;

  // set all keys to 0
  for (uint32_t i = 0; i < NUMBER_ENTRIES; i++) {
    pbl_settings_set(&file, (uint8_t *)&i, sizeof(uint32_t), (uint8_t *)&value, sizeof(uint32_t));
  }

  for (uint32_t i = 0; i < LOOPS; i++) {
    // increment value of all NUMBER_ENTRIES entries
    for (uint32_t j = 0; j < NUMBER_ENTRIES; j++) {
      if (manual && (j % 10 == 0)) {
        pbl_test_assert_ok(pbl_settings_compact(&file));
      }

      pbl_settings_get(&file, (uint8_t *)&j, sizeof(uint32_t), (uint8_t *)&value, sizeof(uint32_t));
      value += 1;
      set_and_verify(&file, (uint8_t *)&j, sizeof(uint32_t), (uint8_t *)&value, sizeof(uint32_t));
    }
  }

  // ensure all values of every entry is equal to LOOPS
  uint32_t desired_value = LOOPS;
  pbl_settings_each(&file, prv_each_check_all_values, (void *)&desired_value);
}

PBL_TEST(settings, manual_compaction_increment) {
  printf("\nTesting manual file compaction...\n");
  const bool manual_compaction = true;
  prv_test_settings_file_compaction(manual_compaction);
}

PBL_TEST(settings, automatic_compaction_increment) {
  printf("\nTesting automatic file compaction...\n");
  const bool manual_compaction = false;
  prv_test_settings_file_compaction(manual_compaction);
}

static void prv_print_stats(struct pbl_settings_file *file) {
  printf("file max used space = %d\n", file->max_used_space);
  printf("file max space total = %d\n", file->max_space_total);
  printf("file used space = %d\n", file->used_space);
  printf("file dead space = %d\n", file->dead_space);
}

PBL_TEST(settings, compute_stats) {
  printf("\nTesting if compute stats is equal to live stats...\n");
  struct pbl_settings_file file;
  const uint32_t max_used_space = 4096;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_max_storage", max_used_space));
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;
  for (int i = 0; i < 100; i++) {
    prv_print_stats(&file);
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d key %s val %s\n", i, key, val);
    set_and_verify(&file, key, key_len, val, val_len);
    // delete the first 50
    if (i < 50) {
      pbl_settings_delete(&file, key, key_len);
    }
  }
  prv_print_stats(&file);
  pbl_settings_compact(&file);
  const struct pbl_settings_file file_copy = file;
  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_max_storage", max_used_space));
  pbl_test_assert_eq(file.max_used_space, file_copy.max_used_space);
  pbl_test_assert_eq(file.max_space_total, file_copy.max_space_total);
  pbl_test_assert_eq(file.used_space, file_copy.used_space);
  pbl_test_assert_eq(file.dead_space, file_copy.dead_space);
}

PBL_TEST(settings, max_storage) {
  printf("\nTesting what happens when we hit the storage limits...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_max_storage", 4096));
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;
  // 255 * (8 + 4 + 4) = 4080 + 8 + 8 = 4096
  for (int i = 0; i < 255; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d key %s val %s\n", i, key, val);
    set_and_verify(&file, key, key_len, val, val_len);
  }
  prv_print_stats(&file);
  printf("Making sure we handle running out of storage gracefully...\n");
  memcpy(key, "k255", 5);
  memcpy(val, "v255", 5);
  pbl_test_assert_eq(pbl_settings_set(&file, key, key_len, val, val_len), -ENOSPC);
  int val_len_out = pbl_settings_get_len(&file, key, key_len);
  pbl_test_assert_ok(val_len_out);
  uint8_t *val_out = malloc(val_len_out);
  pbl_test_assert_eq(pbl_settings_get(&file, key, key_len, val_out, val_len_out), -ENOENT);
  free(val_out);
  printf("Making sure we can delete when at max storage...\n");
  memcpy(key, "k000", 5);
  pbl_test_assert_ok(pbl_settings_delete(&file, key, key_len));
}

PBL_TEST(settings, max_storage_with_delete) {
  printf("\nTesting what happens when we hit the storage limits with deletes...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_max_storage", 4096));
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;
  // 255 * (8 + 4 + 4) = 4080 + 8 + 8 = 4096
  for (int j = 0; j < 255 * 2; j++) {
    prv_print_stats(&file);
    int i = j % 255;
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d key %s val %s\n", i, key, val);
    set_and_verify(&file, key, key_len, val, val_len);
    // delete the first iteration
    if (j < 255) {
      pbl_settings_delete(&file, key, key_len);
    }
  }
  printf("Making sure we handle running out of storage gracefully...\n");
  memcpy(key, "k255", 5);
  memcpy(val, "v255", 5);
  pbl_test_assert_eq(pbl_settings_set(&file, key, key_len, val, val_len), -ENOSPC);
  int val_len_out = pbl_settings_get_len(&file, key, key_len);
  pbl_test_assert_ok(val_len_out);
  uint8_t *val_out = malloc(val_len_out);
  pbl_test_assert_eq(pbl_settings_get(&file, key, key_len, val_out, val_len_out), -ENOENT);
  free(val_out);
}

PBL_TEST(settings, used_space_tracking) {
  printf("\nTesting used space tracking...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_used_space_tracking", 4096));
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;

  // First, fill half the file up with random keys and values. This reduces
  // our usable space to slightly less than 2048 bytes.
  for (int i = 0; i < 128; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d val %s\n", i, val);
    set_and_verify(&file, key, key_len, val, val_len);
  }

  // Then, write to the same key many many times. This should only use up 16
  // more bytes of the file if our used/free space tracking is working
  // correctly, but may end up being counted as more if it's broken.
  snprintf((char *)key, sizeof(key), "k%03d", 128);
  for (int i = 0; i < 128; i++) {
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d val %s\n", i, val);
    set_and_verify(&file, key, key_len, val, val_len);
  }

  // Finally, try to set a key to a large value. This should succeed with
  // plenty of room to spare if our space tracking is functioning correctly.
  uint8_t big_val[PBL_SETTINGS_VAL_MAX_LEN] = {};
  set_and_verify(&file, key, key_len, big_val, 511);
}

typedef enum {
  RecordResultOld,
  RecordResultNew,
  RecordResultEnd,
} RecordResult;

static RecordResult write_and_change_record_aborting_after_bytes(int after_n_bytes) {
  fake_spi_flash_init(0, 0x1000000);
  // Wednesday (the 1st) at 00:00
  // date -d "2014/01/01 00:00:00" "+%s" ==> 1388563200
  fake_rtc_init(0, 1388563200);
  fake_pfs_mount();

  struct pbl_settings_file file_original;
  pbl_test_assert_ok(pbl_settings_open(&file_original, "/test_file_atomic", 4096));

  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));

#define ORIGINAL_VALUE "original_value"
  uint8_t original_value[sizeof(ORIGINAL_VALUE)];
  int original_value_length = sizeof(ORIGINAL_VALUE) - 1;
  memcpy(original_value, ORIGINAL_VALUE, sizeof(ORIGINAL_VALUE));

  set_and_verify(&file_original, key, key_len, original_value, original_value_length);

#define NEW_VALUE "new_value"
  uint8_t new_value[sizeof(NEW_VALUE)];
  int new_value_length = sizeof(NEW_VALUE) - 1;
  memcpy(new_value, NEW_VALUE, sizeof(NEW_VALUE));

  jmp_buf jmp;
  if (setjmp(jmp)) {
    // If we end up here, that means we wrote at least after_n_bytes to the
    // SPI flash. Once we get here, we want to "pretend" that we rebooted,
    // and make sure that the contents of the settings_file are not corrupted
    // in any way.

    // Simulate a reboot by clearing out PFS's state.
    fake_spi_flash_force_future_failure(0, nullptr);
    extern void pfs_reset_all_state(void);
    pfs_reset_all_state();
    fake_pfs_mount();

    // Reopen the file we were in the middle of writing.
    struct pbl_settings_file file_new;
    pbl_test_assert_ok(pbl_settings_open(&file_new, "/test_file_atomic", 4096));

    settings_file_dump(&file_new);

    int val_len_out = pbl_settings_get_len(&file_new, key, key_len);
    pbl_test_assert_ok(val_len_out);

    uint8_t *val_out = malloc(val_len_out);
    pbl_test_assert_ok(pbl_settings_get(&file_new, key, key_len, val_out, val_len_out));

    if (val_len_out == original_value_length) {
      printf("original! %d\n", original_value_length);
      pbl_test_assert_mem_eq(original_value, val_out, val_len_out);
      free(val_out);
      return RecordResultOld;
    } else if (val_len_out == new_value_length) {
      printf("new! %d\n", new_value_length);
      pbl_test_assert_mem_eq(new_value, val_out, val_len_out);
      free(val_out);
      return RecordResultNew;
    }
    // Should not get here! This means that neither the old nor the new value
    // could be retrieved, and thus the atomicity is broken! Aaaaaaaaaaaaaah!!
    pbl_test_assert(false);
  }
  fake_spi_flash_force_future_failure(after_n_bytes, &jmp);

  // Setting this key will cause us to jump up to the above if statement if
  // we end up writing more than after_n_bytes in order to change the value
  // of the key. If we don't write more than after_n_bytes, we will continue
  // normally.
  set_and_verify(&file_original, key, key_len, new_value, new_value_length);

  printf("(never hit limit)\n");
  return RecordResultEnd;
}

PBL_TEST(settings, atomic) {
  printf("\nTesting if we really are atomic...\n");
  bool have_hit_old_value = false;
  bool have_hit_new_value = false;
  bool have_hit_end = false;
  for (int i = 1; i < 50; i++) {
    printf("Iteration %3d... ", i);
    RecordResult result = write_and_change_record_aborting_after_bytes(i);
    switch (result) {
      case RecordResultOld:
        have_hit_old_value = true;
        break;
      case RecordResultNew:
        have_hit_new_value = true;
        break;
      case RecordResultEnd:
        have_hit_end = true;
        break;
    }
  }
  pbl_test_assert(have_hit_old_value);
  pbl_test_assert(have_hit_new_value);
  pbl_test_assert(have_hit_end);
}

PBL_TEST(settings, zero_length) {
  printf("\nTesting if we can set keys & values of zero length...\n");

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_zero_length", 4096));

  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));
  uint8_t val[4];
  int val_len = sizeof(val) - 1;
  memcpy(val, "val", sizeof(val));

  set_and_verify(&file, key, key_len, val, val_len);
  set_and_verify(&file, key, key_len, val, 0);
  // This one's a little funny... We could disallow setting zero-length keys
  // because it's unlikely to be something people want, but it currently works
  // just fine, and is actually a fairly well-defined operation (after all,
  // keys & values are just binary data, so the zero-length key is just as
  // unique a key as any other).
  set_and_verify(&file, key, 0, val, val_len);
}

static bool prv_each_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                        void *context) {
  uint8_t *key = malloc(info->key_len + 1);
  uint8_t *val = malloc(info->val_len + 1);
  pbl_settings_read_key(file, key, info->key_len);
  pbl_settings_read_val(file, val, info->val_len);
  key[info->key_len] = '\0';
  val[info->val_len] = '\0';

  printf("Read key of %s %zu and val of %s %zu\n", key, info->key_len, val, info->val_len);
  int key_i = atoi((char *)key + 1);
  pbl_test_assert(key_i >= 0 && key_i < 255);
  uint8_t *counts = (uint8_t *)context;
  counts[key_i]++;

  int result = pbl_settings_get(file, key, info->key_len, val, info->val_len);
  pbl_test_assert_eq(result, 0);

  int val_i = atoi((char *)val + 1);
  pbl_test_assert_eq(key_i, val_i);
  return true;
}

PBL_TEST(settings, each) {
  printf("\nTesting if we can use each...\n");

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_each", 4096));

  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;
  for (int i = 0; i < 255; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d key %s val %s\n", i, key, val);
    set_and_verify(&file, key, key_len, val, val_len);
  }

  uint8_t *counts = pbl_zalloc(255);
  pbl_settings_each(&file, prv_each_cb, counts);
  for (int i = 0; i < 255; i++) {
    pbl_test_assert_eq(counts[i], 1);
  }
  pbl_free(counts);
}

static bool prv_each_read_other_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                   void *context) {
  // Leaves the file on a record with a shorter key and value
  pbl_test_assert(pbl_settings_exists(file, "k", 1));

  uint8_t key[8];
  uint8_t val[8];
  pbl_test_assert_eq(info->key_len, sizeof(key));
  pbl_test_assert_eq(info->val_len, sizeof(val));
  pbl_settings_read_key(file, key, sizeof(key));
  pbl_settings_read_val(file, val, sizeof(val));
  pbl_test_assert_mem_eq(key, "long-key", sizeof(key));
  pbl_test_assert_mem_eq(val, "long-val", sizeof(val));
  (*(int *)context)++;
  return false;
}

PBL_TEST(settings, each_reads_after_reading_another_record) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_each_read_other", 4096));
  pbl_test_assert_ok(pbl_settings_set(&file, "long-key", 8, "long-val", 8));
  pbl_test_assert_ok(pbl_settings_set(&file, "k", 1, "v", 1));

  int calls = 0;
  pbl_settings_each(&file, prv_each_read_other_cb, &calls);
  pbl_test_assert_eq(calls, 1);
  pbl_settings_close(&file);
}

static const uint8_t STOPPING_NUM = 117;
static bool prv_each_cb_quit_early(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                   void *context) {
  uint8_t *key = malloc(info->key_len + 1);
  uint8_t *val = malloc(info->val_len + 1);
  pbl_settings_read_key(file, key, info->key_len);
  pbl_settings_read_val(file, val, info->val_len);
  key[info->key_len] = '\0';
  val[info->val_len] = '\0';

  printf("Read key of %s %zu and val of %s %zu\n", key, info->key_len, val, info->val_len);
  int key_i = atoi((char *)key + 1);
  pbl_test_assert(key_i >= 0 && key_i < 255);
  uint8_t *cur_val = (uint8_t *)context;
  *cur_val = key_i;

  int val_i = atoi((char *)val + 1);
  pbl_test_assert_eq(key_i, val_i);

  if (key_i == STOPPING_NUM) {
    return false;
  }

  return true;
}

PBL_TEST(settings, each_quit_early) {
  printf("\nTesting if we can use each and stop early at %d iterations...\n", STOPPING_NUM);

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_each", 4096));

  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;
  for (int i = 0; i < 255; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    printf("Iteration %d key %s val %s\n", i, key, val);
    set_and_verify(&file, key, key_len, val, val_len);
  }

  uint8_t cur_val = 0;
  pbl_test_assert_eq(pbl_settings_each(&file, prv_each_cb_quit_early, (void *)&cur_val), 0);

  pbl_test_assert_eq(STOPPING_NUM, cur_val);
}

static bool prv_each_fail_reads_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                   void *context) {
  int *calls = context;
  if (++*calls == 2) {
    fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_READ, 0, UINT32_MAX, -EIO);
  }
  return true;
}

PBL_TEST(settings, each_reports_read_errors) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_each_errors", 4096));
  for (int i = 0; i < 3; i++) {
    uint8_t key[] = {'k', '0' + i};
    uint8_t val[] = {'v', '0' + i};
    set_and_verify(&file, key, sizeof(key), val, sizeof(val));
  }

  // The read error stops the iteration and is reported
  int calls = 0;
  const int rv = pbl_settings_each(&file, prv_each_fail_reads_cb, &calls);
  fake_spi_flash_set_failure(0, 0, 0, 0);
  pbl_test_assert_eq(rv, -EIO);
  pbl_test_assert_eq(calls, 2);

  // Without errors, every record is visited
  calls = -3;
  pbl_test_assert_eq(pbl_settings_each(&file, prv_each_fail_reads_cb, &calls), 0);
  pbl_test_assert_eq(calls, 0);
  pbl_settings_close(&file);
}

PBL_TEST(settings, in_place) {
  printf("Testing that we can update a setting file in place\n");

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_in_place", 4096));

  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));
  uint8_t val[4] = {0x11, 0x22, 0x33, 0x44};
  int val_len = sizeof(val);

  set_and_verify(&file, key, key_len, val, val_len);

  // setting a byte to all 0s should work
  pbl_settings_set_byte(&file, key, key_len, 2, 0x00);
  val[2] &= 0x00;
  verify(&file, key, key_len, val, val_len);

  // setting all 1s should do nothing - only reset bytes are applied
  pbl_settings_set_byte(&file, key, key_len, 2, 0xff);
  val[2] &= 0xff;
  verify(&file, key, key_len, val, val_len);

  // setting a mask should leave the other bytes untouched
  pbl_settings_set_byte(&file, key, key_len, 3, 0x40);
  val[3] &= 0x40;
  verify(&file, key, key_len, val, val_len);

  // past the end of the value
  pbl_test_assert_eq(pbl_settings_set_byte(&file, key, key_len, val_len, 0x00), -ERANGE);
  verify(&file, key, key_len, val, val_len);
}

// New files are version 1, with 32-bit record times
static struct pbl_settings__record_hdr_time32 prv_complete_hdr(int key_len, int val_len) {
  struct pbl_settings__record_hdr_time32 hdr;
  memset(&hdr, 0xff, sizeof(hdr));
  hdr.last_modified = 0;
  hdr.flags &= ~SETTINGS_FLAG_WRITE_COMPLETE;
  hdr.key_len = key_len;
  hdr.val_len = val_len;
  return hdr;
}

static void prv_write_raw(struct pbl_fs_file *fs_file, int pos, const void *data, size_t len) {
  pbl_test_assert_ok(pbl_fs_seek(fs_file, pos, PBL_FS_SEEK_SET));
  pbl_test_assert_eq(pbl_fs_write(fs_file, data, len), (int)len);
}

static bool prv_count_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                         void *context) {
  (*(int *)context)++;
  return true;
}

static int prv_count_records(struct pbl_settings_file *file) {
  int count = 0;
  pbl_settings_each(file, prv_count_cb, &count);
  return count;
}

static void prv_assert_recreated_empty(const char *name) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  pbl_test_assert_eq(prv_count_records(&file), 0);
  pbl_test_assert_ok(pbl_settings_set(&file, "key", 3, "val", 3));
  pbl_test_assert_ok(pbl_settings_compact(&file));
  pbl_settings_close(&file);
}

PBL_TEST(settings, corrupt_val_len) {
  static const char name[] = "/test_file_corrupt_val_len";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  pbl_settings_close(&file);

  struct pbl_settings__record_hdr_time32 hdr = prv_complete_hdr(3, PBL_SETTINGS_VAL_MAX_LEN + 1);
  struct pbl_fs_file fs_file;
  pbl_test_assert_ok(pbl_fs_open(&fs_file, name, PBL_FS_O_RDWR));
  prv_write_raw(&fs_file, sizeof(struct pbl_settings_file_hdr), &hdr, sizeof(hdr));
  prv_write_raw(&fs_file, sizeof(struct pbl_settings_file_hdr) + sizeof(hdr), "key", 3);
  pbl_test_assert_ok(pbl_fs_close(&fs_file));

  prv_assert_recreated_empty(name);
}

PBL_TEST(settings, record_past_end_of_file) {
  static const char name[] = "/test_file_record_past_end";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  pbl_test_assert_ok(pbl_settings_set(&file, "key", 3, "val", 3));
  pbl_settings_close(&file);

  // Chain the largest records until the last one runs past the end of the file.
  struct pbl_settings__record_hdr_time32 hdr =
      prv_complete_hdr(PBL_SETTINGS_KEY_MAX_LEN, PBL_SETTINGS_VAL_MAX_LEN);
  const int rec_size = sizeof(hdr) + PBL_SETTINGS_KEY_MAX_LEN + PBL_SETTINGS_VAL_MAX_LEN;
  struct pbl_fs_file fs_file;
  pbl_test_assert_ok(pbl_fs_open(&fs_file, name, PBL_FS_O_RDWR));
  const int size = pbl_fs_size(&fs_file);
  for (int pos = sizeof(struct pbl_settings_file_hdr) + sizeof(hdr) + 6;
       pos + (int)sizeof(hdr) <= size; pos += rec_size) {
    prv_write_raw(&fs_file, pos, &hdr, sizeof(hdr));
  }
  pbl_test_assert_ok(pbl_fs_close(&fs_file));

  prv_assert_recreated_empty(name);
}

static void prv_set(struct pbl_settings_file *file, const char *key, const char *val) {
  set_and_verify(file, (uint8_t *)key, strlen(key), (uint8_t *)val, strlen(val));
}

static void prv_verify(struct pbl_settings_file *file, const char *key, const char *val) {
  verify(file, (uint8_t *)key, strlen(key), (uint8_t *)val, strlen(val));
}

PBL_TEST(settings, failed_set_keeps_later_records) {
  static const char name[] = "/test_file_failed_set";
  static const char bad_val[] = "unwritable";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_set(&file, "k1", "v1");

  // The header and the key of the record reach the flash, its value does not
  fake_spi_flash_fail_writes_containing(bad_val, strlen(bad_val));
  pbl_test_assert_eq(pbl_settings_set(&file, "k2", 2, bad_val, strlen(bad_val)), -EIO);
  fake_spi_flash_fail_writes_containing(nullptr, 0);

  pbl_test_assert(!pbl_settings_exists(&file, "k2", 2));
  prv_verify(&file, "k1", "v1");
  prv_set(&file, "k3", "v3");
  prv_set(&file, "k1", "v1b");
  prv_set(&file, "k4", "v4");
  pbl_test_assert_eq(prv_count_records(&file), 3);

  pbl_test_assert_ok(pbl_settings_compact(&file));
  pbl_test_assert_eq(prv_count_records(&file), 3);
  pbl_settings_close(&file);

  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  pbl_test_assert_eq(prv_count_records(&file), 3);
  prv_verify(&file, "k1", "v1b");
  prv_verify(&file, "k3", "v3");
  prv_verify(&file, "k4", "v4");
  pbl_test_assert(!pbl_settings_exists(&file, "k2", 2));
  pbl_settings_close(&file);
}

PBL_TEST(settings, failed_set_is_not_iterated) {
  static const char bad_val[] = "unwritable";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_failed_set_each", 4096));
  prv_set(&file, "k1", "v1");

  fake_spi_flash_fail_writes_containing(bad_val, strlen(bad_val));
  pbl_test_assert_eq(pbl_settings_set(&file, "k2", 2, bad_val, strlen(bad_val)), -EIO);
  fake_spi_flash_fail_writes_containing(nullptr, 0);

  pbl_test_assert_eq(prv_count_records(&file), 1);
  pbl_settings_close(&file);
}

PBL_TEST(settings, failed_overwrite_mark_keeps_new_value) {
  static const char name[] = "/test_file_failed_overwrite_mark";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_set(&file, "k1", "old");
  prv_set(&file, "k2", "v2");

  // Header of the "k1" record once overwritten, without its timestamp
  struct pbl_settings__record_hdr_time32 hdr = prv_complete_hdr(2, 3);
  hdr.key_hash = pbl_crc8_reversed(0, "k1", 2);
  hdr.flags &= ~(SETTINGS_FLAG_OVERWRITE_STARTED | SETTINGS_FLAG_OVERWRITE_COMPLETE);
  const size_t skip = offsetof(struct pbl_settings__record_hdr_time32, key_hash);
  fake_spi_flash_fail_writes_containing((const uint8_t *)&hdr + skip, sizeof(hdr) - skip);
  pbl_test_assert_ok(pbl_settings_set(&file, "k1", 2, "new", 3));
  fake_spi_flash_fail_writes_containing(nullptr, 0);

  prv_verify(&file, "k1", "new");
  pbl_test_assert_eq(prv_count_records(&file), 2);
  pbl_test_assert_ok(pbl_settings_compact(&file));
  prv_verify(&file, "k1", "new");
  prv_verify(&file, "k2", "v2");
  pbl_test_assert_eq(prv_count_records(&file), 2);
  pbl_settings_close(&file);

  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_verify(&file, "k1", "new");
  pbl_test_assert_eq(prv_count_records(&file), 2);
  pbl_settings_close(&file);
}

static void prv_assert_rewrites_fail_and_keep(struct pbl_settings_file *file, const char *name,
                                              const void *fail_pattern, size_t fail_pattern_len,
                                              const char *val2) {
  fake_spi_flash_fail_writes_containing(fail_pattern, fail_pattern_len);
  pbl_test_assert_eq(pbl_settings_compact(file), -EIO);
  prv_verify(file, "k1", "v1");
  prv_verify(file, "k2", val2);
  prv_verify(file, "k3", "v3");
  pbl_test_assert_eq(pbl_settings_mark_all_dirty(file), -EIO);
  fake_spi_flash_fail_writes_containing(nullptr, 0);

  // The file is still open on the original
  pbl_test_assert_eq(prv_count_records(file), 3);
  prv_set(file, "k4", "v4");
  pbl_test_assert_ok(pbl_settings_compact(file));
  pbl_test_assert_ok(pbl_settings_mark_all_dirty(file));
  pbl_settings_close(file);

  pbl_test_assert_ok(pbl_settings_open(file, name, 4096));
  pbl_test_assert_eq(prv_count_records(file), 4);
  prv_verify(file, "k1", "v1");
  prv_verify(file, "k2", val2);
  prv_verify(file, "k3", "v3");
  prv_verify(file, "k4", "v4");
  pbl_settings_close(file);
}

PBL_TEST(settings, failed_rewrite_keeps_the_file) {
  static const char name[] = "/test_file_failed_rewrite";
  static const char bad_val[] = "unwritable";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_set(&file, "k1", "v1");
  prv_set(&file, "k2", bad_val);
  prv_set(&file, "k3", "v3");

  // Copying the second record to the new file fails
  prv_assert_rewrites_fail_and_keep(&file, name, bad_val, strlen(bad_val), bad_val);
}

PBL_TEST(settings, failed_rewrite_open_keeps_the_file) {
  static const char name[] = "/test_file_failed_rewrite_open";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_set(&file, "k1", "v1");
  prv_set(&file, "k2", "v2");
  prv_set(&file, "k3", "v3");

  // Writing the header of the new file, still version 1, fails
  struct pbl_settings_file_hdr file_hdr;
  memset(&file_hdr, 0xff, sizeof(file_hdr));
  memcpy(&file_hdr.magic, SETTINGS_FILE_MAGIC, sizeof(file_hdr.magic));
  file_hdr.version = SETTINGS_FILE_VERSION_TIME32;
  prv_assert_rewrites_fail_and_keep(&file, name, &file_hdr, sizeof(file_hdr), "v2");
}

static void prv_copy_failing_read_cb(struct pbl_settings_file *old_file,
                                     struct pbl_settings_file *new_file,
                                     struct pbl_settings_record *info, void *context) {
  char key[PBL_SETTINGS_KEY_MAX_LEN];
  char val[16];

  pbl_settings_read_key(old_file, key, info->key_len);
  if (memcmp(key, "k2", 2) == 0) {
    fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_READ, 0, UINT32_MAX, -EIO);
  }
  pbl_settings_read_val(old_file, val, info->val_len);
  fake_spi_flash_set_failure(0, 0, 0, 0);
  pbl_settings_set(new_file, key, info->key_len, val, info->val_len);
}

static void prv_copy_too_long_cb(struct pbl_settings_file *old_file,
                                 struct pbl_settings_file *new_file,
                                 struct pbl_settings_record *info, void *context) {
  static const uint8_t val[PBL_SETTINGS_VAL_MAX_LEN + 1];
  char key[PBL_SETTINGS_KEY_MAX_LEN];

  pbl_settings_read_key(old_file, key, info->key_len);
  pbl_settings_set(new_file, key, info->key_len, val, sizeof(val));
}

PBL_TEST(settings, failed_rewrite_callback_keeps_the_file) {
  static const char name[] = "/test_file_failed_rewrite_cb";
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_set(&file, "k1", "v1");
  prv_set(&file, "k2", "v2");
  prv_set(&file, "k3", "v3");

  // A record the callback cannot read is not copied as zeros
  pbl_test_assert_eq(pbl_settings_rewrite(&file, prv_copy_failing_read_cb, nullptr), -EIO);
  prv_verify(&file, "k2", "v2");

  // A record the callback cannot write to the new file is not dropped
  pbl_test_assert_eq(pbl_settings_rewrite(&file, prv_copy_too_long_cb, nullptr), -ERANGE);
  prv_verify(&file, "k1", "v1");
  prv_verify(&file, "k3", "v3");
  pbl_test_assert_eq(prv_count_records(&file), 3);
  pbl_settings_close(&file);

  pbl_test_assert_ok(pbl_settings_open(&file, name, 4096));
  prv_verify(&file, "k1", "v1");
  prv_verify(&file, "k2", "v2");
  prv_verify(&file, "k3", "v3");
  pbl_settings_close(&file);
}

// Test that we successfully detect and reallocate a settings file if it gets opened with
// a larger requested size.
PBL_TEST(settings, reallocate_larger) {
  printf("\nTesting re-allocating a settings file to a larger size\n");

  const int k_initial_size = 0x1000;
  const int k_larger_size = 0x4000;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_reallocate_larger", k_initial_size));
  int orig_fd_size = pbl_fs_size(&file.iter.file);

  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));
  uint8_t val[4];
  int val_len = sizeof(val) - 1;
  memcpy(val, "val", sizeof(val));

  set_and_verify(&file, key, key_len, val, val_len);

  // Now close the file and re-open it with a larger size
  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_reallocate_larger", k_larger_size));
  int new_fd_size = pbl_fs_size(&file.iter.file);
  pbl_test_assert(new_fd_size > orig_fd_size);

  verify(&file, key, key_len, val, val_len);
}

PBL_TEST(settings, failed_reallocation_keeps_the_file) {
  static const char name[] = "/test_file_failed_reallocation";
  static const char bad_val[] = "unwritable";
  const int k_initial_size = 0x1000;
  const int k_larger_size = 0x4000;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, name, k_initial_size));
  prv_set(&file, "k1", "v1");
  prv_set(&file, "k2", bad_val);
  pbl_settings_close(&file);

  // Copying the second record to the larger file fails
  fake_spi_flash_fail_writes_containing(bad_val, strlen(bad_val));
  pbl_test_assert_ok(pbl_settings_open(&file, name, k_larger_size));
  fake_spi_flash_fail_writes_containing(nullptr, 0);
  prv_verify(&file, "k1", "v1");
  prv_verify(&file, "k2", bad_val);

  // The file is reallocated once it needs the space
  uint8_t val[1000] = {};
  for (uint8_t key = 0; key < 8; key++) {
    set_and_verify(&file, &key, sizeof(key), val, sizeof(val));
  }
  prv_verify(&file, "k1", "v1");
  prv_verify(&file, "k2", bad_val);
  pbl_settings_close(&file);
}

// Test that a growable file automatically grows when writes exceed the initial allocation
// but stay within the enforcement cap.
PBL_TEST(settings, growable_auto_growth) {
  printf("\nTesting growable file auto-growth...\n");

  // PFS allocates in 4096-byte pages, so the initial_alloc must span at least
  // one page. Use an initial_alloc that results in one PFS page and a max_cap
  // that allows multiple pages. Write enough large records to exceed one page.
  const int initial_alloc = 2048;
  const int max_cap = 32768;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tg", max_cap, initial_alloc));

  int initial_file_size = pbl_fs_size(&file.iter.file);
  printf("Initial file size: %d, max_space_total: %d\n", initial_file_size, file.max_space_total);

  // Write large records to fill and exceed the initial allocation.
  // Each record: 8 (header) + 4 (key) + 128 (val) = 140 bytes.
  // One PFS page holds ~4000 usable bytes, so ~28 records fills it.
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[128];
  int val_len = sizeof(val);
  memset(val, 0xAB, val_len);
  // 8114 / 140 ≈ 57 records to fill the initial allocation. Write 65 to force growth.
  int num_records = 65;
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i; // Make each value unique
    pbl_test_assert_ok(pbl_settings_set(&file, key, key_len, val, val_len));
  }

  int grown_file_size = pbl_fs_size(&file.iter.file);
  printf("Grown file size: %d\n", grown_file_size);
  pbl_test_assert(grown_file_size > initial_file_size);

  // Verify all data survived the growth
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    verify(&file, key, key_len, val, val_len);
  }

  pbl_settings_close(&file);
}

// Test that a growable file returns -ENOSPC when the enforcement cap is hit.
PBL_TEST(settings, growable_enforces_cap) {
  printf("\nTesting growable file cap enforcement...\n");

  // Use a cap of 4096 (one PFS page worth) and initial_alloc of 2048.
  // Write large records to hit the cap.
  const int initial_alloc = 2048;
  const int max_cap = 4096;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tc", max_cap, initial_alloc));

  uint8_t key[5];
  int key_len = 4;
  uint8_t val[128];
  int val_len = sizeof(val);
  memset(val, 0xCD, val_len);
  // Each record = 8 + 4 + 128 = 140 bytes. max_cap of 4096 holds ~28 records.
  int i;
  for (i = 0; i < 100; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    int ret = pbl_settings_set(&file, key, key_len, val, val_len);
    if (ret == -ENOSPC) {
      printf("Hit storage cap at record %d\n", i);
      break;
    }
    pbl_test_assert_ok(ret);
  }

  // We should have hit the cap before writing 100 records
  pbl_test_assert(i < 100);

  // Verify the records that were written are still readable
  for (int j = 0; j < i; j++) {
    snprintf((char *)key, sizeof(key), "k%03d", j);
    val[0] = (uint8_t)j;
    verify(&file, key, key_len, val, val_len);
  }

  pbl_settings_close(&file);
}

// Test that closing and reopening a grown file preserves its size and data.
PBL_TEST(settings, growable_reopen) {
  printf("\nTesting growable file reopen after growth...\n");

  const int initial_alloc = 2048;
  const int max_cap = 32768;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tr", max_cap, initial_alloc));

  // Write enough large records to force growth past the initial page
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[128];
  int val_len = sizeof(val);
  memset(val, 0xEF, val_len);
  int num_records = 65;
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    pbl_test_assert_ok(pbl_settings_set(&file, key, key_len, val, val_len));
  }

  int grown_file_size = pbl_fs_size(&file.iter.file);
  printf("Grown file size: %d\n", grown_file_size);
  pbl_settings_close(&file);

  // Reopen with the same growable parameters
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tr", max_cap, initial_alloc));

  int reopened_file_size = pbl_fs_size(&file.iter.file);
  printf("Reopened file size: %d\n", reopened_file_size);
  // The file should not have shrunk
  pbl_test_assert(reopened_file_size >= grown_file_size);

  // Verify all data survived the close/reopen
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    verify(&file, key, key_len, val, val_len);
  }

  pbl_settings_close(&file);
}

// A growable file opened with a larger initial size than it was created with keeps its size, and
// grows when needed instead of writing past its end.
PBL_TEST(settings, growable_reopen_larger_initial_size) {
  const int max_cap = 32768;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tl", max_cap, 2048));
  const int small_size = pbl_fs_size(&file.iter.file);
  pbl_settings_close(&file);

  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tl", max_cap, 16384));
  pbl_test_assert_eq(file.max_space_total, small_size);

  uint8_t key[5];
  uint8_t val[128];
  memset(val, 0x5A, sizeof(val));
  const int num_records = 65;
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    pbl_test_assert_ok(pbl_settings_set(&file, key, 4, val, sizeof(val)));
  }
  pbl_test_assert(pbl_fs_size(&file.iter.file) > small_size);
  pbl_settings_close(&file);

  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tl", max_cap, 2048));
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    verify(&file, key, 4, val, sizeof(val));
  }
  pbl_settings_close(&file);
}

PBL_TEST(settings, open_and_lookup_scale_linearly) {
  const int num_records = 400;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/lin", 1024 * 1024, 4096));

  uint8_t key[5];
  uint8_t val[256];
  memset(val, 0x5A, sizeof(val));
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    pbl_test_assert_ok(pbl_settings_set(&file, key, 4, val, sizeof(val)));
  }
  const int num_pages = pbl_fs_size(&file.iter.file) / 4000 + 1;
  pbl_settings_close(&file);

  uint32_t reads = fake_flash_read_count();
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/lin", 1024 * 1024, 4096));
  reads = fake_flash_read_count() - reads;
  pbl_test_assert(reads <= 3 * (num_records + num_pages));

  uint32_t lookup_reads = fake_flash_read_count();
  pbl_test_assert(!pbl_settings_exists(&file, (uint8_t *)"none", 4));
  lookup_reads = fake_flash_read_count() - lookup_reads;
  pbl_test_assert(lookup_reads <= 2 * (num_records + num_pages));

  pbl_settings_close(&file);
}

// Compaction shrinks a grown growable file back toward the initial allocation when most
// records have been deleted, so a brief storage burst doesn't permanently hold flash.
PBL_TEST(settings, growable_shrinks_on_compact) {
  printf("\nTesting growable file shrink on compact...\n");

  const int initial_alloc = 2048;
  const int max_cap = 32768;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tk", max_cap, initial_alloc));

  uint8_t key[5];
  int key_len = 4;
  uint8_t val[128];
  int val_len = sizeof(val);
  memset(val, 0x77, val_len);

  // Drive enough writes to push past several doublings.
  const int num_records = 65;
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    pbl_test_assert_ok(pbl_settings_set(&file, key, key_len, val, val_len));
  }

  const int grown_file_size = pbl_fs_size(&file.iter.file);
  const int grown_alloc = file.alloc_used_space;
  printf("Grown: file_size=%d alloc=%d\n", grown_file_size, grown_alloc);
  pbl_test_assert(grown_alloc > initial_alloc);

  // Delete almost everything. Leave one record so we still exercise the rewrite path.
  for (int i = 0; i < num_records - 1; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    pbl_test_assert_ok(pbl_settings_delete(&file, key, key_len));
  }

  // Force compact. Should drop alloc to the smallest doubling that fits 2x used.
  pbl_test_assert_ok(pbl_settings_compact(&file));

  const int shrunk_file_size = pbl_fs_size(&file.iter.file);
  const int shrunk_alloc = file.alloc_used_space;
  printf("Shrunk: file_size=%d alloc=%d\n", shrunk_file_size, shrunk_alloc);
  pbl_test_assert(shrunk_alloc < grown_alloc);
  pbl_test_assert(shrunk_file_size < grown_file_size);

  // The remaining record must still be readable after the shrink-rewrite.
  snprintf((char *)key, sizeof(key), "k%03d", num_records - 1);
  val[0] = (uint8_t)(num_records - 1);
  verify(&file, key, key_len, val, val_len);

  pbl_settings_close(&file);
}

// A non-growable file (pbl_settings_open with the legacy API) must not shrink during
// compaction. The pre-allocation guarantee is part of the contract.
PBL_TEST(settings, non_growable_does_not_shrink_on_compact) {
  printf("\nTesting non-growable file does not shrink on compact...\n");

  const int max_used = 8192;
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/tn", max_used));

  const int initial_alloc = file.alloc_used_space;
  const int initial_file_size = pbl_fs_size(&file.iter.file);
  printf("Initial: file_size=%d alloc=%d\n", initial_file_size, initial_alloc);

  uint8_t key[5];
  int key_len = 4;
  uint8_t val[32];
  int val_len = sizeof(val);
  memset(val, 0x33, val_len);

  // Write a few small records, then delete all of them.
  for (int i = 0; i < 10; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    pbl_test_assert_ok(pbl_settings_set(&file, key, key_len, val, val_len));
  }
  for (int i = 0; i < 10; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    pbl_test_assert_ok(pbl_settings_delete(&file, key, key_len));
  }
  pbl_test_assert_ok(pbl_settings_compact(&file));

  const int post_alloc = file.alloc_used_space;
  const int post_file_size = pbl_fs_size(&file.iter.file);
  printf("After compact: file_size=%d alloc=%d\n", post_file_size, post_alloc);
  pbl_test_assert_eq(post_alloc, initial_alloc);
  pbl_test_assert_eq(post_file_size, initial_file_size);

  pbl_settings_close(&file);
}

// Migration: a file written by a prior firmware via pbl_settings_open with a small
// max_used_space must reopen as growable without losing data, and its physical allocation
// must be adopted (not silently shrunk to the new initial_alloc_size).
PBL_TEST(settings, growable_migration_from_non_growable) {
  printf("\nTesting migration from non-growable to growable...\n");

  const int legacy_max = 6144;
  uint8_t key[5];
  int key_len = 4;
  uint8_t val[64];
  int val_len = sizeof(val);
  memset(val, 0x5A, val_len);

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/tm", legacy_max));
  int legacy_file_size = pbl_fs_size(&file.iter.file);
  printf("Legacy file size: %d\n", legacy_file_size);

  const int num_records = 20;
  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    pbl_test_assert_ok(pbl_settings_set(&file, key, key_len, val, val_len));
  }
  pbl_settings_close(&file);

  const int new_initial_alloc = 4096;
  const int new_max = 1024 * 1024;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/tm", new_max, new_initial_alloc));

  int reopened_file_size = pbl_fs_size(&file.iter.file);
  printf("Reopened (as growable) file size: %d\n", reopened_file_size);
  // The pre-allocated legacy file must not be shrunk on reopen.
  pbl_test_assert(reopened_file_size >= legacy_file_size);

  for (int i = 0; i < num_records; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    val[0] = (uint8_t)i;
    verify(&file, key, key_len, val, val_len);
  }

  pbl_settings_close(&file);
}

// Test that we can start searching beginning at the record we previously found in a recent
// call into settings file. This makes sure we don't start searching at the beginning of a file
// each API call.
extern uint32_t pbl_settings__raw_iter_get_num_record_searches(void);
PBL_TEST(settings, iterator_wrapping) {
  printf("Testing that we can call get_len and get without iterator searching again\n");

  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_no_move", 4096));

  uint8_t key[5];
  int key_len = 4;
  uint8_t val[5];
  int val_len = 4;

  const int NUM_RECORDS = 128;

  // First, fill half the file up with random keys and values. This reduces
  // our usable space to slightly less than 2048 bytes.
  for (int i = 0; i < NUM_RECORDS; i++) {
    snprintf((char *)key, sizeof(key), "k%03d", i);
    snprintf((char *)val, sizeof(val), "v%03d", i);
    set_and_verify(&file, key, key_len, val, val_len);
  }

  const int search_for_idx = 57;
  snprintf((char *)key, sizeof(key), "k%03d", search_for_idx);

  // Move iter to the beginning to bring to a known state
  pbl_settings__raw_iter_begin(&file.iter);

  // Get the iter to the record we want
  pbl_test_assert(pbl_settings_exists(&file, key, key_len));

  // Check that we can do a get_len and we don't search past the current record
  int before_count = pbl_settings__raw_iter_get_num_record_searches();
  pbl_test_assert_eq(key_len, pbl_settings_get_len(&file, key, key_len));
  int after_count = pbl_settings__raw_iter_get_num_record_searches();
  pbl_test_assert_eq(before_count, after_count);

  // Check that we can do a get and we don't search past the current record
  before_count = pbl_settings__raw_iter_get_num_record_searches();
  pbl_test_assert_ok(pbl_settings_get(&file, key, key_len, val, val_len));
  after_count = pbl_settings__raw_iter_get_num_record_searches();
  pbl_test_assert_eq(before_count, after_count);

  // Force us to move to the record `search_for_idx` + 1
  pbl_settings__raw_iter_next(&file.iter);

  // We now are forced to start searching in the middle, wrap around, and continue searching
  // from the beginning. This will result in us calling `pbl_settings__raw_iter_next` NUM_RECORDS -
  // 1 times.
  before_count = pbl_settings__raw_iter_get_num_record_searches();
  pbl_test_assert_ok(pbl_settings_get(&file, key, key_len, val, val_len));
  after_count = pbl_settings__raw_iter_get_num_record_searches();
  pbl_test_assert_eq(NUM_RECORDS - 1, after_count - before_count);
}

PBL_TEST(settings, rewrite_filtered_oom) {
  printf("\nTesting that compaction aborts cleanly when pbl_malloc fails...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_rewrite_oom", 4096));
  uint8_t key[4];
  int key_len = sizeof(key) - 1;
  memcpy(key, "key", sizeof(key));
  uint8_t val[4];
  int val_len = sizeof(val) - 1;
  memcpy(val, "val", sizeof(val));
  set_and_verify(&file, key, key_len, val, val_len);

  // Compaction under OOM must fail without crashing and without touching
  // the on-disk file.
  stub_pbl_malloc_set_should_fail(true);
  pbl_test_assert_eq(-ENOMEM, pbl_settings_compact(&file));
  stub_pbl_malloc_set_should_fail(false);

  // The file must still be open and intact.
  verify(&file, key, key_len, val, val_len);

  // Once memory is available again, compaction must succeed.
  pbl_test_assert_ok(pbl_settings_compact(&file));
  verify(&file, key, key_len, val, val_len);

  pbl_settings_close(&file);

  // And the data must survive a reopen.
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_rewrite_oom", 4096));
  verify(&file, key, key_len, val, val_len);
  pbl_settings_close(&file);
}

PBL_TEST(settings, rewrite_small_heap) {
  printf("\nTesting that a full file of small records compacts without a large buffer...\n");
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/test_file_rewrite_small_heap", 4096));
  uint8_t key[] = "steps";
  int key_len = sizeof(key) - 1;
  uint8_t val[120];

  // Only allocations a little larger than the record may succeed, as on a
  // fragmented heap. Overwriting the record fills the file, so the sets below
  // only succeed if compaction does.
  stub_pbl_malloc_set_max_size(256);
  for (int i = 0; i < 100; i++) {
    memset(val, i, sizeof(val));
    pbl_test_assert_ok(pbl_settings_set(&file, key, key_len, val, sizeof(val)));
  }
  verify(&file, key, key_len, val, sizeof(val));
  pbl_settings_close(&file);
}

static int s_watch_calls;
static uint8_t s_watch_key[8];
static size_t s_watch_key_len;

static void prv_watch_cb(const void *key, size_t key_len, time_t last_modified, void *user_data) {
  pbl_test_assert_ptr_eq(user_data, &s_watch_calls);
  memcpy(s_watch_key, key, key_len);
  s_watch_key_len = key_len;
  s_watch_calls++;
}

PBL_TEST(settings, watch) {
  static struct pbl_settings_watch watch = {
    .name = "/test_watch",
    .cb = prv_watch_cb,
    .user_data = &s_watch_calls,
  };
  pbl_settings_watch_add(&watch);

  struct pbl_settings_file watched, other;
  pbl_test_assert_ok(pbl_settings_open(&watched, "/test_watch", 4096));
  pbl_test_assert_ok(pbl_settings_open(&other, "/test_watch_other", 4096));

  uint8_t val = 1;
  pbl_test_assert_ok(pbl_settings_set(&other, "key", 3, &val, sizeof(val)));
  pbl_test_assert_eq(s_watch_calls, 0);

  pbl_test_assert_ok(pbl_settings_set(&watched, "key", 3, &val, sizeof(val)));
  pbl_test_assert_eq(s_watch_calls, 1);
  pbl_test_assert_eq(s_watch_key_len, 3);
  pbl_test_assert_mem_eq(s_watch_key, "key", 3);

  pbl_test_assert_ok(pbl_settings_delete(&watched, "key", 3));
  pbl_test_assert_eq(s_watch_calls, 2);

  pbl_settings_close(&other);
  pbl_settings_close(&watched);
}

PBL_TEST(settings, last_modified) {
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/LASTMOD", 4096));
  const uint8_t key = 1;
  const uint8_t val = 2;
  pbl_test_assert_ok(
      pbl_settings_set_with_timestamp(&file, &key, sizeof(key), &val, sizeof(val), 1000000000));
  time_t t = 0;
  pbl_test_assert_ok(pbl_settings_get_last_modified(&file, &key, sizeof(key), &t));
  pbl_test_assert(t == 1000000000);

  const uint8_t none = 3;
  pbl_test_assert_eq(pbl_settings_get_last_modified(&file, &none, sizeof(none), &t), -ENOENT);
  pbl_test_assert_ok(pbl_settings_delete(&file, &key, sizeof(key)));
  pbl_test_assert_eq(pbl_settings_get_last_modified(&file, &key, sizeof(key), &t), -ENOENT);
  pbl_settings_close(&file);
}

typedef struct {
  int count;
  time_t old_time;
  time_t new_time;
  uint8_t new_key;
} RecordTimesContext;

static bool prv_check_record_times_cb(struct pbl_settings_file *file,
                                      struct pbl_settings_record *info, void *context) {
  RecordTimesContext *ctx = context;
  uint8_t key;
  pbl_settings_read_key(file, &key, sizeof(key));
  pbl_test_assert(info->last_modified == ((key == ctx->new_key) ? ctx->new_time : ctx->old_time));
  ctx->count++;
  return true;
}

PBL_TEST(settings, upgrades_for_64_bit_record_times) {
  const time_t now = 1388563200;
  fake_rtc_init(0, now);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/UPG", 4096));
  // Readable by earlier firmware until a time needs 64 bits
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);

  const int num_keys = 20;
  for (uint8_t k = 0; k < num_keys; k++) {
    uint32_t val = 1000 + k;
    set_and_verify(&file, &k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }

  // Past 2106
  const time_t far = 5000000000LL;
  const uint8_t new_key = 100;
  const uint32_t new_val = 42;
  pbl_test_assert_ok(pbl_settings_set_with_timestamp(&file, &new_key, sizeof(new_key), &new_val,
                                                     sizeof(new_val), far));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);

  for (int pass = 0; pass < 2; pass++) {
    for (uint8_t k = 0; k < num_keys; k++) {
      uint32_t val = 1000 + k;
      verify(&file, &k, sizeof(k), (uint8_t *)&val, sizeof(val));
    }
    verify(&file, (uint8_t *)&new_key, sizeof(new_key), (uint8_t *)&new_val, sizeof(new_val));
    RecordTimesContext ctx = {.old_time = now, .new_time = far, .new_key = new_key};
    pbl_settings_each(&file, prv_check_record_times_cb, &ctx);
    pbl_test_assert_eq(ctx.count, num_keys + 1);

    // Reopened past 2106, or it heals
    pbl_settings_close(&file);
    pbl_realtime_set(far);
    pbl_test_assert_ok(pbl_settings_open(&file, "/UPG", 4096));
    pbl_realtime_set(now);
    pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
    pbl_test_assert(file.last_modified == far);
  }

  // Compaction keeps the format
  pbl_test_assert_ok(pbl_settings_compact(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  verify(&file, (uint8_t *)&new_key, sizeof(new_key), (uint8_t *)&new_val, sizeof(new_val));
  pbl_settings_close(&file);
}

PBL_TEST(settings, 64_bit_files_past_2106) {
  fake_rtc_init(0, 5000000000LL);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/NEW", 2048));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_settings_close(&file);

  // Compaction with 64-bit record headers
  prv_test_settings_file_compaction(true /*manual*/);
}

PBL_TEST(settings, time32_file_upgrade_without_room) {
  fake_rtc_init(0, 1388563200);
  struct pbl_settings_file file;
  const int max = 512;
  pbl_test_assert_ok(pbl_settings_open(&file, "/FULL", max));
  uint16_t k = 0;
  const uint8_t val = 7;
  const int rec_size = sizeof(struct pbl_settings__record_hdr_time32) + sizeof(k) + sizeof(val);
  while (file.used_space + 2 * rec_size <= max) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
    k++;
  }
  const uint16_t num_keys = k;
  pbl_test_assert(num_keys > 10);
  // Room for one more record, but not for wider headers
  pbl_test_assert(file.used_space + rec_size <= max);

  const uint16_t new_key = 0xffff;
  pbl_test_assert_eq(pbl_settings_set_with_timestamp(&file, &new_key, sizeof(new_key), &val,
                                                     sizeof(val), 5000000000LL),
                     -ENOSPC);
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  pbl_test_assert(!pbl_settings_exists(&file, &new_key, sizeof(new_key)));
  pbl_test_assert_ok(pbl_settings_set(&file, &new_key, sizeof(new_key), &val, sizeof(val)));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/FULL", max));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  for (k = 0; k < num_keys; k++) {
    verify(&file, (uint8_t *)&k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }
  verify(&file, (uint8_t *)&new_key, sizeof(new_key), (uint8_t *)&val, sizeof(val));
  pbl_settings_close(&file);
}

PBL_TEST(settings, time32_full_file_delete_past_2106) {
  fake_rtc_init(0, 1388563200);
  struct pbl_settings_file file;
  const int max = 512;
  pbl_test_assert_ok(pbl_settings_open(&file, "/FULL", max));
  uint16_t k = 0;
  const uint8_t val = 7;
  while (pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)) == 0) {
    k++;
  }
  const uint16_t num_keys = k;

  // Past 2106 the wider headers don't fit, but deletes still free space
  pbl_realtime_set(5000000000LL);
  const uint16_t new_key = 0xffff;
  pbl_test_assert_eq(pbl_settings_set(&file, &new_key, sizeof(new_key), &val, sizeof(val)),
                     -ENOSPC);
  k = 0;
  pbl_test_assert_ok(pbl_settings_delete(&file, &k, sizeof(k)));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  pbl_test_assert(!pbl_settings_exists(&file, &k, sizeof(k)));

  // The clamped delete survives a reboot
  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/FULL", max));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  pbl_test_assert(!pbl_settings_exists(&file, &k, sizeof(k)));
  for (uint16_t i = 1; i < num_keys; i++) {
    verify(&file, (uint8_t *)&i, sizeof(i), (uint8_t *)&val, sizeof(val));
  }

  // Until there is room to upgrade the file
  int rv;
  while ((rv = pbl_settings_set(&file, &new_key, sizeof(new_key), &val, sizeof(val))) == -ENOSPC) {
    k++;
    pbl_test_assert(k < num_keys);
    pbl_test_assert_ok(pbl_settings_delete(&file, &k, sizeof(k)));
  }
  pbl_test_assert_ok(rv);
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  verify(&file, (uint8_t *)&new_key, sizeof(new_key), (uint8_t *)&val, sizeof(val));
  for (uint16_t i = k + 1; i < num_keys; i++) {
    verify(&file, (uint8_t *)&i, sizeof(i), (uint8_t *)&val, sizeof(val));
  }
  pbl_settings_close(&file);
}

static bool prv_check_dirty_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                               void *context) {
  RecordTimesContext *ctx = context;
  pbl_test_assert(info->dirty);
  pbl_test_assert(info->last_modified == ctx->old_time);
  ctx->count++;
  return true;
}

static bool prv_mark_synced_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                               void *context) {
  uint16_t key;
  pbl_settings_read_key(file, &key, sizeof(key));
  uint16_t *keys = context;
  keys[(*keys)++ + 1] = key;
  return true;
}

PBL_TEST(settings, time32_rewrite_past_2106_grows_the_file) {
  const time_t now = 1388563200;
  fake_rtc_init(0, now);
  struct pbl_settings_file file;
  const int initial_alloc = 2048;
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/GRW", 32768, initial_alloc));

  // Fill the allocation, which then has no room for wider headers
  uint8_t val[32];
  memset(val, 0x5a, sizeof(val));
  const int rec_size =
      sizeof(struct pbl_settings__record_hdr_time32) + sizeof(uint16_t) + sizeof(val);
  uint16_t k = 0;
  while (file.used_space + rec_size <= file.max_space_total) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), val, sizeof(val)));
    k++;
  }
  const uint16_t num_keys = k;
  pbl_test_assert_eq(file.alloc_used_space, initial_alloc);
  uint16_t keys[num_keys + 1];
  keys[0] = 0;
  pbl_settings_each(&file, prv_mark_synced_cb, keys);
  for (int i = 0; i < num_keys; i++) {
    pbl_test_assert_ok(pbl_settings_mark_synced(&file, &keys[i + 1], sizeof(keys[i + 1])));
  }

  pbl_realtime_set(5000000000LL);
  pbl_test_assert_ok(pbl_settings_mark_all_dirty(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_test_assert(file.alloc_used_space > initial_alloc);

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open_growable(&file, "/GRW", 32768, initial_alloc));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  for (k = 0; k < num_keys; k++) {
    verify(&file, (uint8_t *)&k, sizeof(k), val, sizeof(val));
  }
  RecordTimesContext ctx = {.old_time = now};
  pbl_settings_each(&file, prv_check_dirty_cb, &ctx);
  pbl_test_assert_eq(ctx.count, num_keys);
  pbl_settings_close(&file);
}

typedef struct {
  time_t time;
  int rv;
} CopyWithTimeContext;

static void prv_copy_with_time_cb(struct pbl_settings_file *old_file,
                                  struct pbl_settings_file *new_file,
                                  struct pbl_settings_record *info, void *context) {
  CopyWithTimeContext *ctx = context;
  uint8_t key[PBL_SETTINGS_KEY_MAX_LEN];
  uint8_t val[PBL_SETTINGS_VAL_MAX_LEN];
  pbl_settings_read_key(old_file, key, info->key_len);
  pbl_settings_read_val(old_file, val, info->val_len);
  const int rv = pbl_settings_set_with_timestamp(new_file, key, info->key_len, val, info->val_len,
                                                 ctx->time ? ctx->time : info->last_modified);
  if (ctx->rv == 0) {
    ctx->rv = rv;
  }
}

PBL_TEST(settings, rewrite_with_64_bit_times) {
  fake_rtc_init(0, 1388563200);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/RW64", 4096));
  const uint8_t val = 7;
  for (uint8_t k = 0; k < 10; k++) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
  }

  // The new file of a rewrite cannot be upgraded
  CopyWithTimeContext ctx = {.time = 5000000000LL};
  pbl_test_assert_eq(pbl_settings_rewrite(&file, prv_copy_with_time_cb, &ctx), -ENOSPC);
  pbl_test_assert_eq(ctx.rv, -ENOSPC);
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  for (uint8_t k = 0; k < 10; k++) {
    verify(&file, &k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }

  // It can take them once the clock needs them
  pbl_realtime_set(5000000000LL);
  ctx = (CopyWithTimeContext){.time = 6000000000LL};
  pbl_test_assert_ok(pbl_settings_rewrite(&file, prv_copy_with_time_cb, &ctx));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_test_assert(file.last_modified == 6000000000LL);

  // And keeps record times that need them
  pbl_realtime_set(1388563200);
  ctx = (CopyWithTimeContext){};
  pbl_test_assert_ok(pbl_settings_rewrite(&file, prv_copy_with_time_cb, &ctx));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_test_assert(file.last_modified == 6000000000LL);
  for (uint8_t k = 0; k < 10; k++) {
    verify(&file, &k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }
  pbl_settings_close(&file);
}

PBL_TEST(settings, time64_file_returns_to_time32) {
  const time_t now = 1388563200;
  fake_rtc_init(0, now);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/HEAL", 4096));
  const uint8_t val = 7;
  for (uint8_t k = 0; k < 10; k++) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
  }

  // A wrong clock past 2106 upgrades the file
  pbl_realtime_set(5000000000LL);
  const uint8_t far_key = 100;
  pbl_test_assert_ok(pbl_settings_set(&file, &far_key, sizeof(far_key), &val, sizeof(val)));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);

  // A compaction keeps it while the clock is wrong, even without such record times
  pbl_test_assert_ok(pbl_settings_delete(&file, &far_key, sizeof(far_key)));
  pbl_test_assert_ok(pbl_settings_compact(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);

  // and while a record time needs it
  pbl_realtime_set(now);
  pbl_test_assert_ok(pbl_settings_set_with_timestamp(&file, &far_key, sizeof(far_key), &val,
                                                     sizeof(val), 5000000000LL));
  pbl_test_assert_ok(pbl_settings_compact(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_test_assert_ok(pbl_settings_mark_all_dirty(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);

  // Then a rewrite returns to 32-bit times once the clock is corrected
  pbl_test_assert_ok(pbl_settings_delete(&file, &far_key, sizeof(far_key)));
  pbl_test_assert_ok(pbl_settings_mark_all_dirty(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);

  // As does a compaction
  pbl_test_assert_ok(pbl_settings_set_with_timestamp(&file, &far_key, sizeof(far_key), &val,
                                                     sizeof(val), 5000000000LL));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_test_assert_ok(pbl_settings_delete(&file, &far_key, sizeof(far_key)));
  pbl_test_assert_ok(pbl_settings_compact(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/HEAL", 4096));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  for (uint8_t k = 0; k < 10; k++) {
    verify(&file, &k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }
  pbl_test_assert(!pbl_settings_exists(&file, &far_key, sizeof(far_key)));
  RecordTimesContext ctx = {.old_time = now, .new_key = far_key};
  pbl_settings_each(&file, prv_check_record_times_cb, &ctx);
  pbl_test_assert_eq(ctx.count, 10);
  pbl_settings_close(&file);
}

PBL_TEST(settings, automatic_compaction_returns_to_time32) {
  fake_rtc_init(0, 1388563200);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/AUTO", 512));
  const uint8_t key = 1;
  const uint8_t far_key = 2;
  uint8_t val[32] = {};
  pbl_test_assert_ok(pbl_settings_set_with_timestamp(&file, &far_key, sizeof(far_key), val,
                                                     sizeof(val), 5000000000LL));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_test_assert_ok(pbl_settings_delete(&file, &far_key, sizeof(far_key)));

  // Overwrites fill the file with dead records until one compacts it
  for (int i = 1; file.iter.file_hdr.version == SETTINGS_FILE_VERSION; i++) {
    pbl_test_assert(i < 1000);
    memcpy(val, &i, sizeof(i));
    pbl_test_assert_ok(pbl_settings_set(&file, &key, sizeof(key), val, sizeof(val)));
  }
  verify(&file, (uint8_t *)&key, sizeof(key), val, sizeof(val));
  const int used_space = file.used_space;

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/AUTO", 512));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  pbl_test_assert_eq(file.used_space, used_space);
  verify(&file, (uint8_t *)&key, sizeof(key), val, sizeof(val));
  pbl_settings_close(&file);
}

PBL_TEST(settings, automatic_compaction_keeps_room_for_64_bit_time) {
  fake_rtc_init(0, 1388563200);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/KEEP", 512));
  const uint8_t key = 1;
  const uint8_t far_key = 2;
  uint8_t val[32] = {};
  pbl_test_assert_ok(pbl_settings_set_with_timestamp(&file, &far_key, sizeof(far_key), val,
                                                     sizeof(val), 5000000000LL));
  pbl_test_assert_ok(pbl_settings_delete(&file, &far_key, sizeof(far_key)));

  // Fill the file with dead records, then write one that compacts it
  const int rec_size = sizeof(struct pbl_settings__record_hdr_time64) + sizeof(key) + sizeof(val);
  for (int i = 1; file.used_space + file.dead_space + rec_size <= file.max_space_total; i++) {
    memcpy(val, &i, sizeof(i));
    pbl_test_assert_ok(pbl_settings_set(&file, &key, sizeof(key), val, sizeof(val)));
  }
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  const int dead_space = file.dead_space;
  pbl_test_assert_ok(pbl_settings_set_with_timestamp(&file, &far_key, sizeof(far_key), val,
                                                     sizeof(val), 6000000000LL));
  pbl_test_assert(file.dead_space < dead_space);
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);

  pbl_settings_close(&file);
  pbl_realtime_set(6000000000LL);
  pbl_test_assert_ok(pbl_settings_open(&file, "/KEEP", 512));
  pbl_test_assert(file.last_modified == 6000000000LL);
  verify(&file, (uint8_t *)&key, sizeof(key), val, sizeof(val));
  verify(&file, (uint8_t *)&far_key, sizeof(far_key), val, sizeof(val));
  pbl_settings_close(&file);
}

PBL_TEST(settings, time64_file_heals_at_open) {
  const time_t now = 1388563200;
  fake_rtc_init(0, now);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/OPEN", 4096));
  const uint8_t val = 7;
  for (uint8_t k = 0; k < 10; k++) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
  }

  // Records written while the clock was wrongly past 2106
  pbl_realtime_set(5000000000LL);
  const uint8_t far_key = 100;
  pbl_test_assert_ok(pbl_settings_set(&file, &far_key, sizeof(far_key), &val, sizeof(val)));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_settings_close(&file);

  // Stay while it is
  pbl_test_assert_ok(pbl_settings_open(&file, "/OPEN", 4096));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION);
  pbl_settings_close(&file);

  // Once it is corrected, the next open returns the file to 32-bit times, with the times past
  // 2106 clamped to now
  const time_t later = now + 1000;
  pbl_realtime_set(later);
  pbl_test_assert_ok(pbl_settings_open(&file, "/OPEN", 4096));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  for (uint8_t k = 0; k < 10; k++) {
    verify(&file, &k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }
  verify(&file, (uint8_t *)&far_key, sizeof(far_key), (uint8_t *)&val, sizeof(val));
  RecordTimesContext ctx = {.old_time = now, .new_time = later, .new_key = far_key};
  pbl_settings_each(&file, prv_check_record_times_cb, &ctx);
  pbl_test_assert_eq(ctx.count, 11);
  pbl_test_assert(file.last_modified == later);
  pbl_settings_close(&file);

  pbl_test_assert_ok(pbl_settings_open(&file, "/OPEN", 4096));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  pbl_settings_close(&file);
}

static void prv_copy_now_cb(struct pbl_settings_file *old_file, struct pbl_settings_file *new_file,
                            struct pbl_settings_record *info, void *context) {
  uint8_t key[PBL_SETTINGS_KEY_MAX_LEN];
  uint8_t val[PBL_SETTINGS_VAL_MAX_LEN];
  pbl_settings_read_key(old_file, key, info->key_len);
  pbl_settings_read_val(old_file, val, info->val_len);
  int *rv = context;
  if (*rv == 0) {
    *rv = pbl_settings_set(new_file, key, info->key_len, val, info->val_len);
  }
}

static bool prv_check_times_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                               void *context) {
  RecordTimesContext *ctx = context;
  pbl_test_assert(info->last_modified == ctx->old_time);
  ctx->count++;
  return true;
}

PBL_TEST(settings, time32_full_file_rewrite_past_2106) {
  const time_t now = 1388563200;
  fake_rtc_init(0, now);
  struct pbl_settings_file file;
  const int max = 512;
  pbl_test_assert_ok(pbl_settings_open(&file, "/FULLRW", max));
  uint16_t k = 0;
  const uint8_t val = 7;
  while (pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)) == 0) {
    k++;
  }
  const uint16_t num_keys = k;

  // No room for wider headers: the records are copied with their times clamped
  pbl_realtime_set(5000000000LL);
  int rv = 0;
  pbl_test_assert_ok(pbl_settings_rewrite(&file, prv_copy_now_cb, &rv));
  pbl_test_assert_ok(rv);
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);
  RecordTimesContext ctx = {.old_time = (time_t)UINT32_MAX - 1};
  pbl_settings_each(&file, prv_check_times_cb, &ctx);
  pbl_test_assert_eq(ctx.count, num_keys);

  // Times kept by the callback fit as they are
  pbl_test_assert_ok(pbl_settings_mark_all_dirty(&file));
  pbl_test_assert_eq(file.iter.file_hdr.version, SETTINGS_FILE_VERSION_TIME32);

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/FULLRW", max));
  for (k = 0; k < num_keys; k++) {
    verify(&file, (uint8_t *)&k, sizeof(k), (uint8_t *)&val, sizeof(val));
  }
  pbl_settings_close(&file);
}

PBL_TEST(settings, deletes_are_dead_space) {
  fake_rtc_init(0, 1388563200);
  struct pbl_settings_file file;
  pbl_test_assert_ok(pbl_settings_open(&file, "/DEAD", 4096));
  const uint8_t val = 7;
  for (uint8_t k = 0; k < 20; k++) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
  }
  const int used_space = file.used_space;
  for (uint8_t k = 0; k < 10; k++) {
    pbl_test_assert_ok(pbl_settings_delete(&file, &k, sizeof(k)));
  }
  pbl_test_assert(file.used_space < used_space);
  // Setting a deleted key again, then deleting it again
  for (uint8_t k = 0; k < 5; k++) {
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
    pbl_test_assert_ok(pbl_settings_delete(&file, &k, sizeof(k)));
    pbl_test_assert_ok(pbl_settings_set(&file, &k, sizeof(k), &val, sizeof(val)));
  }
  const struct pbl_settings_file before = file;

  pbl_settings_close(&file);
  pbl_test_assert_ok(pbl_settings_open(&file, "/DEAD", 4096));
  pbl_test_assert_eq(file.used_space, before.used_space);
  pbl_test_assert_eq(file.dead_space, before.dead_space);
  pbl_settings_close(&file);
}
