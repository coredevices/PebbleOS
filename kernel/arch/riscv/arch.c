/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "riscv.h"

#include <inttypes.h>
#include <string.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/debug.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/logging/logging.h>
#include <pbl/mcu/fpu.h>

#include <kernel.h>

struct pbl_thread *pbl_cur;

uint32_t arch_riscv_started;
uint32_t arch_riscv_isr_nesting;

static_assert(offsetof(struct pbl_thread, backend.sp) == 0, "saved SP must be first");

void arch_cur_set(struct pbl_thread *t) {
  pbl_cur = t;
}

// ---- threads ----------------------------------------------------------------

static void prv_thread_return(void) {
  pbl_thread_abort(nullptr);
}

// The first switch to the thread returns into @p entry, interrupts unmasked, at the threads' level
void arch_thread_init(struct pbl_thread *t, void (*entry)(void *), void *arg) {
  uintptr_t top = ((uintptr_t)t->stack + t->stack_size) & ~(uintptr_t)(RISCV_STACK_ALIGN - 1);
  struct arch_riscv_context *ctx =
      (struct arch_riscv_context *)(top - sizeof(struct arch_riscv_context));

  memset(ctx, 0, sizeof(*ctx));
  ctx->frame.ra = (uint32_t)prv_thread_return;
  ctx->frame.a0 = (uint32_t)arg;
  ctx->mepc = (uint32_t)entry;
#ifdef CONFIG_RISCV_HW_STACKING
  ctx->mcause = ARCH_MCAUSE_INTERRUPT | ARCH_MCAUSE_MPP_M | ARCH_MCAUSE_MPIE;
#endif
  t->backend.sp = ctx;
}

void arch_thread_exit(void) {
  // The switch requested by the abort takes over as soon as we get here.
  for (;;) {
    __asm volatile("wfi");
  }
}

// ---- interrupts -------------------------------------------------------------

bool arch_in_isr(void) {
  return arch_riscv_isr_nesting != 0U;
}

static unsigned int s_heap_key;
static bool s_heap_locked;

void arch_heap_lock(void) {
  unsigned int key = arch_irq_lock();

  if (key != 0U) {
    s_heap_key = key;
    s_heap_locked = true;
  }
}

void arch_heap_unlock(void) {
  if (s_heap_locked) {
    s_heap_locked = false;
    arch_irq_unlock(s_heap_key);
  }
}

// Taken once interrupts are unmasked, or the last ISR returns
void arch_switch_request(void) {
  riscv_cpu_switch_raise();
  if (!arch_irq_is_locked()) {
    arch_switch_wait();
  }
}

[[noreturn]] PBL_USED void arch_riscv_fault(uint32_t mcause, uintptr_t mepc, uintptr_t mtval,
                                            uintptr_t ra) {
  const struct pbl_fault_info info = {
    .reason = (mcause & ARCH_MCAUSE_CODE_MSK) == 2U ? PBL_FAULT_USAGE : PBL_FAULT_BUS,
    .pc = mepc,
    .lr = ra,
    .addr = mtval,
  };

  pbl_fault_fatal_record(&info);
  PBL_LOG_FAULT("Fault: mcause 0x%" PRIx32 " mepc 0x%" PRIxPTR " mtval 0x%" PRIxPTR, mcause, mepc,
                mtval);
  pbl_fault_fatal_handler(&info);
}

// ---- start and idle ---------------------------------------------------------

void arch_early_init(void) {
  riscv_cpu_init();
#ifndef CONFIG_RISCV_CPU_CYCLE_COUNTER
  // Count cycles, for the busy waits
  arch_csr_clear(ARCH_CSR_MCOUNTINHIBIT, 1U);
#endif
}

void arch_start(void) {
  // The thread switch takes over from here, dropping this context
  arch_switch_request();
  arch_irq_unlock(ARCH_MSTATUS_MIE);
  for (;;) {
  }
}

void arch_idle(void) {
  unsigned int key = arch_irq_lock();

  if (sched_idle_confirm()) {
    idle_enter(timeout_ticks_until_next());
  }
  arch_irq_unlock(key);
}

// No FPU: nothing of a thread's is left in one
void mcu_fpu_cleanup(void) {
}

// ---- introspection ----------------------------------------------------------

extern uint8_t _estack[];

void arch_thread_saved_regs(const struct pbl_thread *t, struct pbl_thread_saved_regs *regs) {
  if (t == pbl_cur && arch_in_isr()) {
    // The running thread's registers are live: the outermost interrupt kept where they are.
    const uint32_t *link = (const uint32_t *)((uintptr_t)_estack - RISCV_ISR_LINK_SIZE);
    const struct arch_riscv_irq_frame *frame = (const struct arch_riscv_irq_frame *)link[0];

    *regs = (struct pbl_thread_saved_regs){.pc = link[1], .lr = frame->ra};
    return;
  }
  const struct arch_riscv_context *ctx = t->backend.sp;

  *regs = (struct pbl_thread_saved_regs){.pc = ctx->mepc, .lr = ctx->frame.ra};
}
