/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/kernel/build_id.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>

#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <logging/backends/flash.h>
#include <pbl_test.h>

PBL_TEST_SETUP(log_flash) {
  fake_spi_flash_init(0, 32U * 1024U * 1024U);
}

PBL_TEST_TEARDOWN(log_flash) {
  fake_flash_assert_untouched_outside(PART_DEBUG_DB_OFFSET,
                                      PART_DEBUG_DB_OFFSET + PART_DEBUG_DB_SIZE);
  fake_spi_flash_cleanup();
}

typedef struct {
  char **msg_arr;
  int curr_msg_idx;
  int num_items;
  int num_processed;
} ExpectedMessage;

static ExpectedMessage s_msg;

void test_log_flash_get_info(uint32_t *tot_size, uint32_t *erase_unit_size, uint32_t *chunk_size,
                             uint32_t *page_hdr_size);

const uint8_t *pbl_build_id_get(size_t *out_len) {
  static uint8_t build_id[20] = {0xee, 0xd2, 0xbf, 0x50, 0x5b, 0x59, 0x04, 0xb5, 0x14, 0x98,
                                 0x28, 0xb9, 0x56, 0x6d, 0x26, 0xc5, 0x9b, 0x68, 0xe9, 0xcc};

  if (out_len) {
    *out_len = sizeof(build_id);
  }

  return (uint8_t *)&build_id[0];
}

static void prv_copy_build_id_hex_string(char *buffer, size_t buffer_bytes_left) {
  size_t build_id_bytes_left;
  const uint8_t *build_id = pbl_build_id_get(&build_id_bytes_left);
  byte_stream_to_hex_string(buffer, buffer_bytes_left, build_id, build_id_bytes_left, false);
}

int pbl_log_get_bin_format(char *buffer, int buffer_len, const uint8_t log_level,
                           const char *src_filename_path, int src_line_number, const char *fmt,
                           ...) {
  va_list fmt_args;
  va_start(fmt_args, fmt);
  int len = vsnprintf(buffer, buffer_len, fmt, fmt_args);
  va_end(fmt_args);
  return (len);
}

static char *get_expected_msg(void) {
  pbl_test_assert(s_msg.msg_arr != nullptr);
  pbl_test_assert(s_msg.curr_msg_idx < s_msg.num_items);
  char *expected_msg = nullptr;
  if (s_msg.num_processed != 0) {
    expected_msg = s_msg.msg_arr[s_msg.curr_msg_idx - 1];
  }
  s_msg.curr_msg_idx++;
  s_msg.num_processed++;
  return (expected_msg);
}

static bool prv_flash_log_line_dump(uint8_t *msg, uint32_t tot_len) {
  char buf[tot_len + 1];
  memcpy(&buf, (char *)msg, tot_len);
  buf[tot_len] = '\0';
  //  printf("-%s\n", buf);
  char *expected_msg = get_expected_msg();
  if (expected_msg) {
    bool msg_matches_expected = (memcmp(msg, expected_msg, tot_len) == 0);
    pbl_test_assert(msg_matches_expected);
  } else {
    // the first line should always end with the build id
    char build_id_string[64];
    prv_copy_build_id_hex_string(build_id_string, 64);
    int id_len = strlen(build_id_string);
    char *log_build_id = &buf[tot_len - id_len];

    bool log_contains_build_id = (memcmp(log_build_id, build_id_string, id_len) == 0);
    pbl_test_assert(log_contains_build_id);
  }

  return true;
}

bool s_completed = false;
bool s_completed_success = false;
static void prv_flash_log_dump_completed_cb(bool success) {
  PBL_LOG_DBG("Called prv_flash_log_dump_completed_cb(%d)", (int)success);
  s_completed = true;
  s_completed_success = success;
}

static void setup_and_test_expected_msg(char **msg_arr, int log_gen, int start_idx, int num_items) {
  for (int i = start_idx; i < num_items; i++) {
    char *msg = msg_arr[i];
    uint32_t addr = pbl_log__flash_storage_log_start(strlen(msg));
    pbl_test_assert(addr != PBL_LOG__FLASH_INVALID_ADDR);

    bool rv = pbl_log__flash_storage_write((uint8_t *)msg, addr, strlen(msg));
    pbl_test_assert(rv);
  }

  ExpectedMessage newmsg = {
    .msg_arr = msg_arr,
    .curr_msg_idx = 0,
    .num_items = (num_items + 1), // + 1 for build id line
    .num_processed = 0,
  };

  s_msg = newmsg;

  s_completed = false;
  bool success =
      pbl_log_flash_dump(log_gen, prv_flash_log_line_dump, prv_flash_log_dump_completed_cb);
  pbl_test_assert(success);
  while (!s_completed) {
    fake_sys_work_callbacks_invoke_pending();
  }
  pbl_test_assert(s_completed_success);

  pbl_test_assert_eq(s_msg.num_processed, s_msg.num_items);
}

static char **generate_unique_logs(size_t space_avail, size_t log_len, int *num_logs) {
  *num_logs = space_avail / (log_len + 2); // add 2 for overhead per log

  char msg[log_len + 1];

  char **msg_arr = malloc(*num_logs * sizeof(char *));

  for (int i = 0; i < *num_logs; i++) {
    uint32_t uniq_msg_id = 0xDEADDEAD - i + (i << 16);

    char buf[20];
    snprintf(buf, sizeof(buf), "%x", uniq_msg_id);

    for (int j = 0; j < log_len; j += strlen(buf)) {
      memcpy(&msg[j], buf, PBL_MIN(strlen(buf), log_len - j));
    }

    msg[log_len] = '\0';
    msg_arr[i] = strdup(msg);
  }

  return (msg_arr);
}

static void free_logs(char **msg_arr, int num_logs) {
  for (int i = 0; i < num_logs; i++) {
    free(msg_arr[i]);
  }
  free(msg_arr);
}

//
// Actual Tests
//

//! Simple test to confirm that we can log and read back several messages
PBL_TEST(log_flash, basic) {
  pbl_log__flash_storage_init();

  const char *test_messages[] = {
    "A simple test log message! Woohoo!", "Another message", "ABCDEFG 0123456789",
    "Last simple test message"
  };

  int num_messages = PBL_ARRAY_SIZE(test_messages);

  setup_and_test_expected_msg((char **)test_messages, 0, 0, num_messages);
}

//! Auto generate unique log messages of uniform length which span multiple log
//! chunks. Try several log message lengths
PBL_TEST(log_flash, multi_region) {
  const uint32_t header_overhead = 8 * 28;
  const uint32_t space_avail = 64 * 1024 - header_overhead;

  for (int log_len = 2; log_len < 128; log_len += 3) {
    test_log_flash__teardown();
    test_log_flash__setup();
    pbl_log__flash_storage_init();
    int num_logs;
    char **logs = generate_unique_logs(space_avail, log_len, &num_logs);
    setup_and_test_expected_msg(logs, 0, 0, num_logs);
    free_logs(logs, num_logs);
  }
}

//!
PBL_TEST(log_flash, wrap) {
  pbl_log__flash_storage_init();

  uint32_t tot_size, erase_size, page_size, page_hdr_size;

  test_log_flash_get_info(&tot_size, &erase_size, &page_size, &page_hdr_size);

  int num_pages = tot_size / page_size;

  uint32_t space_avail = tot_size - num_pages * page_hdr_size;

  // make sure the logs are of an appropriate size such that each page will
  // be entirely filled
  int log_len = 2;
  pbl_test_assert((page_size - page_hdr_size) % (2 + log_len) == 0);

  // fill up all of our log record space
  int num_logs;
  char **logs = generate_unique_logs(space_avail, log_len, &num_logs);
  setup_and_test_expected_msg(logs, 0, 0, num_logs);

  // write two more additional logs which should cause the first erase
  // region to get erased
  logs = realloc(logs, sizeof(char *) * (num_logs + 2));
  logs[num_logs] = strdup("Let's test if wrap around is working!");
  logs[num_logs + 1] = strdup("This should be on an early page");

  int start_log = num_logs / (tot_size / erase_size);
  int num_wrapped = num_logs - start_log;
  setup_and_test_expected_msg(&logs[start_log], 0, num_wrapped, num_wrapped + 2);

  free_logs(logs, num_logs + 2);
}

//! Keep simulating reboots and generating new logs. Confirm that
//! the most recent generations are not removed during reboots.
PBL_TEST(log_flash, generations) {
  uint32_t tot_size, erase_size, page_size, page_hdr_size;
  test_log_flash_get_info(&tot_size, &erase_size, &page_size, &page_hdr_size);

  int gens_avail = (tot_size - erase_size) / page_size;

  char *log = malloc(100);
  for (int i = 0; i < 533; i++) {
    pbl_log__flash_storage_init();

    // Write the new message
    snprintf(log, 100, "Generation 0x%x", i);
    setup_and_test_expected_msg(&log, 0, 0, 1);

    for (int gen = 0; gen < PBL_MIN(gens_avail, i); gen++) {
      // Check to make sure the most recent log gens are around
      snprintf(log, 100, "Generation 0x%x", i - gen);
      setup_and_test_expected_msg(&log, gen, 1, 1);
    }
  }

  free(log);
}

//! Test the case where the most recent log generation has wrapped the logging
//! region many times.  Confirm that upon reboot, the most recent messages from
//! that generation remain
static int s_long_lived_last_val = -1;
static bool flash_log_line_dump_long_lived(uint8_t *msg, uint32_t tot_len) {
  static bool got_first_line = false;
  if (!got_first_line) {
    got_first_line = true;
    return (true);
  }

  char buf[tot_len + 1];
  memcpy(&buf, (char *)msg, tot_len);
  buf[tot_len] = '\0';

  PBL_LOG_DBG("flash_log_line_dump_long_lived: got %s", buf);

  int curr_val;
  int filled = sscanf(buf, "Loop Counter %d", &curr_val);
  pbl_test_assert_eq(filled, 1);

  if (s_long_lived_last_val != -1) {
    pbl_test_assert_eq(s_long_lived_last_val + 1, curr_val);
  }

  s_long_lived_last_val = curr_val;
  PBL_LOG_DBG("flash_log_line_dump_long_lived: got %s, last_val:%d", buf, s_long_lived_last_val);

  return (true);
}

PBL_TEST(log_flash, long_lived_log) {
  pbl_log__flash_storage_init();

  uint32_t start_addr = pbl_log__flash_storage_log_start(1);
  char *msg = "h";
  bool rv = pbl_log__flash_storage_write((uint8_t *)msg, start_addr, 1);
  pbl_test_assert(rv);

  uint32_t tot_size, erase_size, page_size, page_hdr_size;
  test_log_flash_get_info(&tot_size, &erase_size, &page_size, &page_hdr_size);

  uint32_t addr = PBL_LOG__FLASH_INVALID_ADDR;
  int loop_count = 0;
  char *log = malloc(100);
  int num_half_wraps = 0;
  int tot_half_wraps = 5; // make odd so we wrap into the middle of the log region

  while (num_half_wraps < tot_half_wraps) {
    loop_count++;
    snprintf(log, 100, "Loop Counter %d", loop_count);
    addr = pbl_log__flash_storage_log_start(strlen(log));
    pbl_test_assert(addr != PBL_LOG__FLASH_INVALID_ADDR);
    rv = pbl_log__flash_storage_write((uint8_t *)log, addr, strlen(log));
    pbl_test_assert(rv);

    if (addr == start_addr || (addr == (start_addr + erase_size - page_size))) {
      num_half_wraps++;
    }
  }

  // simulate a reboot
  pbl_log__flash_storage_init();

  // check to see that the most recent messages (largest loop count numbers)
  // are left
  s_completed = false;
  rv = pbl_log_flash_dump(1, flash_log_line_dump_long_lived, prv_flash_log_dump_completed_cb);
  pbl_test_assert(rv);

  while (!s_completed) {
    fake_sys_work_callbacks_invoke_pending();
  }
  pbl_test_assert(s_completed_success);

  pbl_test_assert_eq(s_long_lived_last_val, loop_count);
}

//! Check error handling for some of the different edge cases
PBL_TEST(log_flash, errors) {
  pbl_log__flash_storage_init();

  uint32_t start_addr = pbl_log__flash_storage_log_start(0);
  pbl_test_assert_eq(start_addr, PBL_LOG__FLASH_INVALID_ADDR);

  char *msg = "0123456789";
  start_addr = pbl_log__flash_storage_log_start(10);
  pbl_test_assert(start_addr != PBL_LOG__FLASH_INVALID_ADDR);
  bool rv = pbl_log__flash_storage_write((uint8_t *)msg, start_addr, strlen(msg));
  pbl_test_assert(rv);

  rv = pbl_log__flash_storage_write((uint8_t *)msg, start_addr, strlen(msg));
  pbl_test_assert(!rv);

  setup_and_test_expected_msg(&msg, 0, 1, 1);
}

//! A write that fails stops the storage, what it holds can still be dumped
PBL_TEST(log_flash, write_error_stops_logging) {
  pbl_log__flash_storage_init();

  char *msgs[] = {"Stored before the error", "And this one too"};
  setup_and_test_expected_msg(msgs, 0, 0, 2);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_WRITE, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pbl_log__flash_storage_log_start(10), PBL_LOG__FLASH_INVALID_ADDR);
  pbl_test_assert(!pbl_log__flash_storage_is_enabled());

  // Not even once the flash works again
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);
  pbl_test_assert_eq(pbl_log__flash_storage_log_start(10), PBL_LOG__FLASH_INVALID_ADDR);

  setup_and_test_expected_msg(msgs, 0, 2, 2);
}

//! A boot that cannot erase a page for its logs still finds those of the boot before
PBL_TEST(log_flash, init_error_keeps_previous_logs) {
  pbl_log__flash_storage_init();

  uint32_t tot_size, erase_size, page_size, page_hdr_size;
  test_log_flash_get_info(&tot_size, &erase_size, &page_size, &page_hdr_size);

  // fill up all the pages, so that the next boot has to erase one
  int num_pages = tot_size / page_size;
  int log_len = 2;
  int num_logs;
  char **logs = generate_unique_logs(tot_size - num_pages * page_hdr_size, log_len, &num_logs);
  setup_and_test_expected_msg(logs, 0, 0, num_logs);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0U, UINT32_MAX, -EIO);
  pbl_log__flash_storage_init();
  pbl_test_assert(!pbl_log__flash_storage_is_enabled());
  pbl_test_assert_eq(pbl_log__flash_storage_log_start(10), PBL_LOG__FLASH_INVALID_ADDR);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  setup_and_test_expected_msg(logs, 1, num_logs, num_logs);

  free_logs(logs, num_logs);
}

//! Make sure that when we chunk up our writes for a log message, the lines
//! are saved as expected and that bogus writes after a record has been written
//! do not take
PBL_TEST(log_flash, multi_writes_per_log) {
  pbl_log__flash_storage_init();

  const int log_len = 49;
  int num_logs = 0;
  char **logs = generate_unique_logs(20222, log_len, &num_logs);

  for (int i = 0; i < num_logs; i++) {
    uint8_t write_sizes[4] = {log_len / 2, log_len / 4, log_len / 8, log_len};

    int bytes_remaining = log_len;
    uint32_t addr = pbl_log__flash_storage_log_start(log_len);
    pbl_test_assert(addr != PBL_LOG__FLASH_INVALID_ADDR);
    char *curr_msg = logs[i];
    bool rv;
    for (int j = 0; j < PBL_ARRAY_SIZE(write_sizes); j++) {
      int bytes_to_write = PBL_MIN(bytes_remaining, write_sizes[j]);
      int offset = log_len - bytes_remaining;

      rv = pbl_log__flash_storage_write((uint8_t *)&curr_msg[offset], addr, bytes_to_write);
      pbl_test_assert(rv);
      bytes_remaining -= bytes_to_write;
    }

    // try to write something past the end to ensure it doesn't take
    uint8_t buf[128] = {};
    rv = pbl_log__flash_storage_write(&buf[0], addr, sizeof(buf));
    pbl_test_assert(!rv);
  }

  setup_and_test_expected_msg(logs, 0, num_logs, num_logs);
}
