/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/heap.h>
#include <pbl/services/data_logging/data_logging_service.h>
#include <pbl/util/build_id.h>

#include <clar.h>
#include <fake_sys_work.h>
#include <fake_work.h>

const ElfExternalNote TINTIN_BUILD_ID = {
  .name_length = 4,
  .data_length = BUILD_ID_EXPECTED_LEN,
  .type = 3,
};

size_t pbl_heap_min_headroom(const struct pbl_heap *heap) {
  return 0;
}

void pbl_heap_reset_high_water_mark(struct pbl_heap *heap) {
}

void pbl_heap_stats(struct pbl_heap *heap, unsigned int *used, unsigned int *free,
                    unsigned int *max_free) {
  *used = 0;
  *free = 0;
  *max_free = 0;
}

static int s_dls_create_count;
static DataLoggingSession *s_dls_create_result;
static int s_dls_log_count;
static int s_collect_a_count;
static int s_collect_b_count;
static int s_collected_before_log;

DataLoggingSession *dls_create(uint32_t tag, DataLoggingItemType item_type, uint16_t item_size,
                               bool buffered, bool resume, const Uuid *uuid) {
  s_dls_create_count++;
  return s_dls_create_result;
}

DataLoggingResult dls_log(DataLoggingSession *session, const void *data, uint32_t num_items) {
  cl_assert_equal_p(session, s_dls_create_result);
  s_dls_log_count++;
  s_collected_before_log = s_collect_a_count + s_collect_b_count;
  return DATA_LOGGING_SUCCESS;
}

static void prv_collect_a(void) {
  s_collect_a_count++;
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_a);

static void prv_collect_b(void) {
  s_collect_b_count++;
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_b);

static uint8_t s_session_storage;

void test_analytics__initialize(void) {
  s_dls_create_count = 0;
  s_dls_create_result = (DataLoggingSession *)&s_session_storage;
  s_dls_log_count = 0;
  s_collect_a_count = 0;
  s_collect_b_count = 0;
  s_collected_before_log = 0;
  fake_work_cleanup();
  fake_sys_work_callbacks_cleanup();
  pbl_analytics_init();
}

static void prv_heartbeat(void) {
  fake_work_fire(fake_work_get_next());
  fake_sys_work_callbacks_invoke_pending();
}

void test_analytics__collectors_run_before_each_heartbeat(void) {
  for (int i = 1; i <= 2; i++) {
    prv_heartbeat();

    cl_assert_equal_i(s_dls_log_count, i);
    cl_assert_equal_i(s_collect_a_count, i);
    cl_assert_equal_i(s_collect_b_count, i);
    cl_assert_equal_i(s_collected_before_log, 2 * i);
  }
}

void test_analytics__session_unavailable_retries_next_heartbeat(void) {
  s_dls_create_result = nullptr;
  prv_heartbeat();
  cl_assert_equal_i(s_dls_create_count, 1);
  cl_assert_equal_i(s_dls_log_count, 0);

  s_dls_create_result = (DataLoggingSession *)&s_session_storage;
  prv_heartbeat();
  cl_assert_equal_i(s_dls_create_count, 2);
  cl_assert_equal_i(s_dls_log_count, 1);

  prv_heartbeat();
  cl_assert_equal_i(s_dls_create_count, 2);
  cl_assert_equal_i(s_dls_log_count, 2);
}
