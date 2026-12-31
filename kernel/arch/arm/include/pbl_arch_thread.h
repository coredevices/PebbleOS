/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

struct pbl_thread;

extern struct pbl_thread *pbl_cur;

#ifdef CONFIG_USERSPACE
//! What unprivileged code, which cannot read pbl_cur, takes for it: the last thread that ran
//! unprivileged.
extern struct pbl_thread *arch_cur_user;

//! State of a pbl_user_call() call in progress.
struct arch_user_call {
  uint32_t saved_r4_r11[8];
  uintptr_t caller_lr;
  uintptr_t entry_sp;
  uintptr_t outer_syscall_lr;
  uintptr_t outer_syscall_sp;
  bool outer_syscall_fp;
  bool active;
};
#endif

//! Registers the hardware does not stack, saved while the thread is switched out. The context
//! switch depends on the layout.
struct arch_thread_context {
#ifdef CONFIG_CPU_CORTEX_M_HAS_SPLIM
  uint32_t psplim;
#endif
  uint32_t control;
  uint32_t r4_r11[8];
  uint32_t exc_return;
#ifdef CONFIG_CPU_HAS_FPU
  //! Only when exc_return says the FP context is active.
  uint32_t s16_s31[16];
#endif
};

struct pbl_arch_thread {
#ifdef CONFIG_MPU
  //! MPU region registers written on every switch to the thread: four
  //! (RBAR, RASR/RLAR) pairs for the configurable regions.
  uint32_t mpu[8];
#endif
  struct arch_thread_context ctx;
#ifdef CONFIG_USERSPACE
  //! Where the syscall in progress returns to.
  uintptr_t syscall_lr;
  //! Stack pointer the syscall in progress was made from.
  uintptr_t syscall_sp;
  //! The syscall in progress was made with FP state.
  bool syscall_fp;
  struct arch_user_call user_call;
  //! Has run unprivileged, so arch_cur_user follows it.
  bool user;
#endif
};

static inline struct pbl_thread *arch_cur_get(void) {
#ifdef CONFIG_USERSPACE
  uint32_t ipsr;
  uint32_t control;

  __asm volatile("mrs %0, ipsr\n\tmrs %1, control" : "=r"(ipsr), "=r"(control));
  if (ipsr == 0U && (control & 1U) != 0U) {
    return arch_cur_user;
  }
#endif
  return pbl_cur;
}
