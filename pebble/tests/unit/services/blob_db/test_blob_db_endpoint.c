/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/kernel/compiler.h>
#include <pbl/pp/session.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/endpoint.h>
#include <pebble/services/blob_db/faithful.h>
#include <pebble/services/timeline/item.h>

// Fakes
////////////////////////////////////
#include <fake_session.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////

void blob_db_set_faithful(bool faithful) {
  return;
}

void blob_db2_set_accepting_messages(bool ehh) {
}

extern void blob_db_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t length);

static const uint16_t BLOB_DB_ENDPOINT_ID = 0xb1db;

// used to test the filling of the sys_work queue
static uint32_t sys_work_queue_size = 7;

// used to examine sending buffer for valid contents
static uint8_t s_data[1024];
static uint16_t s_sending_endpoint_id = 0;
static uint32_t s_sending_data_length = 0;
static struct pbl_pp_session *s_session;

static const uint8_t TEST_KEY_SIZE = 16;
static const uint16_t TEST_VALUE_SIZE = 320;
static const uint8_t TEST_DB_ID = 0x01;

/* Helper functions */

static void prv_sent_data_cb(uint16_t endpoint_id, const uint8_t *data, unsigned int data_length) {
  s_sending_endpoint_id = endpoint_id;
  s_sending_data_length = data_length;
  memcpy(s_data, data, data_length);
}

static uint8_t *process_blob_db_command(const uint8_t *command, uint32_t length) {
  s_sending_endpoint_id = 0;
  s_sending_data_length = 0;

  blob_db_protocol_msg_callback(s_session, command, length);
  fake_sys_work_callbacks_invoke_pending();
  fake_comm_session_process_send_next();
  pbl_test_assert(BLOB_DB_ENDPOINT_ID == s_sending_endpoint_id);
  return s_data;
}

/* Start of test */

extern void blob_db_set_accepting_messages(bool enabled);
PBL_TEST_SETUP(blob_db_endpoint) {
  blob_db_set_accepting_messages(true);
  fake_comm_session_init();
  struct fake_transport *transport =
      fake_transport_create(PBL_PP_DESTINATION_SYSTEM, prv_sent_data_cb);
  s_session = fake_transport_set_connected(transport, true /* connected */);
  fake_sys_work_set_num_free(sys_work_queue_size);
}

PBL_TEST_TEARDOWN(blob_db_endpoint) {
  fake_comm_session_cleanup();
}

/*************************************
 * Checking for valid INSERT command *
 *************************************/

static const uint8_t s_insert_cmd_success[] = {
  // Message Header
  0x01, // Pebble protocol message ID: INSERT
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
  0x10,       // Size primary key: sizeof(Uuid) = 16 = 0x10

  // Primary Key: UUID:16
  0x6b,
  0xf6,
  0x21,
  0x5b,
  0xc9,
  0x7f,
  0x40,
  0x9e,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,

  0x40,
  0x01, // Size value

  // value (made up for now)
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,

};

PBL_TEST(blob_db_endpoint, handle_insert_command_success) {
  uint8_t *cmd_ptr = (uint8_t *)s_insert_cmd_success;

  // check for INSERT
  pbl_test_assert(BLOB_DB_COMMAND_INSERT == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // check for token
  uint16_t token = *(uint16_t *)cmd_ptr;
  pbl_test_assert(0 < token);
  cmd_ptr += sizeof(uint16_t);

  // check for a Database entry
  pbl_test_assert(TEST_DB_ID == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // check for a key size
  pbl_test_assert(TEST_KEY_SIZE == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // go past key_bytes
  cmd_ptr += TEST_KEY_SIZE;

  // size value
  pbl_test_assert(TEST_VALUE_SIZE == *(uint16_t *)cmd_ptr);
  cmd_ptr += sizeof(uint16_t);

  // go past value_bytes
  cmd_ptr += TEST_VALUE_SIZE;

  pbl_test_assert((cmd_ptr - s_insert_cmd_success) == sizeof(s_insert_cmd_success));

  // Process Command
  uint8_t *resp_ptr = process_blob_db_command(s_insert_cmd_success, sizeof(s_insert_cmd_success));

  // Check Response
  pbl_test_assert(token == *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_SUCCESS == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/*************************************
 * Timeline item layouts
 *************************************/

time_t pbl_tz_local_to_utc(time_t local_time) {
  return local_time;
}

static BlobDBId s_item_db;
static uint8_t s_item[1024];
static int s_item_len;

static int prv_capture_item(BlobDBId db_id, const uint8_t *val, int val_len) {
  s_item_db = db_id;
  s_item_len = val_len;
  memcpy(s_item, val, val_len);
  return 0;
}

int pin_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  return prv_capture_item(BlobDBIdPins, val, val_len);
}

int reminder_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  return prv_capture_item(BlobDBIdReminders, val, val_len);
}

int notif_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  return prv_capture_item(BlobDBIdNotifs, val, val_len);
}

//! Send an insert command of a 16-byte key and @p val, and check it succeeds
static void prv_insert_item(BlobDBCommand command, BlobDBId db_id, const uint8_t *val,
                            size_t val_len) {
  uint8_t msg[256];
  size_t len = 0;
  msg[len++] = command;
  msg[len++] = 0x34;
  msg[len++] = 0x12;
  msg[len++] = db_id;
  msg[len++] = 16;
  memset(&msg[len], 0xab, 16);
  len += 16;
  msg[len++] = val_len & 0xff;
  msg[len++] = val_len >> 8;
  memcpy(&msg[len], val, val_len);
  len += val_len;

  s_item_len = -1;
  uint8_t *resp = process_blob_db_command(msg, len);
  pbl_test_assert_eq(resp[0] | (resp[1] << 8), 0x1234);
  pbl_test_assert_eq(resp[2], BLOB_DB_SUCCESS);
  pbl_test_assert_eq(s_item_db, db_id);
}

//! A shown reminder past 2038, as the watch stores it
static SerializedTimelineItemHeader prv_item_header(void) {
  TimelineItem item = {
    .header = {
      .id =
          {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
           0xb4},
      .timestamp = 3000000000LL,
      .duration = 30,
      .type = TimelineItemTypeReminder,
      .layout = LayoutIdTest,
      .reminded = true,
    },
  };
  SerializedTimelineItemHeader hdr;
  timeline_item_serialize_header(&item, &hdr);
  return hdr;
}

PBL_TEST(blob_db_endpoint, insert_is_32_bit_with_time64) {
  // The phone announces 64-bit times, yet INSERT keeps the 32-bit layout
  pbl_test_assert(pbl_pp_session_has_capability(s_session, PBL_PP_CAP_TIME64));

  const SerializedTimelineItemHeader hdr = prv_item_header();
  uint8_t val32[sizeof(hdr)];
  memcpy(val32, &hdr, sizeof(hdr));
  const size_t len32 = timeline_item_serialized_narrow(val32, sizeof(hdr));
  pbl_test_assert_eq(len32, TIMELINE_ITEM_HEADER_TIME32_SIZE);

  const BlobDBId dbs[] = {BlobDBIdPins, BlobDBIdReminders, BlobDBIdNotifs};
  for (size_t i = 0; i < sizeof(dbs) / sizeof(dbs[0]); i++) {
    prv_insert_item(BLOB_DB_COMMAND_INSERT, dbs[i], val32, len32);
    // Widened: the time, and the status past it, in their place
    pbl_test_assert_eq(s_item_len, sizeof(hdr));
    pbl_test_assert_mem_eq(s_item, &hdr, sizeof(hdr));
    const CommonTimelineItemHeader *stored = (const CommonTimelineItemHeader *)s_item;
    pbl_test_assert(stored->timestamp == 3000000000LL);
    pbl_test_assert(stored->reminded);
  }

  // A timeline item shorter than the 32-bit header is rejected
  uint8_t msg[] = {BLOB_DB_COMMAND_INSERT, 0x34, 0x12, BlobDBIdPins, 1, 0xab, 2, 0, 0, 0};
  uint8_t *resp = process_blob_db_command(msg, sizeof(msg));
  pbl_test_assert_eq(resp[2], BLOB_DB_INVALID_DATA);
}

/**************************************************
 * Checking for key size zero INSERT command *
 **************************************************/

static const uint8_t s_insert_cmd_zero_key_size[] = {
  // Message Header
  0x01, // Pebble protocol message ID: INSERT
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
  0x00,       // Size primary key: sizeof(Uuid) = 16 = 0x10

  // garbage data to put message above minimum
  0x01,
  0x02,
  0x03,
  0x04,
  0x05,

  // no value size
};

PBL_TEST(blob_db_endpoint, handle_insert_command_zero_key_size) {
  // Ensure key length is 0
  pbl_test_assert(s_insert_cmd_zero_key_size[2] == 0);

  // Process Command
  uint8_t *resp_ptr =
      process_blob_db_command(s_insert_cmd_zero_key_size, sizeof(s_insert_cmd_zero_key_size));

  // Check Response
  pbl_test_assert(0 < *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_INVALID_DATA == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/**************************************************
 * Checking for value size of zero INSERT command *
 * This is valid because one can ZERO out a value *
 **************************************************/

static const uint8_t s_insert_cmd_zero_value_size[] = {
  // Message Header
  0x01, // Pebble protocol message ID: INSERT
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
  0x10,       // Size primary key: sizeof(Uuid) = 16 = 0x10

  // Primary Key: UUID:16
  0x6b,
  0xf6,
  0x21,
  0x5b,
  0xc9,
  0x7f,
  0x40,
  0x9e,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,

  0x00,
  0x00, // Size value
};

PBL_TEST(blob_db_endpoint, handle_insert_command_zero_value_size) {
  // Process Command
  uint8_t *resp_ptr =
      process_blob_db_command(s_insert_cmd_zero_value_size, sizeof(s_insert_cmd_zero_value_size));

  // Check Response
  pbl_test_assert(0 < *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_INVALID_DATA == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/**************************************************
 * Checking for below minimum size INSERT command *
 **************************************************/

static const uint8_t s_insert_cmd_no_value_size[] = {
  // Message Header
  0x01,       // Pebble protocol message ID: INSERT
  0x17, 0x00, // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
  0x01,       // Size primary key: 1 byte

  // Primary Key: byte
  0x6b

  // no value size
};

PBL_TEST(blob_db_endpoint, handle_insert_command_no_value_size) {
  // Ensure packet is too small
  pbl_test_assert(sizeof(s_insert_cmd_no_value_size) < 8);

  // Process Command
  uint8_t *resp_ptr =
      process_blob_db_command(s_insert_cmd_no_value_size, sizeof(s_insert_cmd_no_value_size));

  // Check Response
  pbl_test_assert(0 < *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_INVALID_DATA == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/**************************************************
 * Checking for length data mismatch INSERT command *
 **************************************************/

static const uint8_t s_insert_cmd_size_value_wrong[] = {
  // Message Header
  0x01, // Pebble protocol message ID: INSERT
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
  0x10,       // Size primary key: sizeof(Uuid) = 16 = 0x10

  // Primary Key: UUID:16
  0x6b,
  0xf6,
  0x21,
  0x5b,
  0xc9,
  0x7f,
  0x40,
  0x9e,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,

  0x21,
  0x00, // Size value is 1 more than it should be

  // value (made up for now)
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
};

PBL_TEST(blob_db_endpoint, handle_insert_command_length_data_mismatch) {
  // Process Command
  uint8_t *resp_ptr =
      process_blob_db_command(s_insert_cmd_size_value_wrong, sizeof(s_insert_cmd_size_value_wrong));

  // Check Response
  pbl_test_assert(0 < *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_INVALID_DATA == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/**************************************************
 * Checking for smallest possible valid INSERT command *
 **************************************************/

static const uint8_t s_insert_cmd_smallest_length[] = {
  // Message Header
  0x01,         // Pebble protocol message ID: INSERT
  0x17, 0x00,   // Token
  BlobDBIdApps, // Its values are not timeline items, which have a header
  0x01,         // Size primary key: 1 byte

  // Primary Key: 1 byte
  0x00,

  0x01, 0x00, // Size value is 1 more than it should be

  // value (made up for now)
  0x00
};

PBL_TEST(blob_db_endpoint, handle_insert_command_smallest_length) {
  // Process Command
  uint8_t *resp_ptr =
      process_blob_db_command(s_insert_cmd_smallest_length, sizeof(s_insert_cmd_smallest_length));

  // Check Response
  pbl_test_assert(0 < *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_SUCCESS == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/*************************************
 * Checking for valid DELETE command *
 *************************************/

static const uint8_t s_delete_cmd_success[] = {
  // Message Header
  0x04, // Pebble protocol message ID: DELETE
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
  0x10,       // Size primary key: sizeof(Uuid) = 16 = 0x10

  // Primary Key: UUID:16
  0x6b,
  0xf6,
  0x21,
  0x5b,
  0xc9,
  0x7f,
  0x40,
  0x9e,
  0x8c,
  0x31,
  0x4f,
  0x55,
  0x65,
  0x72,
  0x22,
  0xb4,
};

PBL_TEST(blob_db_endpoint, handle_delete_command_success) {
  uint8_t *cmd_ptr = (uint8_t *)s_delete_cmd_success;

  // check for DELETE
  pbl_test_assert(BLOB_DB_COMMAND_DELETE == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // check for token
  uint16_t token = *(uint16_t *)cmd_ptr;
  pbl_test_assert(0 < token);
  cmd_ptr += sizeof(uint16_t);

  // check for a Database entry
  pbl_test_assert(TEST_DB_ID == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // check for a key size
  pbl_test_assert(TEST_KEY_SIZE == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // go past key_bytes
  cmd_ptr += TEST_KEY_SIZE;

  pbl_test_assert((cmd_ptr - s_delete_cmd_success) == sizeof(s_delete_cmd_success));

  // Process Command
  uint8_t *resp_ptr = process_blob_db_command(s_delete_cmd_success, sizeof(s_delete_cmd_success));

  // Check Response
  pbl_test_assert(token == *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_SUCCESS == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

/*************************************
 * Checking for valid CLEAR command *
 *************************************/

static const uint8_t s_clear_cmd_success[] = {
  // Message Header
  0x05, // Pebble protocol message ID: DELETE
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
};

PBL_TEST(blob_db_endpoint, handle_clear_command_success) {
  uint8_t *cmd_ptr = (uint8_t *)s_clear_cmd_success;

  // check for CLEAR
  pbl_test_assert(BLOB_DB_COMMAND_CLEAR == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  // check for token
  uint16_t token = *(uint16_t *)cmd_ptr;
  pbl_test_assert(0 < token);
  cmd_ptr += sizeof(uint16_t);

  // check for a Database entry
  pbl_test_assert(TEST_DB_ID == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  pbl_test_assert((cmd_ptr - s_clear_cmd_success) == sizeof(s_clear_cmd_success));

  // Process Command
  uint8_t *resp_ptr = process_blob_db_command(s_clear_cmd_success, sizeof(s_clear_cmd_success));

  // Check Response
  pbl_test_assert_eq(token, *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_SUCCESS == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert_eq((resp_ptr - s_data), s_sending_data_length);
}

static BlobDBResponse prv_clear_response(uint8_t db_id) {
  const uint8_t cmd[] = {BLOB_DB_COMMAND_CLEAR, 0x17, 0x00, db_id};
  const uint8_t *resp_ptr = process_blob_db_command(cmd, sizeof(cmd));
  pbl_test_assert_eq(0x17, *(uint16_t *)resp_ptr);
  return resp_ptr[sizeof(uint16_t)];
}

PBL_TEST(blob_db_endpoint, handle_clear_command_invalid_database) {
  pbl_test_assert_eq(BLOB_DB_INVALID_DATABASE_ID, prv_clear_response(NumBlobDBs));
}

PBL_TEST(blob_db_endpoint, handle_clear_command_unsupported) {
  pbl_test_assert_eq(BLOB_DB_DATA_STALE, prv_clear_response(BlobDBIdTest));
}

/*************************************
 * Checking for invalid operation *
 *************************************/

static const uint8_t s_invalid_operation_cmd[] = {
  // Message Header
  0x42, // Pebble protocol message ID: This does not exist
  0x17,
  0x00,       // Token
  TEST_DB_ID, // BlobDBDatabaseId: 0x01
};

PBL_TEST(blob_db_endpoint, handle_invalid_operation_command) {
  uint8_t *cmd_ptr = (uint8_t *)s_invalid_operation_cmd;

  cmd_ptr += sizeof(uint8_t);

  // check for token
  uint16_t token = *(uint16_t *)cmd_ptr;
  pbl_test_assert(0 < token);
  cmd_ptr += sizeof(uint16_t);

  // check for a Database entry
  pbl_test_assert(TEST_DB_ID == *(uint8_t *)cmd_ptr);
  cmd_ptr += sizeof(uint8_t);

  pbl_test_assert((cmd_ptr - s_invalid_operation_cmd) == sizeof(s_invalid_operation_cmd));

  // Process Command
  uint8_t *resp_ptr =
      process_blob_db_command(s_invalid_operation_cmd, sizeof(s_invalid_operation_cmd));

  // Check Response
  pbl_test_assert(token == *(uint16_t *)resp_ptr);
  resp_ptr += sizeof(uint16_t);

  pbl_test_assert(BLOB_DB_INVALID_OPERATION == *resp_ptr);
  resp_ptr += sizeof(uint8_t);

  pbl_test_assert((resp_ptr - s_data) == s_sending_data_length);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// BLOBDB SYNC TESTS
///////////////////////////////////////////////////////////////////////////////////////////////////

static const uint8_t *s_expected_data;

extern void prv_send_v2_response(struct pbl_pp_session *session, uint8_t *response,
                                 uint8_t response_length) {
  pbl_test_assert_mem_eq(response, s_expected_data, response_length);
}

static const uint8_t s_dirty_dbs_request[] = {
  BLOB_DB_COMMAND_DIRTY_DBS, // cmd
  0x12,
  0x34, // token
};

static const uint8_t s_dirty_dbs_response[] = {
  BLOB_DB_COMMAND_DIRTY_DBS_RESPONSE, // cmd
  0x12,
  0x34,                // token
  BLOB_DB_SUCCESS,     // status
  0x01,                // num db_ids
  BlobDBIdiOSNotifPref // dirty db
};

PBL_TEST(blob_db_endpoint, handle_dirty_dbs_request) {
  s_expected_data = s_dirty_dbs_response;
  blob_db_protocol_msg_callback(nullptr, s_dirty_dbs_request, sizeof(s_dirty_dbs_request));
}

static const uint8_t s_start_sync_request[] = {
  BLOB_DB_COMMAND_START_SYNC, // cmd
  0x12,
  0x34, // token
};

static const uint8_t s_start_sync_response[] = {
  BLOB_DB_COMMAND_START_SYNC_RESPONSE, // cmd
  0x12,
  0x34,            // token
  BLOB_DB_SUCCESS, // status
};

PBL_TEST(blob_db_endpoint, handle_start_sync_request) {
  s_expected_data = s_start_sync_response;
  blob_db_protocol_msg_callback(nullptr, s_start_sync_request, sizeof(s_start_sync_request));
}

/*************************************
 * INSERT_WITH_TIMESTAMP, 32 and 64 bit
 *************************************/

static time_t s_insert_timestamp;
static int s_insert_with_timestamp_calls;

int settings_blob_db_insert_with_timestamp(const uint8_t *key, int key_len, const uint8_t *val,
                                           int val_len, time_t timestamp) {
  s_insert_timestamp = timestamp;
  s_insert_with_timestamp_calls++;
  return 0;
}

static void prv_check_insert_with_timestamp(const uint8_t *cmd, size_t len, BlobDBResponse result) {
  uint8_t *resp = process_blob_db_command(cmd, len);
  pbl_test_assert_eq(resp[0] | (resp[1] << 8), 0x1234);
  pbl_test_assert_eq(resp[2], result);
}

PBL_TEST(blob_db_endpoint, insert_with_timestamp_32_and_64_bit) {
  // 3000000000: past 2038, unsigned
  const uint8_t cmd32[] = {
    BLOB_DB_COMMAND_INSERT_WITH_TIMESTAMP,
    0x34,
    0x12,
    BlobDBIdSettings,
    0x00,
    0x5e,
    0xd0,
    0xb2, // timestamp
    0x01,
    'k', // key
    0x01,
    0x00,
    'v', // value
  };
  s_insert_with_timestamp_calls = 0;
  prv_check_insert_with_timestamp(cmd32, sizeof(cmd32), BLOB_DB_SUCCESS);
  pbl_test_assert_eq(s_insert_with_timestamp_calls, 1);
  pbl_test_assert(s_insert_timestamp == 3000000000LL);

  // 7258118400: 2200-01-01
  const uint8_t cmd64[] = {
    BLOB_DB_COMMAND_INSERT_WITH_TIMESTAMP_64,
    0x34,
    0x12,
    BlobDBIdSettings,
    0x00,
    0x19,
    0x9e,
    0xb0,
    0x01,
    0x00,
    0x00,
    0x00, // timestamp
    0x01,
    'k', // key
    0x01,
    0x00,
    'v', // value
  };
  prv_check_insert_with_timestamp(cmd64, sizeof(cmd64), BLOB_DB_SUCCESS);
  pbl_test_assert_eq(s_insert_with_timestamp_calls, 2);
  pbl_test_assert(s_insert_timestamp == 7258118400LL);

  // A 64-bit command cut short is rejected
  prv_check_insert_with_timestamp(cmd64, sizeof(cmd64) - 1, BLOB_DB_INVALID_DATA);
  const uint8_t short64[] = {
    BLOB_DB_COMMAND_INSERT_WITH_TIMESTAMP_64,
    0x34,
    0x12,
    BlobDBIdSettings,
    0x00,
    0x19,
    0x9e,
    0xb0,
    0x01,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
  };
  prv_check_insert_with_timestamp(short64, sizeof(short64), BLOB_DB_INVALID_DATA);
  pbl_test_assert_eq(s_insert_with_timestamp_calls, 2);
}

/*************************************
 * INSERT_64
 *************************************/

//! Send INSERT_64 of a 16-byte key and @p val, and return the response code
static BlobDBResponse prv_insert_64(BlobDBId db_id, const void *val, size_t val_len) {
  uint8_t msg[256] = {BLOB_DB_COMMAND_INSERT_64, 0x34, 0x12, db_id, 16};
  size_t len = 5 + 16;
  msg[len++] = val_len & 0xff;
  msg[len++] = val_len >> 8;
  memcpy(&msg[len], val, val_len);
  len += val_len;
  s_item_len = -1;
  uint8_t *resp = process_blob_db_command(msg, len);
  pbl_test_assert_eq(resp[0] | (resp[1] << 8), 0x1234);
  return resp[2];
}

PBL_TEST(blob_db_endpoint, insert_64) {
  SerializedTimelineItemHeader hdr = prv_item_header();
  // 2200-01-01, past 2106
  hdr.common.timestamp = 7258118400LL;

  const BlobDBId dbs[] = {BlobDBIdPins, BlobDBIdReminders, BlobDBIdNotifs};
  for (size_t i = 0; i < sizeof(dbs) / sizeof(dbs[0]); i++) {
    pbl_test_assert_eq(prv_insert_64(dbs[i], &hdr, sizeof(hdr)), BLOB_DB_SUCCESS);
    // As sent, whatever the capabilities
    pbl_test_assert_eq(s_item_db, dbs[i]);
    pbl_test_assert_eq(s_item_len, sizeof(hdr));
    pbl_test_assert_mem_eq(s_item, &hdr, sizeof(hdr));
  }
  // Also from a phone without the capability
  fake_comm_session_set_capabilities(0);
  pbl_test_assert_eq(prv_insert_64(BlobDBIdPins, &hdr, sizeof(hdr)), BLOB_DB_SUCCESS);
  pbl_test_assert_mem_eq(s_item, &hdr, sizeof(hdr));
  fake_comm_session_set_capabilities(UINT32_MAX);

  // Times out of the range of protocol times are rejected
  const int64_t invalid[] = {-1, PBL_PP_TIME64_MAX + 1, INT64_MAX};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
    hdr.common.timestamp = invalid[i];
    pbl_test_assert_eq(prv_insert_64(BlobDBIdPins, &hdr, sizeof(hdr)), BLOB_DB_INVALID_DATA);
    pbl_test_assert_eq(s_item_len, -1);
  }
  hdr.common.timestamp = PBL_PP_TIME64_MAX;
  pbl_test_assert_eq(prv_insert_64(BlobDBIdPins, &hdr, sizeof(hdr)), BLOB_DB_SUCCESS);

  // A value shorter than the header never reaches the database
  for (size_t i = 0; i < sizeof(dbs) / sizeof(dbs[0]); i++) {
    pbl_test_assert_eq(prv_insert_64(dbs[i], &hdr, sizeof(hdr) - 1), BLOB_DB_INVALID_DATA);
    pbl_test_assert_eq(s_item_len, -1);
  }
}
