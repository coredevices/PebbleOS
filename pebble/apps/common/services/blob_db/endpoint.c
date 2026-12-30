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

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/blob_db/endpoint_private.h>
#include <pebble/services/blob_db/faithful.h>
#include <pebble/services/blob_db/settings_blob_db.h>

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

//! @file endpoint.c
//! BlobDB Endpoint
//!
//! There are 3 commands implemented in this endpoint: INSERT, DELETE, and CLEAR
//!
//! <b>INSERT:</b> This command will insert a key and value into the database specified.
//! Timeline items (Pins, Reminders, Notifs) have a header with a 32-bit timestamp.
//!
//! \code{.c}
//! 0x01 <uint16_t token> <uint8_t DatabaseId>
//! <uint8_t key_size M> <uint8_t[M]> key_bytes>
//! <uint16_t value_size N> <uint8_t[N]> value_bytes>
//! \endcode
//!
//! <b>DELETE:</b> This command will delete an entry with the key in the database specified.
//!
//! \code{.c}
//! 0x04 <uint16_t token> <uint8_t DatabaseId>
//! <uint8_t key_size M> <uint8_t[M]> key_bytes>
//! \endcode
//!
//! <b>CLEAR:</b> This command will clear all entries in the database specified.
//!
//! \code{.c}
//! 0x05 <uint16_t token> <uint8_t DatabaseId>
//! \endcode
//!
//! <b>INSERT_WITH_TIMESTAMP:</b> Insert with timestamp for conflict resolution.
//! If watch data is newer, returns BLOB_DB_DATA_STALE and phone should resync.
//!
//! \code{.c}
//! 0x0D <uint16_t token> <uint8_t DatabaseId> <uint32_t timestamp>
//! <uint8_t key_size M> <uint8_t[M] key_bytes>
//! <uint16_t value_size N> <uint8_t[N] value_bytes>
//! \endcode
//!
//! <b>INSERT_WITH_TIMESTAMP_64:</b> Same as INSERT_WITH_TIMESTAMP with a signed 64-bit time,
//! and timeline items with a 64-bit timestamp.
//!
//! \code{.c}
//! 0x0E <uint16_t token> <uint8_t DatabaseId> <int64_t timestamp>
//! <uint8_t key_size M> <uint8_t[M] key_bytes>
//! <uint16_t value_size N> <uint8_t[N] value_bytes>
//! \endcode
//!
//! <b>INSERT_64:</b> Same as INSERT, with timeline items with a 64-bit timestamp.
//!
//! \code{.c}
//! 0x11 <uint16_t token> <uint8_t DatabaseId>
//! <uint8_t key_size M> <uint8_t[M]> key_bytes>
//! <uint16_t value_size N> <uint8_t[N]> value_bytes>
//! \endcode

//! BlobDB Endpoint ID

[[maybe_unused]] static const uint8_t KEY_DATA_LENGTH = (sizeof(uint8_t) + sizeof(uint8_t));
static const uint8_t VALUE_DATA_LENGTH = (sizeof(uint16_t) + sizeof(uint8_t));

//! Message Length Constants
static const uint8_t MIN_INSERT_LENGTH = 8;
static const uint8_t MIN_INSERT_WITH_TIMESTAMP_LENGTH = 12;    // + 4 bytes for timestamp
static const uint8_t MIN_INSERT_WITH_TIMESTAMP_64_LENGTH = 16; // + 8 bytes for timestamp
static const uint8_t MIN_DELETE_LENGTH = 5;
static const uint8_t MIN_CLEAR_LENGTH = 3;

static bool s_bdb_accepting_messages;

static void prv_send_response(struct pbl_pp_session *session, BlobDBToken token,
                              BlobDBResponse result) {
  struct PBL_PACKED BlobDBResponseMsg {
    BlobDBToken token;
    BlobDBResponse result;
  } response = {
    .token = token,
    .result = result,
  };

  pbl_pp_send(session, PBL_PP_ENDPOINT_BLOB_DB, (uint8_t *)&response, sizeof(response),
              PBL_PP_DEFAULT_TIMEOUT_MS);
}

static BlobDBResponse prv_interpret_db_ret_val(int ret_val) {
  switch (ret_val) {
    case 0:
      return BLOB_DB_SUCCESS;
    case -ENOENT:
      return BLOB_DB_KEY_DOES_NOT_EXIST;
    case -ENODEV:
    case -ERANGE:
    case -EFBIG:
      return BLOB_DB_INVALID_DATABASE_ID;
    case -EINVAL:
    case -ENAMETOOLONG:
      return BLOB_DB_INVALID_DATA;
    case -ENOSPC:
      return BLOB_DB_DATABASE_FULL;
    case -ENOTSUP:
    case -ESTALE:
      return BLOB_DB_DATA_STALE;
    default:
      PBL_LOG_WRN("BlobDB return value caught by default case");
      return BLOB_DB_GENERAL_FAILURE;
  }
}

static const uint8_t *prv_read_ptr(const uint8_t *iter, const uint8_t *iter_end,
                                   const uint8_t **out_buf, uint16_t buf_len) {
  // >= because we will be reading more bytes after this point
  if ((buf_len == 0) || ((iter + buf_len) > iter_end)) {
    PBL_LOG_WRN("BlobDB: read invalid length");
    return nullptr;
  }

  // grab pointer to start of buf
  *out_buf = (uint8_t *)iter;
  iter += buf_len;

  return iter;
}

static const uint8_t *prv_read_key_size(const uint8_t *iter, const uint8_t *iter_end,
                                        uint8_t *out_int) {
  // copy length from iter to out_len, then save a local copy of the length
  *out_int = *iter++;
  return iter;
}

static const uint8_t *prv_read_value_size(const uint8_t *iter, const uint8_t *iter_end,
                                          uint16_t *out_int) {
  // copy length from iter to out_len, then save a local copy of the length
  *out_int = *(uint16_t *)iter;
  iter += sizeof(uint16_t);
  return iter;
}

static BlobDBToken prv_try_read_token(const uint8_t *data, uint32_t length) {
  if (length < sizeof(BlobDBToken)) {
    return 0;
  }

  return *(BlobDBToken *)data;
}

//! Read the key and the value that end a message. Returns false if they don't fill it exactly.
static bool prv_read_key_value(const uint8_t *iter, const uint8_t *end, const uint8_t **key_bytes,
                               uint8_t *key_size, const uint8_t **value_bytes,
                               uint16_t *value_size) {
  *key_bytes = nullptr;
  iter = prv_read_key_size(iter, end, key_size);
  iter = prv_read_ptr(iter, end, key_bytes, *key_size);

  // Not enough data left for a value size and data
  if (!iter || (iter > (end - VALUE_DATA_LENGTH))) {
    return false;
  }

  *value_bytes = nullptr;
  iter = prv_read_value_size(iter, end, value_size);
  iter = prv_read_ptr(iter, end, value_bytes, *value_size);

  return iter && (iter == end);
}

static void prv_handle_database_insert(struct pbl_pp_session *session, const uint8_t *data,
                                       uint32_t length, bool time64) {
  if (length < MIN_INSERT_LENGTH) {
    prv_send_response(session, prv_try_read_token(data, length), BLOB_DB_INVALID_DATA);
    return;
  }

  const uint8_t *iter = data;
  BlobDBToken token;
  BlobDBId db_id;

  // Read token and db_id
  iter = endpoint_private_read_token_db_id(iter, &token, &db_id);

  uint8_t key_size;
  const uint8_t *key_bytes;
  uint16_t value_size;
  const uint8_t *value_bytes;
  if (!prv_read_key_value(iter, data + length, &key_bytes, &key_size, &value_bytes, &value_size)) {
    prv_send_response(session, token, BLOB_DB_INVALID_DATA);
    return;
  }

  // perform action on database and return result
  int ret = time64 ? blob_db_insert(db_id, key_bytes, key_size, value_bytes, value_size)
                   : blob_db_insert_time32(db_id, key_bytes, key_size, value_bytes, value_size);
  prv_send_response(session, token, prv_interpret_db_ret_val(ret));
}

static void prv_handle_database_insert_with_timestamp(struct pbl_pp_session *session,
                                                      const uint8_t *data, uint32_t length,
                                                      bool time64) {
  if (length < (time64 ? MIN_INSERT_WITH_TIMESTAMP_64_LENGTH : MIN_INSERT_WITH_TIMESTAMP_LENGTH)) {
    prv_send_response(session, prv_try_read_token(data, length), BLOB_DB_INVALID_DATA);
    return;
  }

  const uint8_t *iter = data;
  BlobDBToken token;
  BlobDBId db_id;

  // Read token and db_id
  iter = endpoint_private_read_token_db_id(iter, &token, &db_id);

  // Read timestamp (little-endian)
  time_t timestamp;
  if (time64) {
    timestamp = (int64_t)pbl_get_le64(iter);
    iter += sizeof(int64_t);
  } else {
    timestamp = pbl_get_le32(iter);
    iter += sizeof(uint32_t);
  }

  uint8_t key_size;
  const uint8_t *key_bytes;
  uint16_t value_size;
  const uint8_t *value_bytes;
  if (!prv_read_key_value(iter, data + length, &key_bytes, &key_size, &value_bytes, &value_size)) {
    prv_send_response(session, token, BLOB_DB_INVALID_DATA);
    return;
  }

  // Only Settings BlobDB supports timestamped insert
  if (db_id != BlobDBIdSettings) {
    // Fall back to regular insert for other databases
    int ret = time64 ? blob_db_insert(db_id, key_bytes, key_size, value_bytes, value_size)
                     : blob_db_insert_time32(db_id, key_bytes, key_size, value_bytes, value_size);
    prv_send_response(session, token, prv_interpret_db_ret_val(ret));
    return;
  }

  // Use timestamped insert for Settings - will reject if watch data is newer
  int ret = settings_blob_db_insert_with_timestamp(key_bytes, key_size, value_bytes, value_size,
                                                   timestamp);
  // Unknown key: the phone keeps it for a later firmware that knows it.
  prv_send_response(session, token,
                    ret == -ENOTSUP ? BLOB_DB_DB_NOT_SUPPORTED : prv_interpret_db_ret_val(ret));
}

static void prv_handle_database_delete(struct pbl_pp_session *session, const uint8_t *data,
                                       uint32_t length) {
  if (length < MIN_DELETE_LENGTH) {
    prv_send_response(session, prv_try_read_token(data, length), BLOB_DB_INVALID_DATA);
    return;
  }

  const uint8_t *iter = data;
  BlobDBToken token;
  BlobDBId db_id;

  // Read token and db_id
  iter = endpoint_private_read_token_db_id(iter, &token, &db_id);

  // Read key length and key bytes
  uint8_t key_size;
  const uint8_t *key_bytes = nullptr;
  iter = prv_read_key_size(iter, data + length, &key_size);
  iter = prv_read_ptr(iter, data + length, &key_bytes, key_size);

  // If we read too many bytes or key_size is 0 or didn't read all the bytes
  if (!iter || (iter != (data + length))) {
    prv_send_response(session, token, BLOB_DB_INVALID_DATA);
    return;
  }

  // perform action on database and return result
  int ret = blob_db_delete(db_id, key_bytes, key_size);
  prv_send_response(session, token, prv_interpret_db_ret_val(ret));
}

static void prv_handle_database_clear(struct pbl_pp_session *session, const uint8_t *data,
                                      uint32_t length) {
  if (length < MIN_CLEAR_LENGTH) {
    prv_send_response(session, prv_try_read_token(data, length), BLOB_DB_INVALID_DATA);
    return;
  }

  BlobDBToken token;
  BlobDBId db_id;

  // Read token and db_id
  endpoint_private_read_token_db_id(data, &token, &db_id);

  // perform action on database and return result
  int ret = blob_db_flush(db_id);
  prv_send_response(session, token, prv_interpret_db_ret_val(ret));

  // Mark the device as faithful after successfully flushing
  if (ret == 0) {
    blob_db_set_faithful(true);
  }
}

static void prv_blob_db_msg_decode_and_handle(struct pbl_pp_session *session, BlobDBCommand cmd,
                                              const uint8_t *data, size_t data_length) {
  switch (cmd) {
    case BLOB_DB_COMMAND_INSERT:
      PBL_LOG_DBG("Got INSERT");
      prv_handle_database_insert(session, data, data_length, false /* time64 */);
      break;
    case BLOB_DB_COMMAND_INSERT_64:
      PBL_LOG_DBG("Got INSERT_64");
      prv_handle_database_insert(session, data, data_length, true /* time64 */);
      break;
    case BLOB_DB_COMMAND_DELETE:
      PBL_LOG_DBG("Got DELETE");
      prv_handle_database_delete(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_CLEAR:
      PBL_LOG_DBG("Got CLEAR");
      prv_handle_database_clear(session, data, data_length);
      break;
    case BLOB_DB_COMMAND_INSERT_WITH_TIMESTAMP:
      PBL_LOG_DBG("Got INSERT_WITH_TIMESTAMP");
      prv_handle_database_insert_with_timestamp(session, data, data_length, false /* time64 */);
      break;
    case BLOB_DB_COMMAND_INSERT_WITH_TIMESTAMP_64:
      PBL_LOG_DBG("Got INSERT_WITH_TIMESTAMP_64");
      prv_handle_database_insert_with_timestamp(session, data, data_length, true /* time64 */);
      break;
    // Commands not implemented.
    case BLOB_DB_COMMAND_READ:
    case BLOB_DB_COMMAND_UPDATE:
      PBL_LOG_ERR("BlobDB Command not implemented");
      [[fallthrough]];
    default:
      PBL_LOG_ERR("Invalid BlobDB message received, cmd is %u", cmd);
      prv_send_response(session, prv_try_read_token(data, data_length), BLOB_DB_INVALID_OPERATION);
      break;
  }
}

void blob_db_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                   size_t length) {
  PBL_ASSERT_TASK(PebbleTask_SysWorkq);

  PBL_LOG_HEXDUMP_DBG(data, length);

  // Each BlobDB message is required to have at least a Command and a Token
  static const uint8_t MIN_RAW_DATA_LEN = sizeof(BlobDBCommand) + sizeof(BlobDBToken);
  if (length < MIN_RAW_DATA_LEN) {
    PBL_LOG_ERR("Got a blob_db message that was too short, len: %zu", length);
    prv_send_response(session, 0, BLOB_DB_INVALID_DATA);
    return;
  }

  const BlobDBCommand cmd = *data;
  data += sizeof(BlobDBCommand); // fwd to message contents
  const size_t data_length = length - sizeof(BlobDBCommand);

  if (!s_bdb_accepting_messages) {
    prv_send_response(session, prv_try_read_token(data, length), BLOB_DB_TRY_LATER);
    return;
  }

  prv_blob_db_msg_decode_and_handle(session, cmd, data, data_length);
}

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_BLOB_DB, blob_db_protocol_msg_callback);

void blob_db_set_accepting_messages(bool enabled) {
  s_bdb_accepting_messages = enabled;
}
