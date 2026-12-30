/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_mutex.h>
#include <pbl_test.h>

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(fake_mutex) {
}

PBL_TEST_TEARDOWN(fake_mutex) {
  const bool assert_all_unlocked = false;
  fake_mutex_reset(assert_all_unlocked);
}

// Tests
////////////////////////////////////

PBL_TEST(fake_mutex, normal_mutex) {
  struct pbl_mutex mutex;
  pbl_mutex_init(&mutex);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_unlock(&mutex);
  pbl_test_assert(fake_mutex_all_unlocked());
}

PBL_TEST(fake_mutex, leave_unlocked) {
  struct pbl_mutex mutex;
  pbl_mutex_init(&mutex);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_test_assert(!fake_mutex_all_unlocked());
}

PBL_TEST(fake_mutex, double_unlock) {
  fake_mutex_set_should_assert(false);

  struct pbl_mutex mutex;
  pbl_mutex_init(&mutex);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_unlock(&mutex);
  pbl_mutex_unlock(&mutex);
  pbl_test_assert(fake_mutex_get_assert_triggered());
}

PBL_TEST(fake_mutex, recursive) {
  struct pbl_mutex mutex;
  pbl_mutex_init(&mutex);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_unlock(&mutex);
  pbl_mutex_unlock(&mutex);
  pbl_mutex_unlock(&mutex);
  pbl_test_assert(fake_mutex_all_unlocked());
}

PBL_TEST(fake_mutex, recursive_mismatched_counts) {
  struct pbl_mutex mutex;
  pbl_mutex_init(&mutex);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_lock(&mutex, PBL_FOREVER);
  pbl_mutex_unlock(&mutex);
  pbl_test_assert(!fake_mutex_all_unlocked());
}

PBL_TEST(fake_mutex, defined_without_init) {
  static PBL_MUTEX_DEFINE(s_mutex);
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  pbl_test_assert(pbl_mutex_is_owner(&s_mutex));
  pbl_mutex_unlock(&s_mutex);
  pbl_test_assert(fake_mutex_all_unlocked());
}
