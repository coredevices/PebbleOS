/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/compiler.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/endpoint_private.h>
#include <pebble/services/blob_db/settings_blob_db.h>
#include <pebble/services/blob_db/sync.h>

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

//! BlobDB Endpoint ID

//! BlobDB Protocol Version - increment when adding new features
//! 2: a timestamped Settings insert answers DB_NOT_SUPPORTED for an unknown key, so DATA_STALE
//! only means the watch's copy is newer.
static const uint8_t BLOB_DB_PROTOCOL_VERSION = 2;

//! Message Length Constants
static const uint8_t DIRTY_DATABASES_LENGTH = 2;
static const uint8_t START_SYNC_LENGTH = 3;
static const uint8_t WRITE_RESPONSE_LENGTH = 3;
static const uint8_t WRITEBACK_RESPONSE_LENGTH = 3;
static const uint8_t SYNC_DONE_RESPONSE_LENGTH = 3;

static bool s_b2db_accepting_messages;

PBL_T_STATIC BlobDBToken prv_new_token(void) {
  static BlobDBToken next_token = 1; // 0 token should be avoided
  return next_token++;
}

static const uint8_t *prv_read_token_and_response(const uint8_t *iter, BlobDBToken *out_token,
                                                  BlobDBResponse *out_response) {
  *out_token = *(BlobDBToken *)iter;
  iter += sizeof(BlobDBToken);
  *out_response = *(BlobDBResponse *)iter;
  iter += sizeof(BlobDBResponse);

  return iter;
}

PBL_T_STATIC void prv_send_response(struct pbl_pp_session *session, uint8_t *response,
                                    uint8_t response_length) {
  pbl_pp_send(session, PBL_PP_ENDPOINT_BLOB_DB2, response, response_length,
              PBL_PP_DEFAULT_TIMEOUT_MS);
}

static void prv_handle_get_dirty_databases(struct pbl_pp_session *session, const uint8_t *data,
                                           uint32_t length) {
  if (length < DIRTY_DATABASES_LENGTH) {
    PBL_LOG_ERR("Got a dirty databases with an invalid length: %" PRIu32 "", length);
    return;
  }

  struct PBL_PACKED DirtyDatabasesResponseMsg {
    BlobDBCommand cmd;
    BlobDBToken token;
    BlobDBResponse result;
    uint8_t num_ids;
    BlobDBId db_ids[NumBlobDBs];
  } response = {
    .cmd = BLOB_DB_COMMAND_DIRTY_DBS_RESPONSE,
    .token = *(BlobDBToken *)data,
    .result = BLOB_DB_SUCCESS,
  };

  blob_db_get_dirty_dbs(response.db_ids, &response.num_ids);
  // we don't want to send the extra bytes in response.db_ids
  int num_empty_ids = NumBlobDBs - response.num_ids;

  prv_send_response(session, (uint8_t *)&response, sizeof(response) - num_empty_ids);
}

static void prv_handle_start_sync(struct pbl_pp_session *session, const uint8_t *data,
                                  uint32_t length) {
  if (length < START_SYNC_LENGTH) {
    PBL_LOG_ERR("Got a start sync with an invalid length: %" PRIu32 "", length);
    return;
  }

  struct PBL_PACKED StartSyncResponseMsg {
    BlobDBCommand cmd;
    BlobDBToken token;
    BlobDBResponse result;
  } response = {
    .cmd = BLOB_DB_COMMAND_START_SYNC_RESPONSE,
  };

  BlobDBToken token;
  BlobDBId db_id;
  endpoint_private_read_token_db_id(data, &token, &db_id);
  response.token = token;

  int rv = blob_db_sync_db(db_id);
  switch (rv) {
    case 0:
      response.result = BLOB_DB_SUCCESS;
      break;
    case -EINVAL:
      response.result = BLOB_DB_INVALID_DATABASE_ID;
      break;
    case -EBUSY:
      response.result = BLOB_DB_TRY_LATER;
      break;
    default:
      response.result = BLOB_DB_GENERAL_FAILURE;
      break;
  }

  prv_send_response(session, (uint8_t *)&response, sizeof(response));
}

static void prv_handle_wb_write_response(const uint8_t *data, uint32_t length) {
  // read token and response code
  BlobDBToken token;
  BlobDBResponse response_code;
  prv_read_token_and_response(data, &token, &response_code);

  BlobDBSyncSession *sync_session = blob_db_sync_get_session_for_token(token);
  if (sync_session) {
    if (response_code != BLOB_DB_SUCCESS) {
      // Log rejected items but still mark synced to avoid spamming phone on every sync
      BlobDBDirtyItem *dirty_item = sync_session->dirty_list;
      char key_str[32];
      int copy_len = (dirty_item->key_len < (int)sizeof(key_str) - 1) ? dirty_item->key_len
                                                                      : (int)sizeof(key_str) - 1;
      memcpy(key_str, dirty_item->key, copy_len);
      key_str[copy_len] = '\0';
      PBL_LOG_WRN("Writeback rejected: key=%s response=%d", key_str, response_code);
    }
    blob_db_sync_next(sync_session);
  } else {
    // No session
    PBL_LOG_WRN("received blob db wb response with an invalid token: %d", token);
  }
}

static void prv_handle_write_response(struct pbl_pp_session *session, const uint8_t *data,
                                      uint32_t length) {
  if (length < WRITE_RESPONSE_LENGTH) {
    PBL_LOG_ERR("Got a write response with an invalid length: %" PRIu32 "", length);
    return;
  }

  prv_handle_wb_write_response(data, length);
}

static void prv_handle_wb_response(struct pbl_pp_session *session, const uint8_t *data,
                                   uint32_t length) {
  if (length < WRITEBACK_RESPONSE_LENGTH) {
    PBL_LOG_ERR("Got a writeback response with an invalid length: %" PRIu32 "", length);
    return;
  }

  prv_handle_wb_write_response(data, length);
}

static void prv_handle_sync_done_response(struct pbl_pp_session *session, const uint8_t *data,
                                          uint32_t length) {
  if (length < SYNC_DONE_RESPONSE_LENGTH) {
    PBL_LOG_ERR("Got a sync done response with an invalid length: %" PRIu32 "", length);
    return;
  }

  // read token and response code
  BlobDBToken token;
  BlobDBResponse response_code;
  prv_read_token_and_response(data, &token, &response_code);

  if (response_code != BLOB_DB_SUCCESS) {
    PBL_LOG_ERR("Sync Done response error: %d", response_code);
  }
}

static void prv_handle_version(struct pbl_pp_session *session, const uint8_t *data,
                               uint32_t length) {
  BlobDBToken token = *(BlobDBToken *)data;

  struct PBL_PACKED BlobDBVersionResponseMsg {
    BlobDBCommand command;
    BlobDBToken token;
    BlobDBResponse result;
    uint8_t version;
  } response = {
    .command = BLOB_DB_COMMAND_VERSION_RESPONSE,
    .token = token,
    .result = BLOB_DB_SUCCESS,
    .version = BLOB_DB_PROTOCOL_VERSION,
  };

  prv_send_response(session, (uint8_t *)&response, sizeof(response));
}

static void prv_handle_dirty_all(struct pbl_pp_session *session, const uint8_t *data,
                                 uint32_t length) {
  // Message format: [token (2 bytes)] [db_id (1 byte)]
  static const uint8_t MIN_DIRTY_ALL_LENGTH = sizeof(BlobDBToken) + sizeof(BlobDBId);
  if (length < MIN_DIRTY_ALL_LENGTH) {
    PBL_LOG_ERR("Got a dirty_all with an invalid length: %" PRIu32 "", length);
    return;
  }

  BlobDBToken token;
  BlobDBId db_id;
  endpoint_private_read_token_db_id(data, &token, &db_id);

  struct PBL_PACKED DirtyAllResponseMsg {
    BlobDBCommand cmd;
    BlobDBToken token;
    BlobDBResponse result;
  } response = {
    .cmd = BLOB_DB_COMMAND_DIRTY_ALL | RESPONSE_MASK,
    .token = token,
  };

  // Currently only Settings BlobDB supports mark_all_dirty
  if (db_id != BlobDBIdSettings) {
    response.result = BLOB_DB_DB_NOT_SUPPORTED;
    prv_send_response(session, (uint8_t *)&response, sizeof(response));
    return;
  }

  int ret = settings_blob_db_mark_all_dirty();
  response.result = (ret == 0) ? BLOB_DB_SUCCESS : BLOB_DB_GENERAL_FAILURE;
  prv_send_response(session, (uint8_t *)&response, sizeof(response));
}

static void prv_send_error_response(struct pbl_pp_session *session, BlobDBCommand cmd,
                                    const uint8_t *data, BlobDBResponse response_code) {
  struct PBL_PACKED ErrorResponseMsg {
    BlobDBCommand cmd;
    BlobDBToken token;
    BlobDBResponse result;
  } response = {
    .cmd = cmd | RESPONSE_MASK,
    .token = *(BlobDBToken *)data,
    .result = response_code,
  };

  prv_send_response(session, (uint8_t *)&response, sizeof(response));
}

static void prv_blob_db_msg_decode_and_handle(struct pbl_pp_session *session, BlobDBCommand cmd,
                                              const uint8_t *data, size_t data_length) {
  switch (cmd) {
    case BLOB_DB_COMMAND_DIRTY_DBS:
      PBL_LOG_DBG("Got DIRTY DBs");
      prv_handle_get_dirty_databases(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_START_SYNC:
      PBL_LOG_DBG("Got SYNC");
      prv_handle_start_sync(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_WRITE_RESPONSE:
    case BLOB_DB_COMMAND_WRITE_64_RESPONSE:
      PBL_LOG_DBG("WRITE Response");
      prv_handle_write_response(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_WRITEBACK_RESPONSE:
    case BLOB_DB_COMMAND_WRITEBACK_64_RESPONSE:
      PBL_LOG_DBG("WRITEBACK Response");
      prv_handle_wb_response(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_SYNC_DONE_RESPONSE:
      PBL_LOG_DBG("SYNC DONE Response");
      prv_handle_sync_done_response(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_VERSION:
      PBL_LOG_DBG("Got VERSION");
      prv_handle_version(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_DIRTY_ALL:
      PBL_LOG_DBG("Got DIRTY_ALL");
      prv_handle_dirty_all(session, data, data_length);
      break;
    default:
      PBL_LOG_ERR("Invalid BlobDB2 message received, cmd is %u", cmd);
      prv_send_error_response(session, cmd, data, BLOB_DB_INVALID_OPERATION);
      break;
  }
}

static uint16_t prv_send_write_writeback(struct pbl_pp_session *session, BlobDBCommand cmd,
                                         BlobDBCommand cmd64, BlobDBId db_id, time_t last_updated,
                                         const uint8_t *key, int key_len, const uint8_t *val,
                                         int val_len, bool time64) {
  // Command, token, database and a little-endian time
  uint8_t
      metadata[sizeof(BlobDBCommand) + sizeof(BlobDBToken) + sizeof(BlobDBId) + sizeof(int64_t)];
  const BlobDBToken token = prv_new_token();
  metadata[0] = time64 ? cmd64 : cmd;
  memcpy(&metadata[sizeof(BlobDBCommand)], &token, sizeof(token));
  metadata[sizeof(BlobDBCommand) + sizeof(BlobDBToken)] = db_id;
  uint8_t *const time = &metadata[sizeof(BlobDBCommand) + sizeof(BlobDBToken) + sizeof(BlobDBId)];
  size_t metadata_length;
  if (time64) {
    pbl_put_le64((uint64_t)(int64_t)last_updated, time);
    metadata_length = sizeof(metadata);
  } else {
    // Unsigned, until 2106
    pbl_put_le32((uint32_t)PBL_CLAMP(last_updated, 0, (time_t)UINT32_MAX), time);
    metadata_length = sizeof(metadata) - sizeof(int64_t) + sizeof(uint32_t);
  }

  size_t writeback_length = metadata_length + sizeof(uint8_t) /* key length size*/ + key_len +
                            sizeof(uint16_t) /* val length size */ + val_len;

  struct pbl_pp_send_buffer *sb = pbl_pp_send_buffer_begin(
      session, PBL_PP_ENDPOINT_BLOB_DB2, writeback_length, PBL_PP_DEFAULT_TIMEOUT_MS);
  if (sb) {
    pbl_pp_send_buffer_write(sb, metadata, metadata_length);
    pbl_pp_send_buffer_write(sb, (uint8_t *)&key_len, sizeof(uint8_t));
    pbl_pp_send_buffer_write(sb, key, key_len);
    pbl_pp_send_buffer_write(sb, (uint8_t *)&val_len, sizeof(uint16_t));
    pbl_pp_send_buffer_write(sb, val, val_len);
    pbl_pp_send_buffer_end(sb);
  }

  return token;
}

BlobDBToken blob_db_endpoint_send_write(struct pbl_pp_session *session, BlobDBId db_id,
                                        time_t last_updated, const void *key, int key_len,
                                        const void *val, int val_len, bool time64) {
  BlobDBToken token =
      prv_send_write_writeback(session, BLOB_DB_COMMAND_WRITE, BLOB_DB_COMMAND_WRITE_64, db_id,
                               last_updated, key, key_len, val, val_len, time64);

  return token;
}

BlobDBToken blob_db_endpoint_send_writeback(struct pbl_pp_session *session, BlobDBId db_id,
                                            time_t last_updated, const void *key, int key_len,
                                            const void *val, int val_len, bool time64) {
  BlobDBToken token =
      prv_send_write_writeback(session, BLOB_DB_COMMAND_WRITEBACK, BLOB_DB_COMMAND_WRITEBACK_64,
                               db_id, last_updated, key, key_len, val, val_len, time64);

  return token;
}

void blob_db_endpoint_send_sync_done(BlobDBId db_id) {
  struct PBL_PACKED SyncDoneMsg {
    BlobDBCommand cmd;
    BlobDBToken token;
    BlobDBId db_id;
  } msg = {
    .cmd = BLOB_DB_COMMAND_SYNC_DONE,
    .token = prv_new_token(),
    .db_id = db_id,
  };

  PBL_LOG_DBG("Sending sync done for db: %d", db_id);

  pbl_pp_send(pbl_pp_session_get_system(), PBL_PP_ENDPOINT_BLOB_DB2, (uint8_t *)&msg, sizeof(msg),
              PBL_PP_DEFAULT_TIMEOUT_MS);
}

void blob_db2_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                    size_t length) {
  PBL_ASSERT_TASK(PebbleTask_SysWorkq);

  // Each BlobDB message is required to have at least a Command and a Token
  static const uint8_t MIN_RAW_DATA_LEN = sizeof(BlobDBCommand) + sizeof(BlobDBToken);
  if (length < MIN_RAW_DATA_LEN) {
    // We don't send failure responses for too short messages in endpoint2
    PBL_LOG_ERR("Got a blob_db2 message that was too short, len: %zu", length);
    return;
  }

  const BlobDBCommand cmd = *data;
  data += sizeof(BlobDBCommand); // fwd to message contents
  const size_t data_length = length - sizeof(BlobDBCommand);

  if (!s_b2db_accepting_messages) {
    prv_send_error_response(session, cmd, data, BLOB_DB_TRY_LATER);
    return;
  }

  prv_blob_db_msg_decode_and_handle(session, cmd, data, data_length);
}

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_BLOB_DB2, blob_db2_protocol_msg_callback);

void blob_db2_set_accepting_messages(bool enabled) {
  s_b2db_accepting_messages = enabled;
}
