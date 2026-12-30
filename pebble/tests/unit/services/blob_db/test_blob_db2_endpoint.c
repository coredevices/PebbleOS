/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/pp/send.h>
#include <pbl/pp/session.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/endpoint.h>
#include <pebble/services/blob_db/sync.h>

// Fakes
////////////////////////////////////
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return (struct pbl_pp_session *)1;
}

void blob_db_set_accepting_messages(bool ehh) {
}

//! Session the messages are sent to, not the system one
static struct pbl_pp_session *const s_session = (struct pbl_pp_session *)2;

static const uint8_t *s_expected_msg;
static bool did_sync_next = false;
static bool did_sync_cancel = false;
static bool did_sync_db = false;

static uint8_t sendbuffer[100];
static int sendbuffer_length;
static int sendbuffer_write_index;

extern void blob_db2_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                           size_t length);

struct pbl_pp_send_buffer *pbl_pp_send_buffer_begin(struct pbl_pp_session *session,
                                                    uint16_t endpoint_id,
                                                    size_t required_payload_length,
                                                    uint32_t timeout_ms) {
  pbl_test_assert(session == s_session);
  pbl_test_assert(required_payload_length < 100);
  sendbuffer_length = required_payload_length;
  sendbuffer_write_index = 0;
  return (void *)(uintptr_t)1;
}

bool pbl_pp_send_buffer_write(struct pbl_pp_send_buffer *sb, const uint8_t *data, size_t length) {
  memcpy(&sendbuffer[sendbuffer_write_index], data, length);
  sendbuffer_write_index += length;
  return true;
}

void pbl_pp_send_buffer_end(struct pbl_pp_send_buffer *sb) {
  pbl_test_assert(sendbuffer_length > 0);
  pbl_test_assert_mem_eq(sendbuffer, s_expected_msg, sendbuffer_length);
}

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  pbl_test_assert_mem_eq(data, s_expected_msg, length);
  return 0;
}

extern void prv_send_response(struct pbl_pp_session *session, uint8_t *response,
                              uint8_t response_length) {
  pbl_test_assert_mem_eq(response, s_expected_msg, response_length);
}

static const BlobDBToken token = 0x22;
extern BlobDBToken prv_new_token(void) {
  return token;
}

void blob_db_sync_next(BlobDBSyncSession *session) {
  did_sync_next = true;
}

void blob_db_sync_cancel(BlobDBSyncSession *session) {
  did_sync_cancel = true;
}

int blob_db_sync_db(BlobDBId db_id) {
  did_sync_db = true;
  return 0;
}

// A fake dirty item is needed because the error path of the write/writeback response handler
// logs the rejected item by dereferencing sync_session->dirty_list->key. Allocate a real
// BlobDBDirtyItem (which has a flexible key[] member) so that path reads valid memory.
static const char s_fake_dirty_key[] = "fakekey";

#define FAKE_DIRTY_ITEM_SIZE (sizeof(BlobDBDirtyItem) + sizeof(s_fake_dirty_key))
static uint8_t s_fake_dirty_item_storage[FAKE_DIRTY_ITEM_SIZE];
static BlobDBSyncSession s_fake_sync_session;

BlobDBSyncSession *blob_db_sync_get_session_for_token(BlobDBToken token) {
  BlobDBDirtyItem *dirty_item = (BlobDBDirtyItem *)s_fake_dirty_item_storage;
  dirty_item->node = (ListNode){};
  dirty_item->last_updated = 0;
  dirty_item->key_len = sizeof(s_fake_dirty_key);
  memcpy(dirty_item->key, s_fake_dirty_key, sizeof(s_fake_dirty_key));

  s_fake_sync_session = (BlobDBSyncSession){
    .dirty_list = dirty_item,
  };
  // Don't return NULL
  return &s_fake_sync_session;
}

extern void blob_db2_set_accepting_messages(bool ehh);
PBL_TEST_SETUP(blob_db2_endpoint) {
  blob_db2_set_accepting_messages(true);
  did_sync_next = false;
  did_sync_cancel = false;
  did_sync_db = false;
  sendbuffer_length = 0;
  sendbuffer_write_index = 0;
  memset(sendbuffer, 0, sizeof(sendbuffer));
}

PBL_TEST_TEARDOWN(blob_db2_endpoint) {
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

PBL_TEST(blob_db2_endpoint, handle_dirty_dbs_request) {
  s_expected_msg = s_dirty_dbs_response;
  blob_db2_protocol_msg_callback(nullptr, s_dirty_dbs_request, sizeof(s_dirty_dbs_request));
}

static const uint8_t s_start_sync_request[] = {
  BLOB_DB_COMMAND_START_SYNC, // cmd
  0x12,
  0x34,                 // token
  BlobDBIdiOSNotifPref, // db id
};

static const uint8_t s_start_sync_response[] = {
  BLOB_DB_COMMAND_START_SYNC_RESPONSE, // cmd
  0x12,
  0x34,            // token
  BLOB_DB_SUCCESS, // status
};

PBL_TEST(blob_db2_endpoint, handle_start_sync_request) {
  s_expected_msg = s_start_sync_response;
  blob_db2_protocol_msg_callback(nullptr, s_start_sync_request, sizeof(s_start_sync_request));
  pbl_test_assert(did_sync_db);
}

static const uint8_t s_start_write_response_success[] = {
  BLOB_DB_COMMAND_WRITE_RESPONSE, // cmd
  0x12,
  0x34,            // token
  BLOB_DB_SUCCESS, // response
};

static const uint8_t s_start_write_response_error[] = {
  BLOB_DB_COMMAND_WRITE_RESPONSE, // cmd
  0x56,
  0x78,                    // token
  BLOB_DB_GENERAL_FAILURE, // response
};

PBL_TEST(blob_db2_endpoint, handle_write_response) {
  blob_db2_protocol_msg_callback(nullptr, s_start_write_response_success,
                                 sizeof(s_start_write_response_success));
  pbl_test_assert(did_sync_next);

  // A rejected (error) write response still advances the sync: the item is logged and then marked
  // synced via blob_db_sync_next() to avoid re-sending it on every sync. The endpoint never
  // cancels a sync in response to a write/writeback error.
  did_sync_next = false;
  blob_db2_protocol_msg_callback(nullptr, s_start_write_response_error,
                                 sizeof(s_start_write_response_error));
  pbl_test_assert(did_sync_next);
  pbl_test_assert(!did_sync_cancel);
}

static const uint8_t s_start_writeback_response_success[] = {
  BLOB_DB_COMMAND_WRITEBACK_RESPONSE, // cmd
  0x12,
  0x34,            // token
  BLOB_DB_SUCCESS, // response
};

static const uint8_t s_start_writeback_response_error[] = {
  BLOB_DB_COMMAND_WRITEBACK_RESPONSE, // cmd
  0x56,
  0x78,                    // token
  BLOB_DB_GENERAL_FAILURE, // response
};

PBL_TEST(blob_db2_endpoint, handle_writeback_response) {
  blob_db2_protocol_msg_callback(nullptr, s_start_writeback_response_success,
                                 sizeof(s_start_writeback_response_success));
  pbl_test_assert(did_sync_next);

  // As with the write response above, a rejected writeback advances the sync rather than
  // cancelling it.
  did_sync_next = false;
  blob_db2_protocol_msg_callback(nullptr, s_start_writeback_response_error,
                                 sizeof(s_start_writeback_response_error));
  pbl_test_assert(did_sync_next);
  pbl_test_assert(!did_sync_cancel);
}

static const uint8_t s_sync_done_response[] = {
  BLOB_DB_COMMAND_SYNC_DONE_RESPONSE, // cmd
  0x56,
  0x78,            // token
  BLOB_DB_SUCCESS, // response
};

PBL_TEST(blob_db2_endpoint, handle_sync_done_response) {
  blob_db2_protocol_msg_callback(nullptr, s_sync_done_response, sizeof(s_sync_done_response));
  // We currently don't do anything with this message
}

const uint8_t INVALID_CMD = 123;

static const uint8_t s_invalid_cmd[] = {
  INVALID_CMD, // invalid cmd
  0x56,
  0x78,            // token
  BLOB_DB_SUCCESS, // response
};

static const uint8_t s_invalid_cmd_response[] = {
  INVALID_CMD | RESPONSE_MASK, // cmd
  0x56,
  0x78,                      // token
  BLOB_DB_INVALID_OPERATION, // status
};

PBL_TEST(blob_db2_endpoint, handle_unknown_cmd_id) {
  s_expected_msg = s_invalid_cmd_response;
  blob_db2_protocol_msg_callback(nullptr, s_invalid_cmd, sizeof(s_invalid_cmd));
}

static const uint8_t s_sync_done_message[] = {
  BLOB_DB_COMMAND_SYNC_DONE, // cmd
  0x22,
  0x00,                 // token
  BlobDBIdiOSNotifPref, // db id
};

PBL_TEST(blob_db2_endpoint, send_sync_done) {
  s_expected_msg = s_sync_done_message;
  blob_db_endpoint_send_sync_done(BlobDBIdiOSNotifPref);
}

static const time_t last_updated = 1;
static const uint8_t key = 9;
static const uint8_t val = 2;

static const uint8_t s_writeback_message[] = {
  BLOB_DB_COMMAND_WRITEBACK, // cmd
  0x22,
  0x00,                 // token
  BlobDBIdiOSNotifPref, // db id
  0x01,
  0x00,
  0x00,
  0x00, // last updated
  0x01, // key_len
  key,  // key
  0x01,
  0x00, // val_len
  val,  // val
};

PBL_TEST(blob_db2_endpoint, send_writeback) {
  s_expected_msg = s_writeback_message;
  blob_db_endpoint_send_writeback(s_session, BlobDBIdiOSNotifPref, last_updated, &key, 1, &val, 1,
                                  false /* time64 */);
}

static const uint8_t s_write_message[] = {
  BLOB_DB_COMMAND_WRITE, // cmd
  0x22,
  0x00,                 // token
  BlobDBIdiOSNotifPref, // db id
  0x01,
  0x00,
  0x00,
  0x00, // last updated
  0x01, // key_len
  key,  // key
  0x01,
  0x00, // val_len
  val,  // val
};

PBL_TEST(blob_db2_endpoint, send_write) {
  s_expected_msg = s_write_message;
  blob_db_endpoint_send_write(s_session, BlobDBIdiOSNotifPref, last_updated, &key, 1, &val, 1,
                              false /* time64 */);
}

static const uint8_t s_write_64_message[] = {
  BLOB_DB_COMMAND_WRITE_64, // cmd
  0x22,
  0x00,                 // token
  BlobDBIdiOSNotifPref, // db id
  0x00,
  0x19,
  0x9e,
  0xb0,
  0x01,
  0x00,
  0x00,
  0x00, // last updated, 2200-01-01
  0x01, // key_len
  key,  // key
  0x01,
  0x00, // val_len
  val,  // val
};

static const uint8_t s_writeback_64_message[] = {
  BLOB_DB_COMMAND_WRITEBACK_64, // cmd
  0x22,
  0x00,                 // token
  BlobDBIdiOSNotifPref, // db id
  0x00,
  0x19,
  0x9e,
  0xb0,
  0x01,
  0x00,
  0x00,
  0x00, // last updated, 2200-01-01
  0x01, // key_len
  key,  // key
  0x01,
  0x00, // val_len
  val,  // val
};

PBL_TEST(blob_db2_endpoint, send_write_64) {
  s_expected_msg = s_write_64_message;
  blob_db_endpoint_send_write(s_session, BlobDBIdiOSNotifPref, 7258118400LL, &key, 1, &val, 1,
                              true /* time64 */);
  pbl_test_assert_eq(sendbuffer_length, sizeof(s_write_64_message));
  s_expected_msg = s_writeback_64_message;
  blob_db_endpoint_send_writeback(s_session, BlobDBIdiOSNotifPref, 7258118400LL, &key, 1, &val, 1,
                                  true /* time64 */);
  pbl_test_assert_eq(sendbuffer_length, sizeof(s_writeback_64_message));
}

PBL_TEST(blob_db2_endpoint, send_write_32_past_2038) {
  // Phones without the capability get the time as unsigned 32 bits
  static const uint8_t msg[] = {
    BLOB_DB_COMMAND_WRITE,
    0x22,
    0x00,
    BlobDBIdiOSNotifPref,
    0x00,
    0x5e,
    0xd0,
    0xb2, // last updated, 3000000000
    0x01,
    key,
    0x01,
    0x00,
    val,
  };
  s_expected_msg = msg;
  blob_db_endpoint_send_write(s_session, BlobDBIdiOSNotifPref, 3000000000LL, &key, 1, &val, 1,
                              false /* time64 */);
  pbl_test_assert_eq(sendbuffer_length, sizeof(msg));
}

PBL_TEST(blob_db2_endpoint, send_write_32_clamped) {
  // Times past 2106, or before 1970, are clamped
  uint8_t msg[] = {
    BLOB_DB_COMMAND_WRITE,
    0x22,
    0x00,
    BlobDBIdiOSNotifPref,
    0xff,
    0xff,
    0xff,
    0xff, // last updated, UINT32_MAX
    0x01,
    key,
    0x01,
    0x00,
    val,
  };
  s_expected_msg = msg;
  blob_db_endpoint_send_write(s_session, BlobDBIdiOSNotifPref, 7258118400LL, &key, 1, &val, 1,
                              false /* time64 */);
  memset(&msg[4], 0, 4);
  blob_db_endpoint_send_write(s_session, BlobDBIdiOSNotifPref, -1, &key, 1, &val, 1,
                              false /* time64 */);
}

PBL_TEST(blob_db2_endpoint, handle_64_responses) {
  const uint8_t write_resp[] = {BLOB_DB_COMMAND_WRITE_64_RESPONSE, 0x12, 0x34, BLOB_DB_SUCCESS};
  blob_db2_protocol_msg_callback(nullptr, write_resp, sizeof(write_resp));
  pbl_test_assert(did_sync_next);
  did_sync_next = false;
  const uint8_t wb_resp[] = {BLOB_DB_COMMAND_WRITEBACK_64_RESPONSE, 0x12, 0x34, BLOB_DB_SUCCESS};
  blob_db2_protocol_msg_callback(nullptr, wb_resp, sizeof(wb_resp));
  pbl_test_assert(did_sync_next);
}
