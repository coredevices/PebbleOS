/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/analytics/storage.h>

#include <pbl_test.h>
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
  pbl_test_assert_ptr_eq(session, s_dls_create_result);
  pbl_test_assert_eq(num_items, 1);
  s_dls_log_count++;
  return s_dls_log_result;
}

static const struct pbl_analytics_storage *prv_storage(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_storage, analytics_st, st) {
    return st;
  }
  pbl_test_fail("no storage");
  return nullptr;
}

PBL_TEST_SETUP(analytics_data_logging) {
  s_dls_create_count = 0;
  s_dls_create_result = nullptr;
  s_dls_create_item_size = 0;
  s_dls_log_count = 0;
  s_dls_log_result = DATA_LOGGING_SUCCESS;
}

PBL_TEST(analytics_data_logging, session_unavailable) {
  const struct pbl_analytics_storage *st = prv_storage();
  uint8_t record[8] = {};

  pbl_test_assert_eq(st->init(sizeof(record)), -ENOMEM);
  pbl_test_assert_eq(st->store(record, sizeof(record)), -ENODEV);
  pbl_test_assert_eq(s_dls_create_count, 1);
  pbl_test_assert_eq(s_dls_log_count, 0);
}

PBL_TEST(analytics_data_logging, logs_to_the_session) {
  static uint8_t s_session_storage;
  const struct pbl_analytics_storage *st = prv_storage();
  uint8_t record[8] = {};

  s_dls_create_result = (DataLoggingSession *)&s_session_storage;
  pbl_test_assert_eq(st->init(sizeof(record)), 0);
  pbl_test_assert_eq(s_dls_create_item_size, sizeof(record));

  pbl_test_assert_eq(st->store(record, sizeof(record)), 0);
  pbl_test_assert_eq(s_dls_log_count, 1);

  s_dls_log_result = DATA_LOGGING_BUSY;
  pbl_test_assert_eq(st->store(record, sizeof(record)), -EIO);
  pbl_test_assert_eq(s_dls_create_count, 1);
  pbl_test_assert_eq(s_dls_log_count, 2);
}
