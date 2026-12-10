/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/analytics/analytics.h>
#include <pbl/analytics/storage.h>
#include <pbl/kernel/heap.h>
#include <pbl/util/build_id.h>

#include <clar.h>
#include <fake_sys_work.h>
#include <fake_work.h>

const ElfExternalNote TINTIN_BUILD_ID = {
  .name_length = BUILD_ID_NAME_EXPECTED_LEN,
  .data_length = BUILD_ID_EXPECTED_LEN,
  .type = 3,
  .data = {'G', 'N', 'U', '\0', 1,  2,  3,  4,  5,  6,  7,  8,
           9,   10,  11,  12,   13, 14, 15, 16, 17, 18, 19, 20},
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

static int s_init_count;
static size_t s_init_len;
static int s_store_count;
static int s_store_result;
static size_t s_store_len;
static int s_collect_a_count;
static int s_collect_b_count;
static int s_collected_before_store;

static int prv_init(size_t len) {
  s_init_count++;
  s_init_len = len;
  return 0;
}

static int prv_store(const void *record, size_t len) {
  s_store_count++;
  s_store_len = len;
  s_collected_before_store = s_collect_a_count + s_collect_b_count;
  return s_store_result;
}
PBL_ANALYTICS_STORAGE_DEFINE(test, prv_init, prv_store);

static void prv_collect_a(void) {
  s_collect_a_count++;
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_a);

static void prv_collect_b(void) {
  s_collect_b_count++;
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_b);

void test_analytics__initialize(void) {
  s_init_count = 0;
  s_init_len = 0;
  s_store_count = 0;
  s_store_result = 0;
  s_store_len = 0;
  s_collect_a_count = 0;
  s_collect_b_count = 0;
  s_collected_before_store = 0;
  fake_work_cleanup();
  fake_sys_work_callbacks_cleanup();
  pbl_analytics_init();
  fake_sys_work_callbacks_invoke_pending();
}

static void prv_heartbeat(void) {
  fake_work_fire(fake_work_get_next());
  fake_sys_work_callbacks_invoke_pending();
}

void test_analytics__init_gives_storages_the_record_length(void) {
  cl_assert_equal_i(s_init_count, 1);
  cl_assert(s_init_len > 0);

  prv_heartbeat();

  cl_assert_equal_i(s_init_count, 1);
  cl_assert_equal_i(s_store_len, s_init_len);
}

void test_analytics__collectors_run_before_each_heartbeat(void) {
  for (int i = 1; i <= 2; i++) {
    prv_heartbeat();

    cl_assert_equal_i(s_store_count, i);
    cl_assert_equal_i(s_collect_a_count, i);
    cl_assert_equal_i(s_collect_b_count, i);
    cl_assert_equal_i(s_collected_before_store, 2 * i);
  }
}

void test_analytics__store_failure_keeps_heartbeats_going(void) {
  s_store_result = -EIO;
  prv_heartbeat();
  prv_heartbeat();

  cl_assert_equal_i(s_store_count, 2);
}
