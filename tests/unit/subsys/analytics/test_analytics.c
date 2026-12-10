/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/analytics/storage.h>
#include <pbl/kernel/heap.h>
#include <pbl/util/build_id.h>
#include <pbl/util/byteorder.h>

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

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_metric, analytics_m);

PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(test_count);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(test_scaled, 10);
PBL_ANALYTICS_METRIC_DEFINE_TIMER(test_timer);
PBL_ANALYTICS_METRIC_DEFINE_STRING(test_name, 4);

#define HEADER_LEN (1U + 8U + BUILD_ID_EXPECTED_LEN)

static size_t prv_metric_len(const struct pbl_analytics_metric *m) {
  switch (m->type) {
    case PBL_ANALYTICS_TYPE_STRING:
      return m->len + 1U;
    case PBL_ANALYTICS_TYPE_SCALED_UNSIGNED:
    case PBL_ANALYTICS_TYPE_SCALED_SIGNED:
      return 6U;
    default:
      return 4U;
  }
}

static uint8_t s_record[512];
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
  memcpy(s_record, record, len);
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
  memset(s_record, 0, sizeof(s_record));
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
  size_t len = HEADER_LEN;

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_metric, analytics_m, m) {
    len += prv_metric_len(m);
  }

  cl_assert_equal_i(s_init_count, 1);
  cl_assert_equal_i(s_init_len, len);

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

static const uint8_t *prv_field(const struct pbl_analytics_metric *metric) {
  const uint8_t *field = &s_record[HEADER_LEN];

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_metric, analytics_m, m) {
    if (m == metric) {
      return field;
    }
    field += prv_metric_len(m);
  }

  cl_fail("metric not found");
  return nullptr;
}

void test_analytics__record_carries_the_metrics(void) {
  PBL_ANALYTICS_ADD(test_count, 2);
  PBL_ANALYTICS_ADD(test_count, 3);
  PBL_ANALYTICS_SET_SIGNED(test_scaled, -15);
  PBL_ANALYTICS_SET_STRING(test_name, "abcdef");

  prv_heartbeat();

  cl_assert_equal_i(s_record[0], 4);
  cl_assert_equal_i(pbl_get_le32(prv_field(PBL_ANALYTICS_KEY(test_count))), 5);

  const uint8_t *scaled = prv_field(PBL_ANALYTICS_KEY(test_scaled));
  cl_assert_equal_i((int32_t)pbl_get_le32(scaled), -15);
  cl_assert_equal_i(pbl_get_le16(&scaled[4]), 10);

  cl_assert_equal_s((const char *)prv_field(PBL_ANALYTICS_KEY(test_name)), "abcd");
}

void test_analytics__heartbeat_resets_the_metrics(void) {
  PBL_ANALYTICS_ADD(test_count, 7);
  PBL_ANALYTICS_SET_STRING(test_name, "ab");
  prv_heartbeat();

  prv_heartbeat();

  cl_assert_equal_i(pbl_get_le32(prv_field(PBL_ANALYTICS_KEY(test_count))), 0);
  cl_assert_equal_s((const char *)prv_field(PBL_ANALYTICS_KEY(test_name)), "");
}

void test_analytics__rejects_foreign_keys_and_wrong_types(void) {
  struct pbl_analytics_metric bogus = *PBL_ANALYTICS_KEY(test_count);

  sys_pbl_analytics_add(&bogus, 1);
  sys_pbl_analytics_add(
      (const struct pbl_analytics_metric *)((uintptr_t)PBL_ANALYTICS_KEY(test_count) + 1U), 1);
  sys_pbl_analytics_add(PBL_ANALYTICS_KEY(test_name), 1);
  sys_pbl_analytics_add(PBL_ANALYTICS_KEY(test_timer), 1);
  sys_pbl_analytics_timer_start(PBL_ANALYTICS_KEY(test_count));
  sys_pbl_analytics_set_string(PBL_ANALYTICS_KEY(test_count), "x");

  prv_heartbeat();

  cl_assert_equal_i(pbl_get_le32(prv_field(PBL_ANALYTICS_KEY(test_count))), 0);
  cl_assert_equal_s((const char *)prv_field(PBL_ANALYTICS_KEY(test_name)), "");
  cl_assert_equal_i(pbl_get_le32(prv_field(PBL_ANALYTICS_KEY(test_timer))), 0);
}
