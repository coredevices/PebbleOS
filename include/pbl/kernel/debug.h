/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/thread.h>

/**
 * @defgroup kernel_debug Introspection
 * @ingroup kernel
 * @brief Thread introspection for core dumps, fault handling, the task watchdog and telemetry.
 *
 * @code{.c}
 * static void prv_print(const struct pbl_thread_info *info, void *ctx) {
 *   printf("%s%s\n", info->name, info->current ? " (running)" : "");
 * }
 *
 * pbl_thread_foreach(prv_print, NULL);
 * @endcode
 * @{
 */

/** @brief Thread as seen by pbl_thread_foreach(). */
struct pbl_thread_info {
  /** Thread object. */
  struct pbl_thread *thread;
  /** Thread name. */
  const char *name;
  /** Identifier for debuggers; the address of the thread object. */
  uintptr_t id;
  /** The thread was running. */
  bool current;
};

/**
 * @brief Callback of pbl_thread_foreach().
 *
 * @param info Thread being visited, valid only during the call.
 * @param ctx Context given to pbl_thread_foreach().
 */
typedef void (*pbl_thread_info_fn)(const struct pbl_thread_info *info, void *ctx);

/**
 * @brief Visit every live thread.
 *
 * Takes no lock; safe to call from a fault handler.
 *
 * @param fn Called once per thread.
 * @param ctx Passed to @p fn.
 */
void pbl_thread_foreach(pbl_thread_info_fn fn, void *ctx);

/** @brief Registers of a thread that is not running, read from its saved context. */
struct pbl_thread_saved_regs {
  /** Program counter. */
  uintptr_t pc;
  /** Return address. */
  uintptr_t lr;
  /** The thread ran unprivileged. */
  bool unprivileged;
};

/**
 * @brief Read where a thread is: its saved PC and return address, and whether it ran unprivileged.
 *
 * Called from an ISR for the interrupted thread, it reads the live exception frame instead, so
 * the result is where that thread actually is.
 *
 * @param t Thread.
 * @param[out] regs Registers.
 */
void pbl_thread_saved_regs(const struct pbl_thread *t, struct pbl_thread_saved_regs *regs);

/**
 * @brief Get the ticks a thread has run for since it was created.
 *
 * @param t Thread; it may have ended.
 * @return Ticks, as in pbl_thread_stats::run_time.
 */
uint32_t pbl_thread_run_time(const struct pbl_thread *t);

/** @brief Stack bounds and usage of a thread. */
struct pbl_thread_stack_info {
  /** Lowest address of the stack. */
  uintptr_t start;
  /** Stack size in bytes. */
  size_t size;
  /** Bytes at the bottom of the stack never used since the thread was created. */
  size_t high_water;
};

/**
 * @brief Get the stack bounds and high-water mark of a thread.
 *
 * Scans the stack fill pattern, so the cost grows with the unused stack.
 *
 * @param t Thread.
 * @param[out] info Stack information.
 */
void pbl_thread_stack_info(const struct pbl_thread *t, struct pbl_thread_stack_info *info);

/**
 * @brief Get the free space of the stack in use: the current thread's, or the ISR stack in an
 * ISR and before the first thread starts.
 *
 * @return Bytes between the stack pointer and the lowest address of the stack.
 */
size_t pbl_stack_free(void);

/** @brief Run-time statistics of a thread. */
struct pbl_thread_stats {
  /** Thread object. */
  struct pbl_thread *thread;
  /** Thread name. */
  const char *name;
  /** Sequence number assigned when the thread was started. */
  uint32_t number;
  /** Time spent running, in ticks. */
  uint32_t run_time;
  /** Bytes of stack never used, see @ref pbl_thread_stack_info::high_water. */
  size_t stack_high_water;
  /** State at the time of the snapshot. */
  enum pbl_thread_state state;
};

/**
 * @brief Take a snapshot of the statistics of every live thread.
 *
 * Runs with interrupts locked.
 *
 * @param[out] out Array receiving the entries.
 * @param max Capacity of @p out; further threads are left out.
 * @param[out] total_run_time Uptime in ticks, the denominator of the run times; may be NULL.
 * @return Number of entries written.
 */
size_t pbl_thread_stats_snapshot(struct pbl_thread_stats *out, size_t max,
                                 uint32_t *total_run_time);

/**
 * @brief Count the live threads, including the idle thread.
 *
 * @return Number of threads.
 */
size_t pbl_thread_count(void);

#ifdef CONFIG_ARCH_HAS_DEBUGGER_DETECT
/**
 * @brief Check whether a debugger is attached.
 *
 * @return true from the moment a debugger enables halting debug until it
 *         detaches.
 */
bool pbl_debugger_attached(void);
#endif

/** @} */
