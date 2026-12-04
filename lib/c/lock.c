/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sched.h>

#include <sys/lock.h>

struct __lock {
  struct pbl_mutex mutex;
};

#ifdef CONFIG_LIBC_PICOLIBC
struct __lock __lock___libc_recursive_mutex = {PBL_MUTEX_INITIALIZER};
#else
struct __lock __lock___arc4random_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___at_quick_exit_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___atexit_recursive_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___dd_hash_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___env_recursive_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___malloc_recursive_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___sfp_recursive_mutex = {PBL_MUTEX_INITIALIZER};
struct __lock __lock___tz_mutex = {PBL_MUTEX_INITIALIZER};
#endif

// The locks the C library creates, one per stream it locks, and which of them are taken
static struct __lock s_locks[CONFIG_LIBC_LOCKS];
static uint32_t s_locks_taken;

static_assert(CONFIG_LIBC_LOCKS <= 32);

static bool prv_can_lock(_LOCK_T lock) {
  return lock != nullptr && !(pbl_in_isr() || pbl_irq_is_locked() || !pbl_kernel_is_running() ||
                              pbl_sched_is_locked());
}

// A stream beyond the pool goes unlocked
void __retarget_lock_init(_LOCK_T *lock) {
  *lock = nullptr;

  pbl_irq_lock();
  for (uint32_t i = 0U; i < CONFIG_LIBC_LOCKS; i++) {
    if ((s_locks_taken & (1U << i)) == 0U) {
      s_locks_taken |= 1U << i;
      *lock = &s_locks[i];
      break;
    }
  }
  pbl_irq_unlock();

  if (*lock != nullptr) {
    pbl_mutex_init(&(*lock)->mutex);
  }
}

void __retarget_lock_init_recursive(_LOCK_T *lock) {
  __retarget_lock_init(lock);
}

void __retarget_lock_close(_LOCK_T lock) {
  if (lock == nullptr) {
    return;
  }

  pbl_mutex_deinit(&lock->mutex);
  pbl_irq_lock();
  s_locks_taken &= ~(1U << (uint32_t)(lock - s_locks));
  pbl_irq_unlock();
}

void __retarget_lock_close_recursive(_LOCK_T lock) {
  __retarget_lock_close(lock);
}

void __retarget_lock_acquire(_LOCK_T lock) {
  if (prv_can_lock(lock)) {
    pbl_mutex_lock(&lock->mutex, PBL_FOREVER);
  }
}

void __retarget_lock_acquire_recursive(_LOCK_T lock) {
  __retarget_lock_acquire(lock);
}

int __retarget_lock_try_acquire(_LOCK_T lock) {
  if (!prv_can_lock(lock)) {
    return 0;
  }

  return pbl_mutex_lock(&lock->mutex, PBL_NO_WAIT) == 0 ? 0 : -1;
}

int __retarget_lock_try_acquire_recursive(_LOCK_T lock) {
  return __retarget_lock_try_acquire(lock);
}

void __retarget_lock_release(_LOCK_T lock) {
  if (prv_can_lock(lock)) {
    pbl_mutex_unlock(&lock->mutex);
  }
}

void __retarget_lock_release_recursive(_LOCK_T lock) {
  __retarget_lock_release(lock);
}
