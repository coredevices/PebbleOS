/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sched.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <pbl_test.h>
#include <sys/lock.h>

void __retarget_lock_init(_LOCK_T *lock);
void __retarget_lock_init_recursive(_LOCK_T *lock);
void __retarget_lock_close(_LOCK_T lock);
void __retarget_lock_close_recursive(_LOCK_T lock);
void __retarget_lock_acquire(_LOCK_T lock);
void __retarget_lock_acquire_recursive(_LOCK_T lock);
int __retarget_lock_try_acquire(_LOCK_T lock);
int __retarget_lock_try_acquire_recursive(_LOCK_T lock);
void __retarget_lock_release(_LOCK_T lock);
void __retarget_lock_release_recursive(_LOCK_T lock);

FAKE_VOID_FUNC(pbl_mutex_init, struct pbl_mutex *);
FAKE_VOID_FUNC(pbl_mutex_deinit, struct pbl_mutex *);
FAKE_VALUE_FUNC(int, pbl_mutex_lock_lr, struct pbl_mutex *, pbl_timeout_t, uintptr_t);
FAKE_VOID_FUNC(pbl_mutex_unlock, struct pbl_mutex *);
FAKE_VALUE_FUNC(bool, pbl_in_isr);
FAKE_VALUE_FUNC(bool, pbl_irq_is_locked);
FAKE_VALUE_FUNC(bool, pbl_kernel_is_running);
FAKE_VALUE_FUNC(bool, pbl_sched_is_locked);

#define FAKES(FAKE)           \
  FAKE(pbl_mutex_init)        \
  FAKE(pbl_mutex_deinit)      \
  FAKE(pbl_mutex_lock_lr)     \
  FAKE(pbl_mutex_unlock)      \
  FAKE(pbl_in_isr)            \
  FAKE(pbl_irq_is_locked)     \
  FAKE(pbl_kernel_is_running) \
  FAKE(pbl_sched_is_locked)

static int s_irq_depth;
static int s_irq_locks;

void pbl_irq_lock(void) {
  s_irq_depth++;
  s_irq_locks++;
}

void pbl_irq_unlock(void) {
  pbl_test_assert(s_irq_depth > 0);
  s_irq_depth--;
}

static _LOCK_T s_locks[CONFIG_LIBC_LOCKS + 1];

PBL_TEST_SETUP(libc_lock) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  pbl_kernel_is_running_fake.return_val = true;
  s_irq_depth = 0;
  s_irq_locks = 0;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_locks); i++) {
    s_locks[i] = nullptr;
  }
}

PBL_TEST_TEARDOWN(libc_lock) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_locks); i++) {
    __retarget_lock_close(s_locks[i]);
  }
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(libc_lock, pool) {
  for (size_t i = 0; i < CONFIG_LIBC_LOCKS; i++) {
    __retarget_lock_init(&s_locks[i]);
    pbl_test_assert(s_locks[i] != nullptr);
    pbl_test_assert_ptr_eq(pbl_mutex_init_fake.arg0_history[i], (struct pbl_mutex *)s_locks[i]);
    for (size_t j = 0; j < i; j++) {
      pbl_test_assert(s_locks[i] != s_locks[j]);
    }
  }
  pbl_test_assert_eq(s_irq_locks, CONFIG_LIBC_LOCKS);

  // Streams beyond the pool go unlocked.
  s_locks[CONFIG_LIBC_LOCKS] = (_LOCK_T)&s_locks;
  __retarget_lock_init_recursive(&s_locks[CONFIG_LIBC_LOCKS]);
  pbl_test_assert_ptr_eq(s_locks[CONFIG_LIBC_LOCKS], nullptr);
  pbl_test_assert_eq(pbl_mutex_init_fake.call_count, CONFIG_LIBC_LOCKS);
}

PBL_TEST(libc_lock, close_frees_the_slot) {
  _LOCK_T freed;

  for (size_t i = 0; i < CONFIG_LIBC_LOCKS; i++) {
    __retarget_lock_init(&s_locks[i]);
  }

  freed = s_locks[1];
  __retarget_lock_close_recursive(freed);
  s_locks[1] = nullptr;
  pbl_test_assert_eq(pbl_mutex_deinit_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_mutex_deinit_fake.arg0_val, (struct pbl_mutex *)freed);

  __retarget_lock_init(&s_locks[1]);
  pbl_test_assert_ptr_eq(s_locks[1], freed);

  // Closing what never got a lock does nothing.
  __retarget_lock_close(nullptr);
  pbl_test_assert_eq(pbl_mutex_deinit_fake.call_count, 1);
}

PBL_TEST(libc_lock, acquire_release) {
  __retarget_lock_init(&s_locks[0]);

  __retarget_lock_acquire(s_locks[0]);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_mutex_lock_lr_fake.arg0_val, (struct pbl_mutex *)s_locks[0]);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.arg1_val.ticks, PBL_FOREVER.ticks);

  __retarget_lock_acquire_recursive(s_locks[0]);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.call_count, 2);

  __retarget_lock_release(s_locks[0]);
  __retarget_lock_release_recursive(s_locks[0]);
  pbl_test_assert_eq(pbl_mutex_unlock_fake.call_count, 2);
  pbl_test_assert_ptr_eq(pbl_mutex_unlock_fake.arg0_val, (struct pbl_mutex *)s_locks[0]);
}

PBL_TEST(libc_lock, try_acquire) {
  __retarget_lock_init(&s_locks[0]);

  pbl_test_assert_eq(__retarget_lock_try_acquire(s_locks[0]), 0);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.arg1_val.ticks, PBL_NO_WAIT.ticks);

  pbl_mutex_lock_lr_fake.return_val = -EAGAIN;
  pbl_test_assert_eq(__retarget_lock_try_acquire_recursive(s_locks[0]), -1);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.call_count, 2);

  // Without a lock to take, it succeeds.
  pbl_test_assert_eq(__retarget_lock_try_acquire(nullptr), 0);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.call_count, 2);
}

static void prv_check_skipped(_LOCK_T lock) {
  __retarget_lock_acquire(lock);
  pbl_test_assert_eq(__retarget_lock_try_acquire(lock), 0);
  __retarget_lock_release(lock);
  pbl_test_assert_eq(pbl_mutex_lock_lr_fake.call_count, 0);
  pbl_test_assert_eq(pbl_mutex_unlock_fake.call_count, 0);
}

// Where blocking is not allowed, or before there are threads, locks are not taken.
PBL_TEST(libc_lock, skipped_where_it_cannot_block) {
  __retarget_lock_init(&s_locks[0]);

  prv_check_skipped(nullptr);

  pbl_in_isr_fake.return_val = true;
  prv_check_skipped(s_locks[0]);
  pbl_in_isr_fake.return_val = false;

  pbl_irq_is_locked_fake.return_val = true;
  prv_check_skipped(s_locks[0]);
  pbl_irq_is_locked_fake.return_val = false;

  pbl_kernel_is_running_fake.return_val = false;
  prv_check_skipped(s_locks[0]);
  pbl_kernel_is_running_fake.return_val = true;

  pbl_sched_is_locked_fake.return_val = true;
  prv_check_skipped(s_locks[0]);
}
