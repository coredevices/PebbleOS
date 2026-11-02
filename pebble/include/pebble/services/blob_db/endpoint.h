/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "endpoint_private.h"

#include <pbl/pp/session.h>

/**
 * @defgroup services_blob_db_endpoint Endpoint
 * @ingroup services_blob_db
 * @brief Messages sent by the watch on the BlobDB sync endpoint.
 *
 * WRITE and WRITEBACK go to the session given; the others to the system session, and are dropped
 * when none is connected.
 * @{
 */

/**
 * @brief Send a WRITE message for a record.
 *
 * @param session Session to the phone, whose capabilities @p time64 was read from.
 * @param db_id Database.
 * @param last_updated Modification time of the record.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param val Value data, in the layout given by @p time64.
 * @param val_len Length of @p val in bytes.
 * @param time64 The phone has the time64 capability: send WRITE_64.
 * @return Token of the message.
 */
BlobDBToken blob_db_endpoint_send_write(struct pbl_pp_session *session, BlobDBId db_id,
                                        time_t last_updated, const void *key, int key_len,
                                        const void *val, int val_len, bool time64);

/**
 * @brief Send a WRITEBACK message for a record.
 *
 * @param session Session to the phone, whose capabilities @p time64 was read from.
 * @param db_id Database.
 * @param last_updated Modification time of the record.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param val Value data, in the layout given by @p time64.
 * @param val_len Length of @p val in bytes.
 * @param time64 The phone has the time64 capability: send WRITEBACK_64.
 * @return Token of the message.
 */
BlobDBToken blob_db_endpoint_send_writeback(struct pbl_pp_session *session, BlobDBId db_id,
                                            time_t last_updated, const void *key, int key_len,
                                            const void *val, int val_len, bool time64);

/**
 * @brief Send a SYNC_DONE message for a database.
 *
 * @param db_id Database.
 */
void blob_db_endpoint_send_sync_done(BlobDBId db_id);

/** @} */
