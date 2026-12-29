/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/crc/crc.h>
#include <pbl/fs/fs.h>
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/pp/transport.h>
#include <pbl/task_wdt/task_wdt.h>
#include <pbl/util/list.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/applib/data_logging.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/data_logging/data_logging_service.h>
#include <pebble/services/data_logging/dls_list.h>
#include <pebble/services/data_logging/dls_private.h>
#include <pebble/services/data_logging/dls_storage.h>

// Stubs
#include <stdio.h>
#include <stdlib.h>

#include <pbl/kernel/mpu.h>
#include <pbl/kernel/time.h>

#include <fake_app_manager.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_session.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pebble/process_management/process_regions.h>
const struct pbl_mpu_region *process_region_app(void) {
  return nullptr;
}
bool pbl_mpu_region_contains_buffer(const struct pbl_mpu_region *region, const void *buf,
                                    size_t length) {
  return true;
}

// We can't include all of stubs_process_manager because it conflicts with fake_app_manager.h
static int s_process_manager_calls;
bool process_manager_call(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
  s_process_manager_calls++;
  return true;
}

static uint32_t s_flash_ops_at_feed;
static uint32_t s_max_flash_ops_between_feeds;

static uint32_t prv_flash_ops(void) {
  return fake_flash_read_count() + fake_flash_write_count();
}

void pbl_task_wdt_feed_self(void) {
  uint32_t ops = prv_flash_ops();
  s_max_flash_ops_between_feeds = PBL_MAX(s_max_flash_ops_between_feeds, ops - s_flash_ops_at_feed);
  s_flash_ops_at_feed = ops;
}

// ------------------------------------------------------------------------------------
// Comm session fake support
void data_logging_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                        size_t length);

static struct pbl_pp_session *s_session;

static DataLoggingSendDataMessage s_prev_send_data_hdr;
static uint8_t s_prev_send_data[PBL_PP_MAX_OUTBOUND_PAYLOAD];
static uint32_t s_prev_send_data_bytes;

static uint8_t s_last_msg[64];
static unsigned int s_last_msg_len;

static void prv_transport_sent_data_cb(uint16_t endpoint_id, const uint8_t *data,
                                       unsigned int data_length) {
  PBL_LOG_INFO("Received %d bytes of data from watch", data_length);
  s_last_msg_len = data_length;
  memcpy(s_last_msg, data, PBL_MIN(data_length, sizeof(s_last_msg)));
  if (data_length >= sizeof(s_prev_send_data_hdr)) {
    memcpy(&s_prev_send_data_hdr, data, sizeof(s_prev_send_data_hdr));
    data_length -= sizeof(s_prev_send_data_hdr);
    data += sizeof(s_prev_send_data_hdr);
    if (data_length > 0) {
      s_prev_send_data_bytes = data_length;
      memcpy(s_prev_send_data, data, data_length);
    } else {
      s_prev_send_data_bytes = 0;
    }
  }
}

// ----------------------------------------------------------------------------------------
// Setup
static void prv_init_fake_flash(void) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");

  struct pbl_fs_statvfs stat;
  pbl_test_assert_eq(pbl_fs_statvfs("/", &stat), 0);
  PBL_LOG_INFO("\nFile system size: %d, avail: %d", (int)(stat.f_blocks * stat.f_frsize),
               (int)(stat.f_bfree * stat.f_frsize));
}

// ----------------------------------------------------------------------------------------
// fill a buffer, return it's CRC32
static uint32_t prv_get_random_buffer(uint8_t **buf, unsigned int size) {
  uint8_t *temp = calloc(size, sizeof(uint8_t));

  for (unsigned int i = 0; i < size; i++) {
    temp[i] = (uint8_t)(rand() % 10);
  }

  *buf = temp;
  return pbl_crc32_legacy(temp, size);
}

// ----------------------------------------------------------------------------------------
static void prv_data_log_chain(DataLoggingSessionRef logging_session, uint8_t *buf, int item_size,
                               int num_items) {
  int num_bytes = item_size * num_items;
  while (num_bytes > 0) {
    unsigned int chunk_size;
    if (item_size > DLS_SESSION_MAX_BUFFERED_ITEM_SIZE) {
      // Must be unbuffered
      chunk_size = item_size;
    } else {
      chunk_size = PBL_MIN(num_bytes, DLS_SESSION_MAX_BUFFERED_ITEM_SIZE);
      chunk_size -= (chunk_size % item_size);
    }
    PBL_ASSERTN(chunk_size <= num_bytes);
    data_logging_log(logging_session, buf, chunk_size / item_size);
    fake_sys_work_callbacks_invoke_pending();
    // SysWorkq feeds its watchdog after every background work queue callback
    pbl_task_wdt_feed_self();
    buf += chunk_size;
    num_bytes -= chunk_size;
  }
}

// ----------------------------------------------------------------------------------------
static void prv_check_session_data(DataLoggingSessionRef logging_session, uint32_t crc,
                                   unsigned int num_bytes) {
  uint8_t buffer[PBL_MAX(num_bytes, 1U)];
  uint32_t read_bytes = dls_test_read(logging_session, buffer, num_bytes);
  pbl_test_assert(read_bytes == num_bytes);

  uint32_t session_crc = pbl_crc32_legacy(buffer, num_bytes);
  pbl_test_assert(crc == session_crc);

  dls_test_consume(logging_session, num_bytes);
  pbl_test_assert(dls_test_get_num_bytes(logging_session) == 0);
}

// ----------------------------------------------------------------------------------------
// log some random data, return its crc32
static uint32_t prv_log_random_data(DataLoggingSessionRef logging_session, int item_size,
                                    int num_items) {
  PBL_LOG_INFO("Logging %d bytes", item_size * num_items);
  uint8_t *random_buf;
  uint32_t random_crc = prv_get_random_buffer(&random_buf, item_size * num_items);

  prv_data_log_chain(logging_session, random_buf, item_size, num_items);

  free(random_buf);
  return (random_crc);
}

// ----------------------------------------------------------------------------------------
static void prv_log_consume_random(DataLoggingSessionRef logging_session, int item_size,
                                   int num_items) {
  uint32_t random_crc = prv_log_random_data(logging_session, item_size, num_items);
  prv_check_session_data(logging_session, random_crc, item_size * num_items);
}

// ----------------------------------------------------------------------------------------
PBL_TEST_SETUP(data_logging) {
  prv_init_fake_flash();
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  dls_clear();
  dls_init();
  fake_sys_work_callbacks_invoke_pending();

  // Create the system comm session
  // struct fake_transport *transport = (struct fake_transport *) ~0;
  // s_session = comm_session_open(transport, &s_transport_imp,
  //                                         PBL_PP_DESTINATION_SYSTEM);
  fake_comm_session_init();
  struct fake_transport *transport =
      fake_transport_create(PBL_PP_DESTINATION_SYSTEM, prv_transport_sent_data_cb);
  s_session = fake_transport_set_connected(transport, true /* connected */);
}

// ----------------------------------------------------------------------------------------
PBL_TEST_TEARDOWN(data_logging) {
  fake_wallclock_work_cleanup();
  fake_comm_session_cleanup();
}

// ----------------------------------------------------------------------------------------
PBL_TEST(data_logging, log_consume) {
  DataLoggingSessionRef logging_sessions[10];
  const int item_size = 1;

  // Create sessions
  for (int i = 0; i < 10; i++) {
    logging_sessions[i] = data_logging_create(i, DATA_LOGGING_UINT, item_size, false);
    pbl_test_assert(logging_sessions[i]);
    fake_sys_work_callbacks_invoke_pending();
  }

  // Log Consume
  for (int i = 0; i < 10; i++) {
    prv_log_consume_random(logging_sessions[i], item_size, rand() % 12345);
  }
}

// ----------------------------------------------------------------------------------------
PBL_TEST(data_logging, log_consume_non_buffered) {
  DataLoggingSessionRef logging_sessions[10];
  Uuid system_uuid = UUID_SYSTEM;

  // Test that we can log items > DLS_SESSION_MAX_BUFFERED_ITEM_SIZE when non-buffered
  const int item_size = 2 * DLS_SESSION_MAX_BUFFERED_ITEM_SIZE;

  // Create sessions
  for (int i = 0; i < 10; i++) {
    logging_sessions[i] = (DataLoggingSessionRef)dls_create(
        i, DATA_LOGGING_BYTE_ARRAY, item_size, false /*buffered*/, false /*resume*/, &system_uuid);
    pbl_test_assert(logging_sessions[i]);
  }

  // Log Consume
  for (int i = 0; i < 10; i++) {
    prv_log_consume_random(logging_sessions[i], item_size, rand() % 16);
  }
}

// ----------------------------------------------------------------------------------------
PBL_TEST(data_logging, log_consume_large_items) {
  DataLoggingSessionRef logging_sessions[10];
  int item_size[10];

  // Create sessions
  for (int i = 0; i < 10; i++) {
    item_size[i] = 50 + (rand() % 250);
    logging_sessions[i] = data_logging_create(i, DATA_LOGGING_BYTE_ARRAY, item_size[i], false);
    pbl_test_assert(logging_sessions[i]);
    fake_sys_work_callbacks_invoke_pending();
  }

  // Log Consume
  for (int i = 0; i < 10; i++) {
    prv_log_consume_random(logging_sessions[i], item_size[i], rand() % 123);
  }
}

// ----------------------------------------------------------------------------------------
// Test writing and consuming so much that we are forced to reallocate the file partway
// through
PBL_TEST(data_logging, log_realloc) {
  DataLoggingSessionRef logging_sessions[5];
  const int item_size = 1;

  // Create sessions
  for (int i = 0; i < 5; i++) {
    logging_sessions[i] = data_logging_create(i, DATA_LOGGING_UINT, item_size, false);
    pbl_test_assert(logging_sessions[i]);
    fake_sys_work_callbacks_invoke_pending();
  }

  // Log Consume
  for (int i = 0; i < 5; i++) {
    // Each write is 1/8 to 1/4 of the initial file size.
    int num_bytes = DLS_FILE_INIT_SIZE_BYTES / 8 + (rand() % DLS_FILE_INIT_SIZE_BYTES / 8);

    // By doing 16 loops, we are sure to cycle through the allocated file size at least twice.
    for (int j = 0; j < 16; j++) {
      prv_log_consume_random(logging_sessions[i], item_size, num_bytes);
    }
  }
}

// ----------------------------------------------------------------------------------------
// Grow a session with a lot of unread data, so that each reallocation copies it all over
PBL_TEST(data_logging, log_realloc_large_unread) {
  const int item_size = 1;
  const int num_bytes = PBL_KIB(300);

  DataLoggingSessionRef logging_session =
      data_logging_create(0, DATA_LOGGING_UINT, item_size, false);
  pbl_test_assert(logging_session);
  fake_sys_work_callbacks_invoke_pending();

  s_flash_ops_at_feed = prv_flash_ops();
  s_max_flash_ops_between_feeds = 0;
  uint32_t crc = prv_log_random_data(logging_session, item_size, num_bytes);
  // Each reallocation copies the whole session, so it must keep the watchdog fed
  pbl_test_assert(s_max_flash_ops_between_feeds < 8192);
  prv_check_session_data(logging_session, crc, num_bytes);
}

// ----------------------------------------------------------------------------------------
// Overflow a session whose item size doesn't divide the chunk size, so that old data gets lopped
// off, and check the remaining data still starts on an item boundary.
static void prv_lop_off_test(int items_per_write) {
  const int item_size = 279;
  const int num_items = 2 * DLS_TOTAL_STORAGE_BYTES / item_size / items_per_write * items_per_write;

  const Uuid system_uuid = UUID_SYSTEM;
  DataLoggingSession *session = dls_create(0, DATA_LOGGING_BYTE_ARRAY, item_size,
                                           false /*buffered*/, false /*resume*/, &system_uuid);
  pbl_test_assert(session);
  fake_sys_work_callbacks_invoke_pending();

  // Each item starts with its index
  uint8_t items[items_per_write * item_size];
  for (int i = 0; i < num_items; i += items_per_write) {
    for (int j = 0; j < items_per_write; j++) {
      const uint32_t index = i + j;
      memset(&items[j * item_size], 0xa5, item_size);
      memcpy(&items[j * item_size], &index, sizeof(index));
    }
    pbl_test_assert_eq(dls_log(session, items, items_per_write), DATA_LOGGING_SUCCESS);
    fake_sys_work_callbacks_invoke_pending();
    pbl_task_wdt_feed_self();
  }

  const int num_bytes = dls_test_get_num_bytes(session);
  pbl_test_assert(num_bytes < num_items * item_size);
  pbl_test_assert_eq(num_bytes % item_size, 0);

  // The remaining items are the newest ones, in order
  uint32_t expected = num_items - num_bytes / item_size;
  const int buf_size = DLS_ENDPOINT_MAX_PAYLOAD - (DLS_ENDPOINT_MAX_PAYLOAD % item_size);
  uint8_t buf[buf_size];
  while (dls_test_get_num_bytes(session) > 0) {
    const int read_bytes = dls_test_read(session, buf, buf_size);
    pbl_test_assert(read_bytes > 0);
    pbl_test_assert_eq(read_bytes % item_size, 0);
    for (int offset = 0; offset < read_bytes; offset += item_size) {
      uint32_t index;
      memcpy(&index, &buf[offset], sizeof(index));
      pbl_test_assert_eq(index, expected);
      expected++;
    }
    dls_test_consume(session, read_bytes);
  }
  pbl_test_assert_eq(expected, num_items);
}

PBL_TEST(data_logging, lop_off_item_aligned) {
  prv_lop_off_test(1);
}

// Items written together share chunks, so item boundaries can fall inside a chunk
PBL_TEST(data_logging, lop_off_item_aligned_multi_item_writes) {
  prv_lop_off_test(2);
}

// ----------------------------------------------------------------------------------------
// Filling up the file system. We should be limited to creating DLS_MAX_DATA_BYTES worth
// of storage
PBL_TEST(data_logging, fill_quota) {
  const int item_size = 1;
  const int num_sessions = 5;
  DataLoggingSessionRef logging_sessions[DLS_MAX_NUM_SESSIONS];

  // Create sessions
  for (int i = 0; i < num_sessions; i++) {
    logging_sessions[i] = data_logging_create(i, DATA_LOGGING_UINT, item_size, false);
    pbl_test_assert(logging_sessions[i]);
    fake_sys_work_callbacks_invoke_pending();
  }

  // This should fill up the file system
  int bytes_per_session = 2 * DLS_TOTAL_STORAGE_BYTES / num_sessions;
  for (int i = 0; i < num_sessions; i++) {
    prv_log_random_data(logging_sessions[i], item_size, bytes_per_session);
  }

  // Check the total capacity, it should be no more than DLS_TOTAL_STORAGE_BYTES, but close
  // to DLS_MAX_DATA_BYTES
  int total_bytes = 0;
  for (int i = 0; i < num_sessions; i++) {
    uint32_t size = dls_test_get_num_bytes(logging_sessions[i]);
    PBL_LOG_INFO("Size of session %d: %d", i, size);
    total_bytes += size;
  }

  PBL_LOG_INFO("total bytes: %d", total_bytes);
  pbl_test_assert(total_bytes < DLS_TOTAL_STORAGE_BYTES);

  // We should still be able to create more sessions up to the max
  for (int i = num_sessions; i < DLS_MAX_NUM_SESSIONS; i++) {
    logging_sessions[i] = data_logging_create(i, DATA_LOGGING_UINT, item_size, false);
    pbl_test_assert(logging_sessions[i]);
    fake_sys_work_callbacks_invoke_pending();
    prv_log_random_data(logging_sessions[i], item_size, DLS_FILE_INIT_SIZE_BYTES);
  }

  // Check the total capacity, it should still be no more than DLS_TOTAL_STORAGE_BYTES.
  total_bytes = 0;
  for (int i = 0; i < num_sessions; i++) {
    uint32_t size = dls_test_get_num_bytes(logging_sessions[i]);
    PBL_LOG_INFO("Size of session %d: %d", i, size);
    total_bytes += size;
  }

  PBL_LOG_INFO("total bytes: %d", total_bytes);
  pbl_test_assert(total_bytes < DLS_TOTAL_STORAGE_BYTES);
}

// ----------------------------------------------------------------------------------------
// Test logging a LOT of data.
PBL_TEST(data_logging, large_session) {
  const int item_size = DLS_ENDPOINT_MAX_PAYLOAD;
  DataLoggingSessionRef logging_session;
  Uuid system_uuid = UUID_SYSTEM;

  logging_session = (DataLoggingSessionRef)dls_create(
      0, DATA_LOGGING_BYTE_ARRAY, item_size, false /*buffered*/, false /*resume*/, &system_uuid);
  pbl_test_assert(logging_session);
  fake_sys_work_callbacks_invoke_pending();

  // We should be able to create a really large session.
  int num_bytes = DLS_MAX_DATA_BYTES / 2;
  int num_items = num_bytes / item_size;
  pbl_test_assert(num_bytes > 0);
  prv_log_consume_random(logging_session, item_size, num_items);
}

// ----------------------------------------------------------------------------------------
PBL_TEST(data_logging, interleave) {
  DataLoggingSessionRef logging_sessions[10];
  uint32_t crcs[10];
  uint8_t *buf[10];
  uint32_t buf_size[10];
  uint32_t bytes_left[10];
  const int item_size = 1;

  for (int i = 0; i < 10; i++) {
    logging_sessions[i] = data_logging_create(i, DATA_LOGGING_UINT, item_size, false);
    pbl_test_assert(logging_sessions[i]);
    fake_sys_work_callbacks_invoke_pending();

    buf_size[i] = bytes_left[i] = rand() % (50 * 300);
    crcs[i] = prv_get_random_buffer(&(buf[i]), buf_size[i]);
  }

  bool did_some = true;
  while (did_some) {
    did_some = false;
    for (int i = 0; i < 10; i++) {
      unsigned int nb = rand() % 300;
      nb = PBL_MIN(nb, bytes_left[i]);
      if (!nb) {
        continue;
      }
      did_some = true;
      prv_data_log_chain(logging_sessions[i], buf[i], item_size, nb);
      bytes_left[i] -= nb;
      buf[i] += nb;
    }
  }

  for (int i = 0; i < 10; i++) {
    prv_check_session_data(logging_sessions[i], crcs[i], buf_size[i]);
  }
}

// ----------------------------------------------------------------------------------------
static void prv_do_recovery_test(int num_sessions) {
  unsigned int num_bytes[num_sessions];
  uint32_t crcs[num_sessions];
  const int item_size = 1;

  // Log some random data
  for (int i = 0; i < num_sessions; i++) {
    DataLoggingSessionRef logging_session =
        data_logging_create(i, DATA_LOGGING_UINT, item_size, false);
    pbl_test_assert(logging_session);
    num_bytes[i] = rand() % 12345;
    crcs[i] = prv_log_random_data(logging_session, item_size, num_bytes[i]);
  }

  // Clear the logging sessions from RAM
  dls_list_remove_all();
  DataLoggingSessionRef logging_session = dls_list_get_next(nullptr);
  pbl_test_assert(logging_session == nullptr);

  // dls_init() starts the same timer again
  fake_wallclock_work_cleanup();

  // Rebuild the list from flash
  dls_init();
  fake_sys_work_callbacks_invoke_pending();

  // Check the sessions
  for (int i = 0; i < num_sessions; i++) {
    logging_session = dls_list_get_next(logging_session);
    pbl_test_assert(logging_session != nullptr);

    uint32_t tag = dls_test_get_tag(logging_session);
    prv_check_session_data(logging_session, crcs[tag], num_bytes[tag]);
  }
  logging_session = dls_list_get_next(logging_session);
  pbl_test_assert(logging_session == nullptr);
}

PBL_TEST(data_logging, recover_one) {
  prv_do_recovery_test(1);
}

PBL_TEST(data_logging, recover_five) {
  prv_do_recovery_test(5);
}

// ----------------------------------------------------------------------------------------
//! Read a session's whole file. The caller frees the buffer.
static uint8_t *prv_read_session_file(const DataLoggingSession *session, size_t *size) {
  char name[32];
  concat_str_int(DLS_FILE_DIR DLS_FILE_NAME_PREFIX, session->comm.session_id, name, sizeof(name));
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, name, PBL_FS_O_READ), 0);
  *size = pbl_fs_size(&file);
  uint8_t *buf = malloc(*size);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, *size), *size);
  pbl_fs_close(&file);
  return buf;
}

//! Create a session at @p created, log data into it and recover it from flash.
static DataLoggingSession *prv_recover_session_created_at(time_t created, uint32_t *crc,
                                                          unsigned int num_bytes) {
  fake_rtc_init(0, created);
  DataLoggingSessionRef logging_session = data_logging_create(7, DATA_LOGGING_UINT, 1, false);
  pbl_test_assert(logging_session);
  *crc = prv_log_random_data(logging_session, 1, num_bytes);

  dls_list_remove_all();
  // dls_init() starts the same timer again
  fake_wallclock_work_cleanup();
  dls_init();
  fake_sys_work_callbacks_invoke_pending();
  DataLoggingSession *session = dls_list_get_next(nullptr);
  pbl_test_assert(session);
  pbl_test_assert(dls_list_get_next(session) == nullptr);
  return session;
}

PBL_TEST(data_logging, header_32_bit) {
  // Past 2038, where a signed 32-bit read would go wrong, but still in earlier firmware's header
  const unsigned int num_bytes = 4321;
  uint32_t crc;
  DataLoggingSession *session = prv_recover_session_created_at(3000000000LL, &crc, num_bytes);
  pbl_test_assert(session->session_created_timestamp == 3000000000LL);

  // Written with the header earlier firmware reads
  size_t size;
  uint8_t *buf = prv_read_session_file(session, &size);
  pbl_test_assert_eq(buf[0], 0x20);
  uint32_t timestamp;
  memcpy(&timestamp, &buf[2], sizeof(timestamp));
  pbl_test_assert_eq(timestamp, 3000000000U);
  pbl_test_assert_eq(session->storage.read_offset, 29);

  // Recovering it again leaves the file alone
  dls_list_remove_all();
  fake_wallclock_work_cleanup();
  dls_init();
  fake_sys_work_callbacks_invoke_pending();
  session = dls_list_get_next(nullptr);
  pbl_test_assert(session);
  size_t size_after;
  uint8_t *buf_after = prv_read_session_file(session, &size_after);
  pbl_test_assert_eq(size_after, size);
  pbl_test_assert(memcmp(buf, buf_after, size) == 0);
  free(buf);
  free(buf_after);

  prv_check_session_data(session, crc, num_bytes);
}

PBL_TEST(data_logging, header_64_bit) {
  const time_t created = 5000000000LL;
  const unsigned int num_bytes = 4321;
  uint32_t crc;
  DataLoggingSession *session = prv_recover_session_created_at(created, &crc, num_bytes);
  pbl_test_assert(session->session_created_timestamp == created);

  size_t size;
  uint8_t *buf = prv_read_session_file(session, &size);
  pbl_test_assert_eq(buf[0], 0x21);
  int64_t timestamp;
  memcpy(&timestamp, &buf[2], sizeof(timestamp));
  pbl_test_assert(timestamp == created);
  pbl_test_assert_eq(session->storage.read_offset, 33);
  free(buf);

  prv_check_session_data(session, crc, num_bytes);
}

PBL_TEST(data_logging, compact_64_bit_header) {
  const time_t created = 5000000000LL;
  const unsigned int consumed_bytes = DLS_MAX_DATA_BYTES / 2;
  const unsigned int num_bytes = 4321;
  fake_rtc_init(0, created);
  DataLoggingSessionRef old_session = data_logging_create(1, DATA_LOGGING_UINT, 1, false);
  pbl_test_assert(old_session);
  fake_sys_work_callbacks_invoke_pending();
  prv_log_random_data(old_session, 1, consumed_bytes);
  const uint32_t crc = prv_log_random_data(old_session, 1, num_bytes);
  dls_test_consume(old_session, consumed_bytes);
  DataLoggingSession *session = (DataLoggingSession *)old_session;
  pbl_test_assert(session->storage.read_offset > 33);
  size_t size_before;
  free(prv_read_session_file(session, &size_before));

  // Another session filling the storage compacts this one
  DataLoggingSessionRef new_session = data_logging_create(2, DATA_LOGGING_UINT, 1, false);
  pbl_test_assert(new_session);
  fake_sys_work_callbacks_invoke_pending();
  prv_log_random_data(new_session, 1, DLS_MAX_DATA_BYTES / 2);

  size_t size;
  uint8_t *buf = prv_read_session_file(session, &size);
  pbl_test_assert(size < size_before);
  pbl_test_assert_eq(buf[0], 0x21);
  int64_t timestamp;
  memcpy(&timestamp, &buf[2], sizeof(timestamp));
  pbl_test_assert(timestamp == created);
  pbl_test_assert_eq(session->storage.read_offset, 33);
  free(buf);
  prv_check_session_data(session, crc, num_bytes);
}

// ----------------------------------------------------------------------------------------
//! Try passing garbage pointers to sessions to data logging functions.
PBL_TEST(data_logging, invalid_session_garbage) {
  uint32_t data[] = {1, 2, 3};

  // Make sure logging to bogus sessions does the right thing.
  pbl_test_assert_eq(data_logging_log(0, data, PBL_ARRAY_SIZE(data)), DATA_LOGGING_INVALID_PARAMS);
  pbl_test_assert_eq(data_logging_log(&data, data, PBL_ARRAY_SIZE(data)),
                     DATA_LOGGING_INVALID_PARAMS);

  // Make sure closing invalid sessions doesn't crash. It's defined to be a no-op
  data_logging_finish(0);
  data_logging_finish(&data);
}

// ----------------------------------------------------------------------------------------
//! Try using sessions after we've closed them.
PBL_TEST(data_logging, invalid_session_use_after_close) {
  uint32_t data[] = {1, 2, 3};

  DataLoggingSessionRef session = data_logging_create(0x1234, DATA_LOGGING_UINT, 4, false);
  pbl_test_assert(session);
  fake_sys_work_callbacks_invoke_pending();

  data_logging_finish(session);
  fake_sys_work_callbacks_invoke_pending();

  // Log to the session after it's closed.
  pbl_test_assert_eq(data_logging_log(session, data, PBL_ARRAY_SIZE(data)),
                     DATA_LOGGING_INVALID_PARAMS);

  // Finish the session again without a crash.
  data_logging_finish(0);
}

// ----------------------------------------------------------------------------------------
//! Try passing invalid params to data_logging_log
PBL_TEST(data_logging, invalid_params) {
  uint32_t data[] = {1, 2, 3};

  DataLoggingSessionRef session = data_logging_create(0x1234, DATA_LOGGING_UINT, 4, false);
  pbl_test_assert(session);
  fake_sys_work_callbacks_invoke_pending();

  // Log to the session after it's closed.
  pbl_test_assert_eq(data_logging_log(session, nullptr, 4), DATA_LOGGING_INVALID_PARAMS);
  pbl_test_assert_eq(data_logging_log(nullptr, data, PBL_ARRAY_SIZE(data)),
                     DATA_LOGGING_INVALID_PARAMS);

  // Finish the session without a crash
  data_logging_finish(0);
}

// ----------------------------------------------------------------------------------------
// Test emptying the session using dls_private_send_session
static void prv_endpoint_test(bool buffered, const int item_size, const int num_items) {
  DataLoggingSessionRef logging_session;

  // Create session
  Uuid system_uuid = UUID_SYSTEM;
  const PebbleProcessMd *md = sys_process_manager_get_current_process_md();
  const Uuid *uuid;
  if (buffered) {
    uuid = &md->uuid;
  } else {
    uuid = &system_uuid;
  }
  logging_session = (DataLoggingSessionRef)dls_create(0, DATA_LOGGING_BYTE_ARRAY, item_size,
                                                      buffered, false /*resume*/, uuid);
  pbl_test_assert(logging_session);
  fake_sys_work_callbacks_invoke_pending();

  // This sends the open session request out the transport
  fake_comm_session_process_send_next();

  // Generate the received ack from the phone endpoint
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  uint8_t ack_data[] = {
    ~DLS_ENDPOINT_CMD_MASK | DataLoggingEndpointCmdAck, dls_test_get_session_id(logging_session)
  };
  data_logging_protocol_msg_callback(session, ack_data, 2);
  fake_sys_work_callbacks_invoke_pending();

  // Log the data
  uint32_t random_crc = prv_log_random_data(logging_session, item_size, num_items);

  // Finish up the session so that all data gets sent out the endpoint
  data_logging_finish(logging_session);

  // ---------------------------------------------------------------------------
  // Consume it using the method used by the data logging endpoint
  const int buf_size = num_items * item_size;
  uint8_t *rcv_buffer = calloc(num_items, item_size);
  PBL_ASSERTN(rcv_buffer);

  uint32_t rcv_bytes = 0;
  s_prev_send_data_bytes = 0;
  dls_private_send_session(logging_session, true /*empty*/);
  const int items_per_send =
      (PBL_PP_MAX_OUTBOUND_PAYLOAD - sizeof(DataLoggingSendDataMessage)) / item_size;
  const int num_sends = num_items / items_per_send;
  for (int i = 0; i < num_sends + 5; i++) {
    // This sends a chunk out and it should show up in our prv_transport_sent_data_cb callback
    fake_comm_session_process_send_next();
    pbl_test_assert(s_prev_send_data_bytes <= buf_size - rcv_bytes);
    memcpy(rcv_buffer + rcv_bytes, s_prev_send_data, s_prev_send_data_bytes);
    rcv_bytes += s_prev_send_data_bytes;
    s_prev_send_data_bytes = 0;

    // Provide acknowledgement from phone, this should trigger another dls_private_send_session
    data_logging_protocol_msg_callback(session, ack_data, 2);
    fake_sys_work_callbacks_invoke_pending();
  }

  // Verify the received data
  uint32_t session_crc = pbl_crc32_legacy(rcv_buffer, rcv_bytes);
  pbl_test_assert(random_crc == session_crc);

  // Free buffer
  free(rcv_buffer);
}

// ----------------------------------------------------------------------------------------
// Test using the endpoint to empty the session
PBL_TEST(data_logging, send_session_1) {
  prv_endpoint_test(true /*buffered*/, 1, 1000);
}

// ----------------------------------------------------------------------------------------
// Test using the endpoint to empty a session using large item sizes
PBL_TEST(data_logging, send_session_large) {
  prv_endpoint_test(false /*buffered*/, DLS_ENDPOINT_MAX_PAYLOAD, 20);
}

// ----------------------------------------------------------------------------------------
// Test using the endpoint to empty a session using medium item sizes
PBL_TEST(data_logging, send_session_medium) {
  prv_endpoint_test(true /*buffered*/, 90, 20);
}

// ----------------------------------------------------------------------------------------
// Test using the endpoint to empty a session using small, odd item sizes.
PBL_TEST(data_logging, send_session_small) {
  prv_endpoint_test(true /*buffered*/, 19, 45);
}

// ----------------------------------------------------------------------------------------
// The session open message carries a 64-bit time to phones with the time64 capability
static void prv_check_open_message(bool phone_has_time64, uint8_t tag) {
  fake_comm_session_set_capabilities(phone_has_time64 ? PBL_PP_CAP_TIME64 : 0);
  Uuid uuid = UUID_SYSTEM;
  DataLoggingSession *session =
      dls_create(tag, DATA_LOGGING_BYTE_ARRAY, 4, false /*buffered*/, false /*resume*/, &uuid);
  pbl_test_assert(session);
  fake_sys_work_callbacks_invoke_pending();
  s_last_msg_len = 0;
  fake_comm_session_process_send_next();

  const int time_offset = 2 + sizeof(Uuid);
  if (phone_has_time64) {
    pbl_test_assert_eq(s_last_msg_len, time_offset + 8 + 4 + 1 + 2);
    pbl_test_assert_eq(s_last_msg[0], DataLoggingEndpointCmdOpen64);
    int64_t t;
    memcpy(&t, s_last_msg + time_offset, sizeof(t));
    pbl_test_assert(t == session->session_created_timestamp);
    pbl_test_assert_eq(s_last_msg[time_offset + 8], tag);
  } else {
    pbl_test_assert_eq(s_last_msg_len, time_offset + 4 + 4 + 1 + 2);
    pbl_test_assert_eq(s_last_msg[0], DataLoggingEndpointCmdOpen);
    uint32_t t;
    memcpy(&t, s_last_msg + time_offset, sizeof(t));
    pbl_test_assert(t == (uint32_t)session->session_created_timestamp);
    pbl_test_assert_eq(s_last_msg[time_offset + 4], tag);
  }
  pbl_test_assert_eq(s_last_msg[1], session->comm.session_id);
  dls_finish(session);
  fake_sys_work_callbacks_invoke_pending();
}

PBL_TEST(data_logging, open_message_time) {
  // 2200-01-01
  pbl_realtime_set(7258118400LL);
  prv_check_open_message(true, 0x41);
  prv_check_open_message(false, 0x42);
}

// ----------------------------------------------------------------------------------------
//! An app exits while its worker, which resumed the session of the app, is inside dls_log()
PBL_TEST(data_logging, owner_exits_with_session_locked) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  DataLoggingSession *session = data_logging_create(0x1234, DATA_LOGGING_UINT, 4, false);
  pbl_test_assert(session);
  fake_sys_work_callbacks_invoke_pending();
  uint8_t *app_buffer = session->data->buffer_storage;
  pbl_test_assert(!session->data->buffer_in_kernel_heap);

  // The worker takes the session lock...
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  pbl_test_assert(dls_lock_session(session));

  // ...and the app goes away
  stub_pebble_tasks_set_current(PebbleTask_Main);
  dls_inactivate_sessions(PebbleTask_App);

  // Nobody else gets in
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  const uint32_t item = 1;
  pbl_test_assert_eq(dls_log(session, &item, 1), DATA_LOGGING_CLOSED);

  // The worker is done: the session ends, and the buffer on the heap of the app is left alone
  s_process_manager_calls = 0;
  dls_unlock_session(session, false);
  pbl_test_assert_eq(dls_get_session_status(session), DataLoggingStatusInactive);
  pbl_test_assert(session->data == nullptr);
  pbl_test_assert_eq(s_process_manager_calls, 0);
  pbl_test_assert_eq(dls_log(session, &item, 1), DATA_LOGGING_CLOSED);

  free(app_buffer);
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
}

//! A session nobody holds ends at once, as before
PBL_TEST(data_logging, owner_exits_with_session_unlocked) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  DataLoggingSession *session = data_logging_create(0x1234, DATA_LOGGING_UINT, 4, false);
  pbl_test_assert(session);
  fake_sys_work_callbacks_invoke_pending();
  uint8_t *app_buffer = session->data->buffer_storage;

  stub_pebble_tasks_set_current(PebbleTask_Main);
  dls_inactivate_sessions(PebbleTask_App);
  pbl_test_assert_eq(dls_get_session_status(session), DataLoggingStatusInactive);
  pbl_test_assert(session->data == nullptr);

  free(app_buffer);
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
}
