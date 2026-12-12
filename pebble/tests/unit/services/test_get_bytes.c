/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_events.h>
#include <fake_pbl_malloc.h>
#include <fake_rtc.h>
#include <fake_session.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/services/get_bytes/get_bytes.h>
#include <pebble/services/get_bytes/get_bytes_private.h>
#include <pebble/services/get_bytes/get_bytes_storage.h>

#define OBJECT_SIZE 4096

extern void get_bytes_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *msg_data,
                                            size_t msg_len);

// Fakes
//////////////////////////////////////////////////////////

static int s_setup_count;
static int s_cleanup_count;
static bool s_last_cleanup_successful;
static int s_sent_count;
static GetBytesRspObjectInfo s_last_info;
static int s_notify_count;
static bool s_last_in_progress;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers != &get_bytes_chan) {
    return;
  }
  s_notify_count++;
  s_last_in_progress = (bool)(uintptr_t)data;
}

bool gb_storage_setup(GetBytesStorage *storage, GetBytesObjectType object_type,
                      GetBytesStorageInfo *info) {
  *storage = (GetBytesStorage){};
  s_setup_count++;
  return true;
}

GetBytesInfoErrorCode gb_storage_get_size(GetBytesStorage *storage, uint32_t *size) {
  *size = OBJECT_SIZE;
  return GET_BYTES_OK;
}

bool gb_storage_read_next_chunk(GetBytesStorage *storage, uint8_t *buffer, uint32_t len) {
  memset(buffer, 0xA5, len);
  storage->current_offset += len;
  return true;
}

void gb_storage_cleanup(GetBytesStorage *storage, bool successful) {
  s_cleanup_count++;
  s_last_cleanup_successful = successful;
}

static void prv_sent_cb(uint16_t endpoint_id, const uint8_t *data, unsigned int data_length) {
  pbl_test_assert_eq(endpoint_id, PBL_PP_ENDPOINT_GET_BYTES);
  if (data[0] == GET_BYTES_CMD_OBJECT_INFO) {
    pbl_test_assert_eq(data_length, sizeof(s_last_info));
    memcpy(&s_last_info, data, sizeof(s_last_info));
  }
  s_sent_count++;
}

// Helpers
//////////////////////////////////////////////////////////

static struct fake_transport *s_transport;
static struct pbl_pp_session *s_session;

static void prv_request_coredump(struct pbl_pp_session *session, uint8_t transaction_id) {
  const GetBytesHeader hdr = {
    .cmd_id = GET_BYTES_CMD_GET_COREDUMP,
    .transaction_id = transaction_id,
  };
  get_bytes_protocol_msg_callback(session, (const uint8_t *)&hdr, sizeof(hdr));
}

// The fake send buffer never blocks, so drain it between chunk callbacks
static void prv_pump_transfer(void) {
  while (fake_sys_work_count_callbacks()) {
    pbl_pp_session_send_next(s_session);
    fake_sys_work_callbacks_invoke(fake_sys_work_count_callbacks());
  }
}

// Tests
//////////////////////////////////////////////////////////

PBL_TEST_SETUP(get_bytes) {
  s_setup_count = 0;
  s_cleanup_count = 0;
  s_last_cleanup_successful = false;
  s_sent_count = 0;
  s_last_info = (GetBytesRspObjectInfo){};
  s_notify_count = 0;
  s_last_in_progress = false;

  // Elapsed transfer time is a divisor in the stats
  fake_rtc_init(0, 0);
  fake_rtc_auto_increment_ticks(100);

  fake_comm_session_init();
  fake_event_reset_count();

  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, prv_sent_cb);
  s_session = fake_transport_set_connected(s_transport, true /* connected */);
}

PBL_TEST_TEARDOWN(get_bytes) {
  fake_comm_session_cleanup();
  fake_sys_work_callbacks_cleanup();
  fake_event_clear_last();

  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
}

PBL_TEST(get_bytes, transfer_completes) {
  prv_request_coredump(s_session, 1);

  prv_pump_transfer();

  pbl_test_assert_eq(s_last_info.error_code, GET_BYTES_OK);
  pbl_test_assert(s_sent_count > 1);
  pbl_test_assert_eq(s_cleanup_count, 1);
  pbl_test_assert(s_last_cleanup_successful);
}

PBL_TEST(get_bytes, session_closed_mid_transfer_aborts) {
  prv_request_coredump(s_session, 1);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  fake_transport_set_connected(s_transport, false /* connected */);
  fake_sys_work_callbacks_invoke(1);

  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_eq(s_cleanup_count, 1);
  pbl_test_assert(!s_last_cleanup_successful);
  pbl_test_assert_eq(s_notify_count, 2);
  pbl_test_assert(!s_last_in_progress);

  // A request on a new session must not be rejected as already in progress
  s_session = fake_transport_set_connected(s_transport, true /* connected */);
  prv_request_coredump(s_session, 2);
  pbl_test_assert_eq(s_setup_count, 2);

  prv_pump_transfer();
  pbl_test_assert_eq(s_cleanup_count, 2);
  pbl_test_assert(s_last_cleanup_successful);
}
