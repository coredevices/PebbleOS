/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <limits.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/types.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>

#include <fake_pbl_malloc.h>
#include <fake_put_bytes_storage_mem.h>
#include <fake_rtc.h>
#include <fake_sem.h>
#include <fake_session.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/boot/bootbit.h>
#include <pebble/core/comm_session.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/services/prf_update.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/system/firmware_storage.h>

extern struct pbl_sem *put_bytes_get_semaphore(void);
extern struct pbl_delayed_work *put_bytes_get_timer(void);
extern uint32_t put_bytes_get_index(void);
extern uint8_t prv_put_bytes_get_max_batched_pb_ops(void);

extern const struct pbl_pp_receiver_api g_put_bytes_receiver_impl;

static const struct pbl_pp_endpoint s_put_bytes_endpoint = (const struct pbl_pp_endpoint){
  .receiver = &g_put_bytes_receiver_impl,
  .id = 0xBEEF,
};

// Fakes
//////////////////////////////////////////////////////////

uint32_t s_boot_bits_orred;
bool bootbit_test(enum bootbit bit) {
  return (s_boot_bits_orred & PBL_BIT(bit)) != 0;
}

static bool s_prf_valid;
bool prf_update_validate(uint32_t staged_size) {
  return s_prf_valid && staged_size > 0;
}

static int s_bootbit_error;
int bootbit_set(enum bootbit bit) {
  if (s_bootbit_error) {
    return s_bootbit_error;
  }
  s_boot_bits_orred |= PBL_BIT(bit);
  return 0;
}

static struct put_bytes_report s_last_report;
static uint32_t s_num_reports;

void firmware_update_handle_put_bytes(const struct put_bytes_report *report) {
  s_last_report = *report;
  s_num_reports++;
}

void app_fetch_handle_put_bytes(const struct put_bytes_report *report) {
}

static bool s_firmware_update_is_in_progress;
bool firmware_update_is_in_progress(void) {
  return s_firmware_update_is_in_progress;
}

void pbl_sleep_ms(uint32_t ms) {
}

void app_storage_get_file_name(char *name, size_t buf_length, AppInstallId app_id,
                               PebbleTask task) {
  strcpy(name, "t");
}

typedef enum {
  CmdInit = 0x01,
  CmdPut = 0x02,
  CmdCommit = 0x03,
  CmdAbort = 0x04,
  CmdInstall = 0x05,
  CmdInvalid = 0xff,
} Cmd;

typedef enum {
  ResponseAck = 0x01,
  ResponseNack = 0x02,
} Response;

// Send an INIT message
typedef struct PBL_PACKED {
  Cmd cmd : 8;
  uint32_t total_size;
  PutBytesObjectType type : 8;
  union {
    struct {
      uint8_t index;
      char filename[];
    };
    uint32_t cookie;
  };
} InitRequest;

typedef struct PBL_PACKED {
  Cmd cmd : 8;
  uint32_t cookie;
  uint32_t payload_size;
  uint8_t payload[];
} PutRequest;

typedef struct PBL_PACKED {
  Cmd cmd : 8;
  uint32_t cookie;
} InstallRequest;

typedef struct PBL_PACKED {
  Cmd cmd : 8;
  uint32_t cookie;
} AbortRequest;

typedef struct PBL_PACKED {
  Cmd cmd : 8;
  uint32_t cookie;
  uint32_t crc;
} CommitRequest;

typedef struct PBL_PACKED {
  Response response : 8;
  uint32_t cookie;
} ResponseMsg;

static int s_acks_received;
static int s_nacks_received;
static uint32_t s_last_response_cookie;

static struct pbl_pp_session *s_session;

// Helpers
///////////////////////////////////////////////////////////

#define VALID_OBJECT_SIZE      (4)
#define PUT_BYTES_TIMEOUT_MS   (30000)
#define EXPECTED_CRC           (0x12345678)
#define EXPECTED_COOKIE        (0xabcd1234)
#define EXPECT_INIT_TIMEOUT_MS (1000)

static void (*s_do_before_write)(void);

static void prv_receive_data(struct pbl_pp_session *session, const uint8_t *data, size_t length) {
  struct pbl_pp_receiver *r =
      g_put_bytes_receiver_impl.prepare(session, &s_put_bytes_endpoint, length);
  if (r) {
    if (s_do_before_write) {
      s_do_before_write();
    }
    g_put_bytes_receiver_impl.write(r, data, length);
    g_put_bytes_receiver_impl.finish(r);
  } else {
    PBL_LOG_ERR("No receiver returned!");
  }
}

static void prv_receive_init(uint32_t total_size, PutBytesObjectType object_type) {
  InitRequest init_msg = (InitRequest){
    .cmd = CmdInit,
    .total_size = pbl_cpu_to_be32(total_size),
    .type = object_type,
    .cookie = pbl_cpu_to_be32(1),
  };
  prv_receive_data(s_session, (const uint8_t *)&init_msg, sizeof(init_msg));
}

static void prv_receive_init_cookie(uint32_t total_size, PutBytesObjectType object_type,
                                    uint32_t cookie) {
  InitRequest init_msg = (InitRequest){
    .cmd = CmdInit,
    .total_size = pbl_cpu_to_be32(total_size),
    .type = object_type | (1 << 7),
    .cookie = pbl_cpu_to_be32(cookie),
  };
  prv_receive_data(s_session, (const uint8_t *)&init_msg, sizeof(init_msg));
}

static void prv_receive_init_file(uint32_t total_size, const char *fn, size_t fn_len) {
  uint8_t buffer[sizeof(InitRequest) + fn_len];

  InitRequest *init_msg = (InitRequest *)buffer;
  *init_msg = (InitRequest){
    .cmd = CmdInit,
    .total_size = pbl_cpu_to_be32(total_size),
    .type = ObjectFile,
  };
  memcpy(&init_msg->filename[0], fn, fn_len);
  prv_receive_data(s_session, buffer, sizeof(buffer));
}

static void prv_receive_put(uint32_t cookie, const uint8_t *payload, uint32_t payload_size) {
  uint8_t buffer[sizeof(PutRequest) + payload_size];

  PutRequest *put_msg = (PutRequest *)buffer;
  *put_msg = (PutRequest){
    .cmd = CmdPut,
    .cookie = pbl_cpu_to_be32(cookie),
    .payload_size = pbl_cpu_to_be32(payload_size),
  };
  memcpy(&put_msg->payload[0], payload, payload_size);
  prv_receive_data(s_session, buffer, sizeof(buffer));
}

static void prv_receive_commit(uint32_t cookie, uint32_t crc) {
  CommitRequest commit_msg = (CommitRequest){
    .cmd = CmdCommit,
    .cookie = pbl_cpu_to_be32(cookie),
    .crc = pbl_cpu_to_be32(crc),
  };
  prv_receive_data(s_session, (const uint8_t *)&commit_msg, sizeof(commit_msg));
}

static void prv_receive_abort(uint32_t cookie) {
  AbortRequest abort_msg = (AbortRequest){
    .cmd = CmdAbort,
    .cookie = pbl_cpu_to_be32(cookie),
  };
  prv_receive_data(s_session, (const uint8_t *)&abort_msg, sizeof(abort_msg));
}

static void prv_receive_install(uint32_t cookie) {
  InstallRequest install_msg = (InstallRequest){
    .cmd = CmdInstall,
    .cookie = pbl_cpu_to_be32(cookie),
  };
  prv_receive_data(s_session, (const uint8_t *)&install_msg, sizeof(install_msg));
}

#define assert_ack_count(c)                 \
  {                                         \
    fake_comm_session_process_send_next();  \
    pbl_test_assert_eq(s_acks_received, c); \
  }

#define assert_nack_count(c)                 \
  {                                          \
    fake_comm_session_process_send_next();   \
    pbl_test_assert_eq(s_nacks_received, c); \
  }

#define assert_cleanup_event(object_type_, object_size_)    \
  struct put_bytes_report event = s_last_report;            \
  pbl_test_assert_eq(event.type, PUT_BYTES_REPORT_CLEANUP); \
  pbl_test_assert_eq(event.object_type, object_type_);      \
  pbl_test_assert_eq(event.total_size, object_size_);       \
  pbl_test_assert_eq(event.progress_percent, 0);            \
  pbl_test_assert(event.failed);

static void prv_receive_init_fw_object(void) {
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  fake_comm_session_process_send_next();
  fake_sys_work_callbacks_invoke_pending();
}

static void prv_process_and_reset_test_counters(void) {
  fake_comm_session_process_send_next();
  fake_sys_work_callbacks_invoke_pending();
  s_acks_received = 0;
  s_nacks_received = 0;
}

static void prv_receive_init_and_put_fw_object(void) {
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  fake_comm_session_process_send_next();
  fake_sys_work_callbacks_invoke_pending();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc, 0xdd};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));
  prv_process_and_reset_test_counters();
}

static void prv_receive_init_put_and_commit_fw_object(void) {
  prv_receive_init_and_put_fw_object();
  prv_receive_commit(s_last_response_cookie, EXPECTED_CRC);
  prv_process_and_reset_test_counters();
}

static void prv_receive_init_put_commit_and_install(PutBytesObjectType object_type) {
  prv_receive_init(VALID_OBJECT_SIZE, object_type);
  prv_process_and_reset_test_counters();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc, 0xdd};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));
  prv_process_and_reset_test_counters();

  prv_receive_commit(s_last_response_cookie, EXPECTED_CRC);
  prv_process_and_reset_test_counters();

  prv_receive_install(s_last_response_cookie);
}

// Tests
///////////////////////////////////////////////////////////

static void prv_system_msg_sent_callback(uint16_t endpoint_id, const uint8_t *data,
                                         unsigned int data_length) {
  if (endpoint_id != 0xBEEF) {
    // Not the put bytes endpoint, ignore
    return;
  }

  // We should only be getting ACKs and NACKs back on this endpoint, which are both 5 bytes long
  pbl_test_assert_eq(data_length, 5);

  ResponseMsg *response_msg = (ResponseMsg *)data;
  s_last_response_cookie = pbl_be32_to_cpu(response_msg->cookie);
  if (response_msg->response == ResponseAck) {
    ++s_acks_received;
  } else if (response_msg->response == ResponseNack) {
    ++s_nacks_received;
  }
}

PBL_TEST_SETUP(put_bytes) {
  fake_pb_storage_mem_reset();
  fake_pb_storage_mem_set_crc(EXPECTED_CRC);
  fake_comm_session_init();
  s_num_reports = 0;

  struct fake_transport *transport =
      fake_transport_create(PBL_PP_DESTINATION_SYSTEM, prv_system_msg_sent_callback);
  s_session = fake_transport_set_connected(transport, true /* connected */);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), s_session);

  prv_process_and_reset_test_counters();
  s_last_response_cookie = 0;
  s_boot_bits_orred = 0;
  s_bootbit_error = 0;
  s_prf_valid = true;
  s_do_before_write = nullptr;

  // Common for most tests:
  s_firmware_update_is_in_progress = true;

  fake_spi_flash_init(0, 0x1000000);

  put_bytes_init();
}

PBL_TEST_TEARDOWN(put_bytes) {
  put_bytes_deinit();

  fake_comm_session_cleanup();
  fake_sys_work_callbacks_cleanup();
  s_last_report = (struct put_bytes_report){};

  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Misc

static void prv_release_lock_and_process(void) {
  pbl_sem_give(put_bytes_get_semaphore());
  fake_sys_work_callbacks_invoke_pending();
}

PBL_TEST(put_bytes, lock_contention_upon_prepare_message) {
  // A message received while the PutBytes lock is held waits for it instead of being Nack'ed
  pbl_sem_take(put_bytes_get_semaphore(), PBL_FOREVER);

  prv_receive_init(4, ObjectFirmware);
  assert_nack_count(0);

  prv_release_lock_and_process();
  assert_ack_count(1);
  assert_nack_count(0);
}

static void prv_hold_lock_before_write(void) {
  pbl_sem_take(put_bytes_get_semaphore(), PBL_FOREVER);
}

PBL_TEST(put_bytes, lock_contention_upon_write_message) {
  // A message written while the PutBytes lock is held waits for it instead of being Nack'ed
  s_do_before_write = prv_hold_lock_before_write;

  prv_receive_init(4, ObjectFirmware);
  assert_nack_count(0);

  prv_release_lock_and_process();
  assert_ack_count(1);
  assert_nack_count(0);
}

static void prv_cancel_before_write_second_message(void) {
  put_bytes_cancel();
}

PBL_TEST(put_bytes, cancel_between_prepare_and_finish) {
  // When the put_bytes_cancel() is called while the PutBytes message is written (between "prepare"
  // and "finish"), expect to receive a Nack:

  prv_receive_init(4, ObjectWatchApp);
  assert_ack_count(1);
  assert_nack_count(0);

  s_do_before_write = prv_cancel_before_write_second_message;

  const uint8_t payload[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(s_last_response_cookie, payload, sizeof(payload));

  assert_nack_count(1);
}

PBL_TEST(put_bytes, invalid_command_opcode) {
  uint8_t invalid_cmd[] = {CmdInvalid};
  prv_receive_data(s_session, (const uint8_t *)invalid_cmd, sizeof(invalid_cmd));

  // Messages with invalid command opcodes are NACK'd:
  assert_ack_count(0);
  assert_nack_count(1);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Init Message

PBL_TEST(put_bytes, init_firmware) {
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);

  // All good!
  assert_ack_count(1);
  assert_nack_count(0);

  // Expect "Start" event:
  struct put_bytes_report event = s_last_report;
  pbl_test_assert_eq(event.type, PUT_BYTES_REPORT_START);
  pbl_test_assert_eq(event.object_type, ObjectFirmware);
  pbl_test_assert_eq(event.total_size, VALID_OBJECT_SIZE);
  pbl_test_assert_eq(event.progress_percent, 0);
  pbl_test_assert(!event.failed);
}

PBL_TEST(put_bytes, init_while_already_busy) {
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_too_large) {
  prv_receive_init(UINT_MAX, ObjectFirmware);

  // Fail due to massive total_size in our init message
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_msg_incomplete) {
  const uint8_t incomplete_init_msg = CmdInit;
  prv_receive_data(s_session, (const uint8_t *)&incomplete_init_msg, sizeof(incomplete_init_msg));
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_invalid_object_type) {
  PutBytesObjectType invalid_object_type = 0xff;
  prv_receive_init(VALID_OBJECT_SIZE, invalid_object_type);

  // Fail due to massive total_size in our init message
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_firmware_object_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_recovery_object_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  prv_receive_init(VALID_OBJECT_SIZE, ObjectRecovery);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_sys_resources_object_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  prv_receive_init(VALID_OBJECT_SIZE, ObjectSysResources);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, init_app_resources_okay_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  prv_receive_init_cookie(VALID_OBJECT_SIZE, ObjectAppResources, EXPECTED_COOKIE);
  assert_ack_count(1);
  assert_nack_count(0);

  pbl_test_assert_eq(EXPECTED_COOKIE, put_bytes_get_index());
}

PBL_TEST(put_bytes, init_watch_app_okay_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  prv_receive_init_cookie(VALID_OBJECT_SIZE, ObjectWatchApp, EXPECTED_COOKIE);
  assert_ack_count(1);
  assert_nack_count(0);

  pbl_test_assert_eq(EXPECTED_COOKIE, put_bytes_get_index());
}

PBL_TEST(put_bytes, init_file_okay_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  const char fn[] = "test.txt";
  prv_receive_init_file(VALID_OBJECT_SIZE, fn, strlen(fn) + 1);
  assert_ack_count(1);
  assert_nack_count(0);
}

PBL_TEST(put_bytes, init_worker_okay_while_not_in_fw_update_mode) {
  s_firmware_update_is_in_progress = false;
  prv_receive_init_cookie(VALID_OBJECT_SIZE, ObjectWatchWorker, EXPECTED_COOKIE);
  assert_ack_count(1);
  assert_nack_count(0);

  pbl_test_assert_eq(EXPECTED_COOKIE, put_bytes_get_index());
}

PBL_TEST(put_bytes, init_nack_upon_oom) {
  fake_malloc_set_largest_free_block(1024); // PutBytes allocates ~2K
  prv_receive_init(1024 * 1024, ObjectFirmware);

  fake_malloc_set_largest_free_block(~0);
  assert_ack_count(0);
  assert_nack_count(1);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Put Message

PBL_TEST(put_bytes, put_message_too_short) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  const uint8_t incomplete_put_msg = CmdPut;
  prv_receive_data(s_session, (const uint8_t *)&incomplete_put_msg, sizeof(incomplete_put_msg));
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, put_message_length_field_too_long) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  const size_t payload_size = 2;
  const uint8_t chunk[] = {0xaa, 0xbb};
  uint8_t buffer[sizeof(PutRequest) + payload_size];

  PutRequest *put_msg = (PutRequest *)buffer;
  *put_msg = (PutRequest){
    .cmd = CmdPut,
    .cookie = pbl_cpu_to_be32(s_last_response_cookie),
    .payload_size = pbl_cpu_to_be32(payload_size) + 1 /* one off! */,
  };
  memcpy(&put_msg->payload[0], chunk, payload_size);
  prv_receive_data(s_session, buffer, sizeof(buffer));

  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, invalid_session_cookie) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(~s_last_response_cookie, chunk, sizeof(chunk));

  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, not_in_fw_update_mode) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  s_firmware_update_is_in_progress = false;

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));

  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, previous_chunk_not_acked_yet) {
  uint8_t max_put_ops = prv_put_bytes_get_max_batched_pb_ops();
  prv_receive_init(VALID_OBJECT_SIZE * max_put_ops, ObjectFirmware);
  prv_process_and_reset_test_counters();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  uint8_t max_pb_ops = prv_put_bytes_get_max_batched_pb_ops();
  for (int i = 0; i <= max_pb_ops; i++) {
    prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));
  }

  assert_ack_count(max_pb_ops);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, chunk_too_large) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  size_t chunk_size = 1024 * 1024;
  uint8_t *chunk = pbl_malloc(chunk_size);
  prv_receive_put(s_last_response_cookie, chunk, chunk_size);
  pbl_free(chunk);

  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, app_cancelled_before_chunk_got_processed) {
  prv_receive_init_cookie(VALID_OBJECT_SIZE, ObjectWatchApp, EXPECTED_COOKIE);
  prv_process_and_reset_test_counters();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));

  put_bytes_cancel();

  assert_cleanup_event(ObjectWatchApp, VALID_OBJECT_SIZE);

  if (prv_put_bytes_get_max_batched_pb_ops() > 1) {
    // With pre-acking, the put will have already been ack'ed and then a Nack will follow
    assert_ack_count(1);
  } else {
    assert_ack_count(0);
  }
  assert_nack_count(1);
}

PBL_TEST(put_bytes, chunk_written_to_storage_and_progress_event_put) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));

  assert_ack_count(1);
  assert_nack_count(0);

  fake_pb_storage_mem_assert_contents_written(chunk, sizeof(chunk));

  struct put_bytes_report event = s_last_report;
  pbl_test_assert_eq(event.type, PUT_BYTES_REPORT_PROGRESS);
  pbl_test_assert_eq(event.object_type, ObjectFirmware);
  pbl_test_assert_eq(event.bytes_transferred, sizeof(chunk));
  pbl_test_assert_eq(event.progress_percent, 100 * sizeof(chunk) / VALID_OBJECT_SIZE);
  pbl_test_assert(!event.failed);
}

PBL_TEST(put_bytes, chunk_write_error) {
  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  fake_pb_storage_mem_set_write_error(-EIO);

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));
  fake_sys_work_callbacks_invoke_pending();

  if (prv_put_bytes_get_max_batched_pb_ops() > 1) {
    // With pre-acking, the put will have already been ack'ed and then a Nack will follow
    assert_ack_count(1);
  } else {
    assert_ack_count(0);
  }
  assert_nack_count(1);
}

static uint32_t s_next_value_to_write;
static void prv_cb_before_write(void) {
  prv_receive_put(s_last_response_cookie, (uint8_t *)&s_next_value_to_write, VALID_OBJECT_SIZE);
}

PBL_TEST(put_bytes, receive_batched_messages) {
  uint8_t max_batched_ops = prv_put_bytes_get_max_batched_pb_ops();
  int num_ops = 500;

  if (max_batched_ops < 2) { // This race condition is not possible if we aren't pre-Acking
    return;
  }

  prv_receive_init(VALID_OBJECT_SIZE * num_ops, ObjectFirmware);
  fake_comm_session_process_send_next();
  fake_sys_work_callbacks_invoke_pending();

  uint8_t buffer[num_ops * VALID_OBJECT_SIZE];
  for (size_t i = 0; i < sizeof(buffer); i += VALID_OBJECT_SIZE) {
    uint32_t towrite = i;
    memcpy(&buffer[i], &towrite, sizeof(towrite));
  }

  // Make sure we can receive new data in the middle of a pb_storage_append operation
  for (int i = 0; i < num_ops; i += 2) {
    int idx = i * VALID_OBJECT_SIZE;
    prv_receive_put(s_last_response_cookie, &buffer[idx], VALID_OBJECT_SIZE);

    idx += VALID_OBJECT_SIZE;
    memcpy(&s_next_value_to_write, &buffer[idx], VALID_OBJECT_SIZE);
    fake_pb_storage_register_cb_before_write(prv_cb_before_write);

    fake_comm_session_process_send_next();
    fake_sys_work_callbacks_invoke_pending();
  }

  fake_pb_storage_mem_assert_contents_written(buffer, sizeof(buffer));
}

PBL_TEST(put_bytes, batched_messages_share_one_callback) {
  if (prv_put_bytes_get_max_batched_pb_ops() < 3) {
    return;
  }

  prv_receive_init_fw_object();
  prv_process_and_reset_test_counters();

  const uint8_t chunks[] = {0xaa, 0xbb, 0xcc, 0xdd};
  prv_receive_put(s_last_response_cookie, &chunks[0], 2);
  prv_receive_put(s_last_response_cookie, &chunks[2], 2);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  fake_sys_work_callbacks_invoke_pending();
  assert_ack_count(2);
  fake_pb_storage_mem_assert_contents_written(chunks, sizeof(chunks));

  prv_receive_put(s_last_response_cookie, chunks, 2);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Commit Message

PBL_TEST(put_bytes, commit_message_too_short) {
  prv_receive_init_and_put_fw_object();

  const uint8_t incomplete_put_msg = CmdCommit;
  prv_receive_data(s_session, (const uint8_t *)&incomplete_put_msg, sizeof(incomplete_put_msg));
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, commit_message_sent_while_previous_put_was_not_acked_yet) {
  uint8_t max_put_ops = prv_put_bytes_get_max_batched_pb_ops();
  prv_receive_init(VALID_OBJECT_SIZE * max_put_ops, ObjectFirmware);
  prv_process_and_reset_test_counters();

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc, 0xdd};
  for (int i = 0; i < max_put_ops; i++) {
    prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));
  }

  prv_receive_commit(s_last_response_cookie, EXPECTED_CRC);
  assert_ack_count(max_put_ops); // For the Put(s)
  assert_nack_count(1);          // For the Commit
}

PBL_TEST(put_bytes, commit_message_cookie_mismatch) {
  prv_receive_init_and_put_fw_object();

  prv_receive_commit(~s_last_response_cookie, EXPECTED_CRC);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, commit_message_while_not_in_fw_update_mode) {
  prv_receive_init_and_put_fw_object();

  s_firmware_update_is_in_progress = false;
  prv_receive_commit(s_last_response_cookie, EXPECTED_CRC);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, commit_message_crc_mismatch) {
  prv_receive_init_and_put_fw_object();

  prv_receive_commit(s_last_response_cookie, ~EXPECTED_CRC);
  assert_ack_count(0);
  assert_nack_count(1);
}

static bool s_written_after_commit;

static void prv_flag_write(void) {
  s_written_after_commit = true;
}

PBL_TEST(put_bytes, commit_message_fw_description) {
  prv_receive_init_and_put_fw_object();
  s_written_after_commit = false;
  fake_pb_storage_register_cb_before_write(prv_flag_write);
  prv_receive_commit(s_last_response_cookie, EXPECTED_CRC);
  fake_comm_session_process_send_next();
  fake_sys_work_callbacks_invoke_pending();
  fake_pb_storage_register_cb_before_write(nullptr);

#ifdef CONFIG_BOOT_PBLBOOT
  pbl_test_assert(!s_written_after_commit);
  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc, 0xdd};
  fake_pb_storage_mem_assert_contents_written(chunk, sizeof(chunk));
#else
  pbl_test_assert(s_written_after_commit);
  const FirmwareDescription fw_descr = {
    .description_length = sizeof(FirmwareDescription),
    .firmware_length = VALID_OBJECT_SIZE,
    .checksum = EXPECTED_CRC,
  };
  fake_pb_storage_mem_assert_fw_description_written(&fw_descr);
#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Abort Message

PBL_TEST(put_bytes, abort_message_too_short) {
  prv_receive_init_and_put_fw_object();
  prv_process_and_reset_test_counters();

  const uint8_t incomplete_abort_msg = CmdAbort;
  prv_receive_data(s_session, (const uint8_t *)&incomplete_abort_msg, sizeof(incomplete_abort_msg));
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, abort_message_cookie_mismatch) {
  prv_receive_init_and_put_fw_object();
  prv_process_and_reset_test_counters();

  prv_receive_abort(~s_last_response_cookie);

  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, abort_message_ok) {
  prv_receive_init_and_put_fw_object();
  prv_process_and_reset_test_counters();

  prv_receive_abort(s_last_response_cookie);

  assert_ack_count(1);
  assert_nack_count(0);
  assert_cleanup_event(ObjectFirmware, VALID_OBJECT_SIZE);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Install Message

PBL_TEST(put_bytes, install_message_while_not_idle) {
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  prv_process_and_reset_test_counters();

  prv_receive_install(s_last_response_cookie);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, install_message_too_short) {
  prv_receive_init_put_and_commit_fw_object();

  const uint8_t incomplete_install_msg = CmdInstall;
  prv_receive_data(s_session, (const uint8_t *)&incomplete_install_msg,
                   sizeof(incomplete_install_msg));
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, install_message_while_not_in_fw_update_mode) {
  prv_receive_init_put_and_commit_fw_object();

  s_firmware_update_is_in_progress = false;
  prv_receive_install(s_last_response_cookie);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, install_message_cookie_mismatch) {
  prv_receive_init_put_and_commit_fw_object();
  prv_receive_install(~s_last_response_cookie);
  assert_ack_count(0);
  assert_nack_count(1);
}

// The phone matches a response to the request it sent, and the commit that precedes an install has
// already cleaned the transfer state up, so the install's own token is the only one left to answer
// with.
PBL_TEST(put_bytes, install_ack_carries_the_install_token) {
  prv_receive_init_put_and_commit_fw_object();
  const uint32_t install_token = s_last_response_cookie;

  prv_receive_install(install_token);
  assert_ack_count(1);
  pbl_test_assert_eq(s_last_response_cookie, install_token);
}

PBL_TEST(put_bytes, install_nack_carries_the_install_token) {
  prv_receive_init_put_and_commit_fw_object();
  const uint32_t unknown_token = ~s_last_response_cookie;

  prv_receive_install(unknown_token);
  assert_nack_count(1);
  pbl_test_assert_eq(s_last_response_cookie, unknown_token);
}

static uint32_t prv_commit_recovery(uint32_t declared_size) {
  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc, 0xdd};
  prv_receive_init(declared_size, ObjectRecovery);
  prv_process_and_reset_test_counters();
  const uint32_t token = s_last_response_cookie;
  prv_receive_put(token, chunk, sizeof(chunk));
  prv_process_and_reset_test_counters();
  prv_receive_commit(token, EXPECTED_CRC);
  return token;
}

PBL_TEST(put_bytes, incomplete_recovery_cannot_be_committed) {
  prv_commit_recovery(VALID_OBJECT_SIZE + 1U);
  assert_nack_count(1);
  pbl_test_assert(!bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(put_bytes, rejected_recovery_cannot_be_installed) {
  s_prf_valid = false;
  const uint32_t token = prv_commit_recovery(VALID_OBJECT_SIZE);
  assert_nack_count(1);
  prv_process_and_reset_test_counters();
  prv_receive_install(token);
  assert_nack_count(1);
  pbl_test_assert(!bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(put_bytes, firmware_transfer_invalidates_previous_recovery_token) {
  const uint32_t token = prv_commit_recovery(VALID_OBJECT_SIZE);
  assert_ack_count(1);
  prv_process_and_reset_test_counters();
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  prv_process_and_reset_test_counters();
  prv_receive_abort(s_last_response_cookie);
  prv_process_and_reset_test_counters();
  prv_receive_install(token);
  assert_nack_count(1);
  pbl_test_assert(!bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(put_bytes, recovery_install_requires_persistent_request) {
  const uint32_t token = prv_commit_recovery(VALID_OBJECT_SIZE);
  assert_ack_count(1);
  prv_process_and_reset_test_counters();
  s_bootbit_error = -EIO;
  prv_receive_install(token);
  assert_nack_count(1);
  pbl_test_assert(!bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(put_bytes, pending_recovery_blocks_overwriting_staging) {
  (void)bootbit_set(BOOTBIT_NEW_PRF_AVAILABLE);
  prv_receive_init(VALID_OBJECT_SIZE, ObjectFirmware);
  assert_nack_count(1);
  prv_process_and_reset_test_counters();
  prv_receive_init(VALID_OBJECT_SIZE, ObjectRecovery);
  assert_nack_count(1);
  pbl_test_assert(bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(put_bytes, pending_firmware_blocks_staging_recovery) {
  prv_receive_init_put_commit_and_install(ObjectFirmware);
  prv_process_and_reset_test_counters();
  prv_receive_init(VALID_OBJECT_SIZE, ObjectRecovery);
  assert_ack_count(1);
  prv_process_and_reset_test_counters();
  prv_receive_abort(s_last_response_cookie);
  prv_process_and_reset_test_counters();

  prv_receive_init_put_commit_and_install(ObjectFirmware);
  prv_process_and_reset_test_counters();
  prv_receive_init_put_commit_and_install(ObjectSysResources);
  prv_process_and_reset_test_counters();
  pbl_test_assert(bootbit_test(BOOTBIT_NEW_FW_AVAILABLE));

  prv_receive_init(VALID_OBJECT_SIZE, ObjectRecovery);
  assert_ack_count(0);
  assert_nack_count(1);
}

PBL_TEST(put_bytes, install_message_prf_boot_bit_set) {
  prv_receive_init_put_commit_and_install(ObjectRecovery);
  assert_ack_count(1);
  assert_nack_count(0);
  pbl_test_assert_eq((s_boot_bits_orred & PBL_BIT(BOOTBIT_NEW_PRF_AVAILABLE)),
                     PBL_BIT(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(put_bytes, install_message_fw_and_sys_resources_boot_bits_set) {
  // Firmware object:
  prv_receive_init_put_commit_and_install(ObjectFirmware);
  assert_ack_count(1);
  assert_nack_count(0);

  // Expect boot bit not to be set yet:
  pbl_test_assert_eq((s_boot_bits_orred & PBL_BIT(BOOTBIT_NEW_FW_AVAILABLE)), 0);

  // System Resources object:
  prv_receive_init_put_commit_and_install(ObjectSysResources);
  assert_ack_count(1);
  assert_nack_count(0);

  // Finally, expect the boot bit to be set:
  pbl_test_assert_eq((s_boot_bits_orred & PBL_BIT(BOOTBIT_NEW_FW_AVAILABLE)),
                     PBL_BIT(BOOTBIT_NEW_FW_AVAILABLE));
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Timeouts

PBL_TEST(put_bytes, init_starts_timeout_timer) {
  prv_receive_init_fw_object();

  struct pbl_delayed_work *timer_id = put_bytes_get_timer();
  pbl_test_assert(fake_work_is_scheduled(timer_id));
  pbl_test_assert_eq(PUT_BYTES_TIMEOUT_MS, fake_work_timeout_ms(timer_id));
}

PBL_TEST(put_bytes, put_chunk_restarts_timeout_timer) {
  prv_receive_init_fw_object();

  // Stop the timer, so we can easily detect it gets restarted again:
  struct pbl_delayed_work *timer_id = put_bytes_get_timer();
  pbl_delayed_work_cancel(timer_id);

  const uint8_t chunk[] = {0xaa, 0xbb, 0xcc};
  prv_receive_put(s_last_response_cookie, chunk, sizeof(chunk));
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert(fake_work_is_scheduled(timer_id));
  pbl_test_assert_eq(PUT_BYTES_TIMEOUT_MS, fake_work_timeout_ms(timer_id));
}

PBL_TEST(put_bytes, after_timeout_cleanup_and_allow_init_again) {
  prv_receive_init_fw_object();
  assert_ack_count(1);
  assert_nack_count(0);

  fake_work_fire(put_bytes_get_timer());
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert(!fake_pb_storage_mem_get_last_success());

  assert_cleanup_event(ObjectFirmware, VALID_OBJECT_SIZE);

  // Send "Init" again:
  prv_receive_init_fw_object();
  assert_ack_count(2);
  assert_nack_count(0);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// put_bytes_expect_init

PBL_TEST(put_bytes, expect_init_noop_while_not_idle) {
  pbl_test_assert(EXPECT_INIT_TIMEOUT_MS != PUT_BYTES_TIMEOUT_MS);

  prv_receive_init_fw_object();

  put_bytes_expect_init(EXPECT_INIT_TIMEOUT_MS);

  // The timer is still not overridden by the "expect_init" timer:
  pbl_test_assert_eq(fake_work_timeout_ms(put_bytes_get_timer()), PUT_BYTES_TIMEOUT_MS);
}

PBL_TEST(put_bytes, expect_init_no_event_when_init_received) {
  put_bytes_expect_init(EXPECT_INIT_TIMEOUT_MS);

  prv_receive_init_fw_object();

  // The timer is overridden by the 30s Put Bytes timeout:
  pbl_test_assert_eq(fake_work_timeout_ms(put_bytes_get_timer()), PUT_BYTES_TIMEOUT_MS);

  s_num_reports = 0;
  fake_work_fire(put_bytes_get_timer());
  fake_sys_work_callbacks_invoke_pending();

  // Expect only "Cleanup" event:
  pbl_test_assert_eq(s_num_reports, 1);
  assert_cleanup_event(ObjectFirmware, VALID_OBJECT_SIZE);
}

PBL_TEST(put_bytes, expect_init_event_upon_timeout) {
  put_bytes_expect_init(EXPECT_INIT_TIMEOUT_MS);

  fake_work_fire(put_bytes_get_timer());

  struct put_bytes_report event = s_last_report;
  pbl_test_assert_eq(event.type, PUT_BYTES_REPORT_INIT_TIMEOUT);
  pbl_test_assert_eq(event.object_type, ObjectUnknown);
  pbl_test_assert_eq(event.total_size, 0);
  pbl_test_assert_eq(event.progress_percent, 0);
  pbl_test_assert(event.failed);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// put_bytes_handle_remote_app_event

PBL_TEST(put_bytes, session_closed_after_fw_init) {
  prv_receive_init_fw_object();

  PebbleCommSessionEvent app_event = {.is_open = false, .is_system = true};

  // Close the BT session, have put_bytes react
  put_bytes_handle_comm_session_event(&app_event);
  fake_sys_work_callbacks_invoke_pending();

  assert_cleanup_event(ObjectFirmware, VALID_OBJECT_SIZE);
}

PBL_TEST(put_bytes, session_opened_before_fw_init) {
  put_bytes_expect_init(EXPECT_INIT_TIMEOUT_MS);

  PebbleCommSessionEvent app_event = {.is_open = true, .is_system = true};

  // The session opening is handled after the update started
  put_bytes_handle_comm_session_event(&app_event);
  s_num_reports = 0;
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_num_reports, 0);

  prv_receive_init_fw_object();
  assert_ack_count(1);
  assert_nack_count(0);
}

PBL_TEST(put_bytes, session_closed_after_expect_init) {
  put_bytes_expect_init(EXPECT_INIT_TIMEOUT_MS);

  PebbleCommSessionEvent app_event = {.is_open = false, .is_system = true};

  // Close the BT session, have put_bytes react
  put_bytes_handle_comm_session_event(&app_event);
  fake_sys_work_callbacks_invoke_pending();

  assert_cleanup_event(ObjectUnknown, 0);
}
