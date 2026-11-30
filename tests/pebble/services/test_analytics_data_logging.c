/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/analytics/storage.h>

#include <clar.h>
#include <pebble/services/data_logging/data_logging_service.h>

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_storage, analytics_st);

static int s_dls_create_count;
static DataLoggingSession *s_dls_create_result;
static uint16_t s_dls_create_item_size;
static int s_dls_log_count;
static DataLoggingResult s_dls_log_result;

DataLoggingSession *dls_create(uint32_t tag, DataLoggingItemType item_type, uint16_t item_size,
                               bool buffered, bool resume, const Uuid *uuid) {
  s_dls_create_count++;
  s_dls_create_item_size = item_size;
  return s_dls_create_result;
}

DataLoggingResult dls_log(DataLoggingSession *session, const void *data, uint32_t num_items) {
  cl_assert_equal_p(session, s_dls_create_result);
  cl_assert_equal_i(num_items, 1);
  s_dls_log_count++;
  return s_dls_log_result;
}

static const struct pbl_analytics_storage *prv_storage(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_storage, analytics_st, st) {
    return st;
  }
  cl_fail("no storage");
  return nullptr;
}

void test_analytics_data_logging__initialize(void) {
  s_dls_create_count = 0;
  s_dls_create_result = nullptr;
  s_dls_create_item_size = 0;
  s_dls_log_count = 0;
  s_dls_log_result = DATA_LOGGING_SUCCESS;
}

void test_analytics_data_logging__session_unavailable(void) {
  const struct pbl_analytics_storage *st = prv_storage();
  uint8_t record[8] = {};

  cl_assert_equal_i(st->init(sizeof(record)), -ENOMEM);
  cl_assert_equal_i(st->store(record, sizeof(record)), -ENODEV);
  cl_assert_equal_i(s_dls_create_count, 1);
  cl_assert_equal_i(s_dls_log_count, 0);
}

void test_analytics_data_logging__logs_to_the_session(void) {
  static uint8_t s_session_storage;
  const struct pbl_analytics_storage *st = prv_storage();
  uint8_t record[8] = {};

  s_dls_create_result = (DataLoggingSession *)&s_session_storage;
  cl_assert_equal_i(st->init(sizeof(record)), 0);
  cl_assert_equal_i(s_dls_create_item_size, sizeof(record));

  cl_assert_equal_i(st->store(record, sizeof(record)), 0);
  cl_assert_equal_i(s_dls_log_count, 1);

  s_dls_log_result = DATA_LOGGING_BUSY;
  cl_assert_equal_i(st->store(record, sizeof(record)), -EIO);
  cl_assert_equal_i(s_dls_create_count, 1);
  cl_assert_equal_i(s_dls_log_count, 2);
}
