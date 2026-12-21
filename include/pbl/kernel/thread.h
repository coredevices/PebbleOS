/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/mpu.h>
#include <pbl/kernel/types.h>

/**
 * @defgroup kernel_thread Threads
 * @ingroup kernel
 * @brief Thread creation, lifecycle and per-thread state.
 *
 * Threads are scheduled by fixed priority, highest first; threads of equal priority round-robin
 * on every tick and on pbl_thread_yield(). The thread struct and its stack are owned by the
 * caller and must outlive the thread. Returning from the entry function ends the thread, after
 * which the struct may be reused for a new one.
 *
 * @code{.c}
 * PBL_THREAD_STACK_DEFINE(s_worker_stack, 1024);
 * static struct pbl_thread s_worker;
 *
 * static void prv_worker(void *arg) {
 *   for (;;) {
 *     do_work(arg);
 *     pbl_thread_sleep(PBL_MSEC(500));
 *   }
 * }
 *
 * void worker_start(void) {
 *   const struct pbl_thread_attr attr = {
 *     .name = "Worker",
 *     .entry = prv_worker,
 *     .prio = 2,
 *     .privileged = true,
 *     .stack = s_worker_stack,
 *     .stack_size = sizeof(s_worker_stack),
 *   };
 *   pbl_thread_create(&s_worker, &attr);
 * }
 * @endcode
 * @{
 */

/** @brief Size of a thread name, including the terminating NUL. */
#define PBL_THREAD_NAME_LEN 16
/** @brief Number of MPU regions a thread can bring, on top of its stack guards. */
#define PBL_THREAD_MAX_MEM_REGIONS 2U

/**
 * @brief Thread entry function.
 *
 * @param arg Argument given in @ref pbl_thread_attr::arg.
 */
typedef void (*pbl_thread_entry_t)(void *arg);

/** @brief Thread state. */
enum pbl_thread_state {
  /** Runnable, waiting for the CPU. */
  PBL_THREAD_READY,
  /** Currently executing. */
  PBL_THREAD_RUNNING,
  /** Waiting on an object or sleeping. */
  PBL_THREAD_BLOCKED,
  /** Stopped by pbl_thread_suspend() until pbl_thread_resume(). */
  PBL_THREAD_SUSPENDED,
  /** Ended or aborted; the struct may be reused. */
  PBL_THREAD_DEAD,
};

/** @brief Thread creation attributes. */
struct pbl_work_pool;

struct pbl_thread_attr {
  /** Name, truncated to @ref PBL_THREAD_NAME_LEN - 1 characters. */
  const char *name;
  /** Entry function. */
  pbl_thread_entry_t entry;
  /** Argument passed to @ref entry. */
  void *arg;
  /** Priority, @ref PBL_PRIO_IDLE to @ref PBL_PRIO_MAX. */
  pbl_prio_t prio;
  /**
   * Run in privileged mode; unprivileged threads are confined by the MPU. Without
   * @c CONFIG_USERSPACE every thread runs privileged.
   */
  bool privileged;
  /**
   * The thread only uses @ref stack unprivileged once it has started, with nothing it can write
   * below the stack, so it takes the smaller @c CONFIG_KERNEL_USER_STACK_GUARD_SIZE guard.
   */
  bool user_stack;
  /**
   * Lowest address of the stack buffer, aligned to its guard size; the caller owns the memory. The
   * guard takes the bottom of it.
   */
  void *stack;
  /** Stack buffer size in bytes, guard included; the rest must be at least 128. */
  size_t stack_size;
  /**
   * MPU regions switched in with the thread, which only need to be valid during
   * pbl_thread_create(). NULL entries take the default region.
   */
  const struct pbl_mpu_region *regions[PBL_THREAD_MAX_MEM_REGIONS];
  /**
   * Slots for the thread's calls to the background system work queue, which it waits for when
   * they are all taken, or NULL to share the system's. Keeps a thread that floods the queue, such
   * as an app's, from taking the slots the system needs.
   */
  struct pbl_work_pool *work_pool;
#ifdef CONFIG_USERSPACE
  /**
   * Memory the thread's syscalls may read and write, [user_start, user_end); empty for none. The
   * thread's stack must sit at its bottom.
   */
  uintptr_t user_start;
  /** End of the thread's syscall-accessible memory. */
  uintptr_t user_end;
  /**
   * Privileged stack the thread's syscalls run on, or NULL to run them on its own stack. Lowest
   * address of the buffer, aligned to @c CONFIG_KERNEL_STACK_GUARD_SIZE; the guard takes the bottom
   * of it.
   */
  void *syscall_stack;
  /** Size of the @ref syscall_stack buffer in bytes, guard included. */
  size_t syscall_stack_size;
#endif
};

/**
 * @brief Thread object.
 *
 * Caller-owned; set up by pbl_thread_create(). Read fields through the accessor functions.
 */
struct pbl_thread {
  /** Backend state; first, the arch code relies on its offset. */
  struct pbl_thread_backend backend;
  /** Unique per creation, never 0. */
  uint32_t id;
  /** NUL-terminated name. */
  char name[PBL_THREAD_NAME_LEN];
  /** Effective priority, including any boost inherited through a mutex. */
  pbl_prio_t prio;
  /** Runs in privileged mode. */
  bool privileged;
  /** Lowest address of the usable stack, above the guard. */
  void *stack;
  /** Usable stack size in bytes. */
  size_t stack_size;
  /** Size in bytes of the guard below @ref stack. */
  size_t stack_guard_size;
  /** Created with regions of its own, so the defaults leave it alone. */
  bool own_regions;
  /** Thread-local pointer slots, see pbl_thread_tls_get(). */
  void *tls[CONFIG_KERNEL_THREAD_TLS_SLOTS];
  /** Slots for its system work queue calls, see @ref pbl_thread_attr. */
  struct pbl_work_pool *work_pool;
#ifdef CONFIG_USERSPACE
  /** Start of the syscall-accessible memory. */
  uintptr_t user_start;
  /** End of the syscall-accessible memory. */
  uintptr_t user_end;
  /** Privileged syscall stack, or NULL. */
  void *syscall_stack;
  /** Size of the syscall stack in bytes. */
  size_t syscall_stack_size;
#endif
};

/**
 * @brief Define a kernel stack, with room for its guard.
 *
 * A stack only privileged code runs on, other than the stack of a thread: e.g. the stack a
 * thread's system calls run on, or the stack of a fault handler. Expands to a @c static array,
 * zeroed at boot, with the guard at the bottom. Stacks are placed together, in the RAM only the
 * CPU reaches if there is one: no DMA reaches them.
 *
 * @param name Name of the stack array.
 * @param size Usable stack size in bytes.
 */
#define PBL_KERNEL_STACK_DEFINE(name, size)                                           \
  static uint8_t name[(size) + CONFIG_KERNEL_STACK_GUARD_SIZE] PBL_SECTION(".stacks") \
      PBL_ALIGNED(CONFIG_KERNEL_STACK_ALIGN)

/**
 * @brief Usable part of a stack defined with @ref PBL_KERNEL_STACK_DEFINE, above its guard.
 *
 * @param name Name of the stack array.
 */
#define PBL_KERNEL_STACK_BUFFER(name) (&(name)[CONFIG_KERNEL_STACK_GUARD_SIZE])

/**
 * @brief Usable size of a stack defined with @ref PBL_KERNEL_STACK_DEFINE, in bytes.
 *
 * @param name Name of the stack array.
 */
#define PBL_KERNEL_STACK_SIZEOF(name) (sizeof(name) - CONFIG_KERNEL_STACK_GUARD_SIZE)

/**
 * @brief Define a thread stack, with room for its guard.
 *
 * Placed as a kernel stack, see @ref PBL_KERNEL_STACK_DEFINE. Pass it and its @c sizeof to
 * pbl_thread_create() through @ref pbl_thread_attr.
 *
 * @param name Name of the stack array.
 * @param size Usable stack size in bytes.
 */
#define PBL_THREAD_STACK_DEFINE(name, size) PBL_KERNEL_STACK_DEFINE(name, size)

/**
 * @brief Create and start a thread.
 *
 * The stack is filled with a pattern for high-water tracking. The new thread runs as soon as it
 * is the highest priority runnable thread, possibly before this call returns. Returning from the
 * entry function ends the thread. Asserts if @p t still holds a live thread.
 *
 * @param[out] t Thread object, caller-owned.
 * @param attr Creation attributes; only read during the call.
 * @return 0.
 */
int pbl_thread_create(struct pbl_thread *t, const struct pbl_thread_attr *attr);
/**
 * @brief End a thread.
 *
 * Mutexes it holds are not released.
 *
 * @param t Thread to end, or NULL for the calling thread, in which case this does not return.
 */
void pbl_thread_abort(struct pbl_thread *t);
/**
 * @brief Stop scheduling a thread until pbl_thread_resume().
 *
 * A thread suspended while blocked sees the blocking call fail with @c -EINTR once resumed.
 * Has no effect on a suspended or dead thread.
 *
 * @param t Thread to suspend, or NULL for the calling thread.
 */
void pbl_thread_suspend(struct pbl_thread *t);
/**
 * @brief Make a suspended thread runnable again.
 *
 * Has no effect if @p t is not suspended.
 *
 * @param t Thread to resume.
 */
void pbl_thread_resume(struct pbl_thread *t);
/** @brief Let other ready threads of the same priority run. */
void pbl_thread_yield(void);
/**
 * @brief Block the calling thread for a while.
 *
 * @param timeout Time to sleep; @ref PBL_NO_WAIT yields instead.
 */
void pbl_thread_sleep(pbl_timeout_t timeout);

/**
 * @brief Get the calling thread.
 *
 * Callable from unprivileged code.
 *
 * @return The running thread, or the interrupted thread when called from an ISR.
 */
struct pbl_thread *pbl_thread_current(void);
/**
 * @brief Get the kernel's idle thread.
 *
 * @return The idle thread, which runs at @ref PBL_PRIO_IDLE when nothing else is runnable.
 */
struct pbl_thread *pbl_thread_idle(void);

/**
 * @brief Change the base priority of a thread.
 *
 * A priority boost inherited through a mutex is kept until the mutex is released.
 *
 * @param t Thread.
 * @param prio New priority, at most @ref PBL_PRIO_MAX.
 */
void pbl_thread_prio_set(struct pbl_thread *t, pbl_prio_t prio);
/**
 * @brief Get the base priority of a thread.
 *
 * @param t Thread.
 * @return Priority set at creation or by pbl_thread_prio_set(), without inherited boosts.
 */
pbl_prio_t pbl_thread_prio_get(const struct pbl_thread *t);
/**
 * @brief Get the state of a thread.
 *
 * @param t Thread.
 * @return Current state.
 */
enum pbl_thread_state pbl_thread_state(const struct pbl_thread *t);

/**
 * @brief Get the name of a thread.
 *
 * @param t Thread.
 * @return NUL-terminated name, owned by @p t.
 */
static inline const char *pbl_thread_name(const struct pbl_thread *t) {
  return t->name;
}

/**
 * @brief Get the creation ID of a thread.
 *
 * Distinguishes successive threads created in the same struct.
 *
 * @param t Thread.
 * @return ID, unique per creation and never 0.
 */
static inline uint32_t pbl_thread_id(const struct pbl_thread *t) {
  return t->id;
}

/**
 * @brief Set the regions of threads that do not specify their own.
 *
 * Threads that already exist get them too, the caller when it is next switched in.
 *
 * @param regions Array of @ref PBL_THREAD_MAX_MEM_REGIONS regions, which must stay valid; NULL
 *                entries leave the slot empty.
 */
void pbl_thread_regions_default_set(const struct pbl_mpu_region *const *regions);

/**
 * @brief Read a thread-local pointer slot.
 *
 * @param t Thread.
 * @param slot Slot index, below @c CONFIG_KERNEL_THREAD_TLS_SLOTS.
 * @return Stored pointer, NULL if never set.
 */
static inline void *pbl_thread_tls_get(const struct pbl_thread *t, unsigned int slot) {
  return t->tls[slot];
}
/**
 * @brief Write a thread-local pointer slot.
 *
 * @param t Thread.
 * @param slot Slot index, below @c CONFIG_KERNEL_THREAD_TLS_SLOTS.
 * @param v Pointer to store.
 */
static inline void pbl_thread_tls_set(struct pbl_thread *t, unsigned int slot, void *v) {
  t->tls[slot] = v;
}

/**
 * @brief Handle a thread that overran its stack.
 *
 * Implemented by the application.
 *
 * @param t Thread that overflowed.
 * @param name Its name.
 */
void pbl_thread_stack_overflow(struct pbl_thread *t, const char *name);

/** @} */
