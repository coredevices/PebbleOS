/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "arm_cpu.h"
#include "arm_mpu.h"
#ifdef CONFIG_USERSPACE
#include "arm_syscall.h"
#endif

#include <stddef.h>
#include <string.h>

#include <pbl/coredump/arch.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/section.h>

#include <kernel.h>

#ifdef CONFIG_CPU_HAS_FPU
#define HAS_FPU 1
#else
#define HAS_FPU 0
#endif

#ifdef CONFIG_CPU_CORTEX_M_HAS_SPLIM
#define HAS_PSPLIM 1
#else
#define HAS_PSPLIM 0
#endif

#ifdef CONFIG_MPU
#define FIRST_MPU_REGION (CONFIG_KERNEL_MPU_REGIONS - ARCH_THREAD_MPU_REGIONS)

// The context switch writes the slots through the RBAR aliases.
static_assert(FIRST_MPU_REGION % ARCH_THREAD_MPU_REGIONS == 0, "thread slots must be aligned");
#endif

#define SVC_START           0
#define SVC_YIELD           1
#define SVC_RAISE_PRIVILEGE 2
#define SVC_SYSCALL_EXIT    3

#define INITIAL_XPSR           0x01000000u
#define INITIAL_EXC_RETURN     0xfffffffdu
#define CONTROL_PRIVILEGED     0x02u
#define CONTROL_UNPRIVILEGED   0x03u
#define EXC_RETURN_FP_INACTIVE 0x10u
#define EXC_RETURN_PSP         0x4u
#define XPSR_STACK_PADDING     0x200u

struct pbl_thread *pbl_cur;

#ifdef CONFIG_USERSPACE
struct pbl_thread *arch_cur_user PBL_KERNEL_READONLY_DATA;

PBL_USED void arm_cur_user_set(struct pbl_thread *t) {
  arm_mpu_user_ro_write32(mpu_user_ro_slot, (uint32_t *)&arch_cur_user, (uint32_t)t);
}

void arm_cur_user_enter(void) {
  pbl_irq_lock();
  pbl_cur->backend.arch.user = true;
  if (arch_cur_user != pbl_cur) {
    arm_cur_user_set(pbl_cur);
  }
  pbl_irq_unlock();
}
#endif

void arch_cur_set(struct pbl_thread *t) {
  pbl_cur = t;
#ifdef CONFIG_USERSPACE
  if (t != nullptr && t->backend.arch.user) {
    arm_cur_user_set(t);
  }
#endif
}

//! Frame stacked by the hardware, on the thread's stack. s0-s15, fpscr and a reserved word
//! follow when the FP context is active.
struct hw_frame {
  uint32_t r0;
  uint32_t r1;
  uint32_t r2;
  uint32_t r3;
  uint32_t r12;
  uint32_t lr;
  uint32_t pc;
  uint32_t xpsr;
};

#define NUM_BASIC_FP_REGS 18

//! Read by tools/qemu/qemu_gdb_proxy.py to walk the thread list and decode
//! saved contexts without hard-coded offsets. Little-endian 16-bit fields.
struct pbl_kernel_debug_layout {
  uint16_t version;
  uint16_t thread_sp;
  uint16_t thread_all_next;
  uint16_t thread_state;
  uint16_t thread_id;
  uint16_t thread_name;
  uint16_t thread_name_len;
  uint16_t thread_r4;
  uint16_t thread_exc_return;
};

const struct pbl_kernel_debug_layout pbl_kernel_debug_layout PBL_USED = {
  .version = 2,
  .thread_sp = offsetof(struct pbl_thread, backend.sp),
  .thread_all_next = offsetof(struct pbl_thread, backend.all_next),
  .thread_state = offsetof(struct pbl_thread, backend.state),
  .thread_id = offsetof(struct pbl_thread, id),
  .thread_name = offsetof(struct pbl_thread, name),
  .thread_name_len = PBL_THREAD_NAME_LEN,
  .thread_r4 = offsetof(struct pbl_thread, backend.arch.ctx.r4_r11),
  .thread_exc_return = offsetof(struct pbl_thread, backend.arch.ctx.exc_return),
};

static_assert(offsetof(struct pbl_thread, backend.sp) == 0, "saved SP must be first");
#ifdef CONFIG_MPU
static_assert(offsetof(struct pbl_thread, backend.arch.mpu) == 4, "MPU words must follow the SP");
#endif

static inline bool prv_fp_active(uint32_t exc_return) {
  return (exc_return & EXC_RETURN_FP_INACTIVE) == 0;
}

// ---- threads ----------------------------------------------------------------

static void prv_thread_return(void) {
  pbl_thread_abort(nullptr);
}

void arch_thread_init(struct pbl_thread *t, void (*entry)(void *), void *arg) {
  uintptr_t top = ((uintptr_t)t->stack + t->stack_size) & ~7u;
  struct hw_frame *frame = (struct hw_frame *)(top - sizeof(struct hw_frame));
  *frame = (struct hw_frame){
    .r0 = (uint32_t)arg,
    .lr = (uint32_t)prv_thread_return,
    .pc = (uint32_t)entry,
    .xpsr = INITIAL_XPSR,
  };
  t->backend.sp = frame;

  struct arch_thread_context *ctx = &t->backend.arch.ctx;
  *ctx = (struct arch_thread_context){
    .control = CONTROL_PRIVILEGED,
    .exc_return = INITIAL_EXC_RETURN,
  };
#ifdef CONFIG_USERSPACE
  if (!t->privileged) {
    ctx->control = CONTROL_UNPRIVILEGED;
  }
  t->backend.arch.user = !t->privileged;
#endif
#if HAS_PSPLIM && defined(CONFIG_KERNEL_STACK_GUARD)
  ctx->psplim = (uint32_t)t->stack;
#endif
}

#ifdef CONFIG_MPU
// The port expects the attribute word to hold RASR/RLAR verbatim and derives
// RBAR from the base: on ARMv7-M the region number and VALID bit are ORed in
// so no RNR write is needed per region. An empty slot must still carry them:
// an RBAR write with VALID clear lands on whatever region RNR last selected,
// i.e. it would wipe the slot programmed just before it.
void arch_thread_regions_set(struct pbl_thread *t, const struct pbl_mpu_region *const *regions) {
  for (unsigned int i = 0; i < ARCH_THREAD_MPU_REGIONS; i++) {
    const struct pbl_mpu_region *r = regions[i];
    uint32_t rbar = 0;
    uint32_t attr = 0;
#ifndef CONFIG_ARMV8_M_MAINLINE
    rbar = ARM_MPU_RBAR_VALID | (FIRST_MPU_REGION + i);
#endif
    if (r != nullptr) {
      const int ret = arm_mpu_region_encode(FIRST_MPU_REGION + i, r, &rbar, &attr);
      PBL_ASSERTN(ret == 0);
    }
    t->backend.arch.mpu[2 * i] = rbar;
    t->backend.arch.mpu[2 * i + 1] = attr;
  }
#ifdef CONFIG_CPU_HAS_DCACHE
  pbl_dcache_flush_all();
#endif
}
#endif

void arch_thread_exit(void) {
  // The switch requested by the abort takes over as soon as we get here.
  for (;;) {
    arm_wfi();
  }
}

// ---- interrupts -------------------------------------------------------------

bool arch_in_isr(void) {
  return arm_ipsr_get() != 0U;
}

// Faults and zero-latency interrupts stay enabled.
#define HEAP_LOCK_BASEPRI ARCH_IRQ_PRIO_LOCK_HW

static bool s_heap_locked;
static uint32_t s_heap_basepri;

void arch_heap_lock(void) {
  if ((arm_primask_get() & ARM_PRIMASK_PM) == 0U) {
    s_heap_basepri = arm_basepri_get();
    arm_basepri_set(HEAP_LOCK_BASEPRI);
    s_heap_locked = true;
  }
}

void arch_heap_unlock(void) {
  if (s_heap_locked) {
    arm_basepri_set(s_heap_basepri);
    s_heap_locked = false;
  }
}

// Taken when the interrupt lock is dropped, which ends in a barrier, or the ISR returns.
void arch_switch_request(void) {
  arch_writel(ARM_SCB_ICSR_PENDSVSET, ARM_SCB_ICSR);
}

// ---- context switch ---------------------------------------------------------

#define STR_(x) #x
#define STR(x)  STR_(x)

// The context goes to the thread's struct, never to its stack: an unprivileged thread can write
// to its stack, and picks its SP.

#if HAS_FPU
#define SAVE_FP    "  tst r14, #0x10 \n it eq \n vstmiaeq r12!, {s16-s31} \n"
#define RESTORE_FP "  tst r14, #0x10 \n it eq \n vldmiaeq r12!, {s16-s31} \n"
#else
#define SAVE_FP    ""
#define RESTORE_FP ""
#endif

#if HAS_PSPLIM
#define SAVE_REGS    "  mrs r0, psplim \n mrs r1, control \n stmia r12!, {r0, r1, r4-r11, r14} \n"
#define RESTORE_REGS "  ldmia r12!, {r0, r1, r4-r11, r14} \n msr control, r1 \n msr psplim, r0 \n"
#else
#define SAVE_REGS    "  mrs r1, control \n stmia r12!, {r1, r4-r11, r14} \n"
#define RESTORE_REGS "  ldmia r12!, {r1, r4-r11, r14} \n msr control, r1 \n"
#endif

// r4 = next thread; clobbers r0, and r14 on the call. Only a switch from one unprivileged
// thread to another has to move arch_cur_user, and on ARMv8-M that goes through the MPU.
#ifdef CONFIG_USERSPACE
#define SET_CUR_USER            \
  "  ldrb r0, [r4, %[user]] \n" \
  "  cbz r0, 1f \n"             \
  "  ldr r0, =arch_cur_user \n" \
  "  ldr r0, [r0] \n"           \
  "  cmp r0, r4 \n"             \
  "  beq 1f \n"                 \
  "  mov r0, r4 \n"             \
  "  bl arm_cur_user_set \n"    \
  "1: \n"
#define USER_OFFSET offsetof(struct pbl_thread, backend.arch.user)
#else
#define SET_CUR_USER ""
#define USER_OFFSET  0
#endif

// r4 = next thread; clobbers r1, r2, r4-r11.
#ifdef CONFIG_MPU
#define RESTORE_MPU \
  "  add r1, r4, #4 \n"                 /* next->backend.arch.mpu */        \
  "  ldr r2, =0xe000ed98 \n"            /* MPU_RNR */                      \
  "  mov r4, #" STR(FIRST_MPU_REGION) " \n"                                  \
  "  str r4, [r2] \n"                                                        \
  "  ldr r2, =0xe000ed9c \n"            /* MPU_RBAR and its aliases */      \
  "  ldmia r1!, {r4-r11} \n"                                                 \
  "  stmia r2!, {r4-r11} \n"
#else
#define RESTORE_MPU ""
#endif

#define CTX_OFFSET offsetof(struct pbl_thread, backend.arch.ctx)

PBL_NAKED void PendSV_Handler(void) {
  __asm volatile(
      "  mrs r0, psp \n"
      "  ldr r3, =pbl_cur \n"
      "  ldr r2, [r3] \n"
      "  str r0, [r2] \n" /* pbl_cur->backend.sp */
      "  add r12, r2, %[ctx] \n" SAVE_REGS SAVE_FP
      // r4-r11 and r14 are saved, and loaded again below: free to use from here on. Faults that
      // end the current thread come in here, with r3 = &pbl_cur.
      "  .global arch_switch_next \n"
      "  .thumb_func \n"
      "arch_switch_next: \n"
      "  mov r0, %[mask] \n"
      "  msr basepri, r0 \n"
      "  ldr r4, =sched_next \n"
      "  ldr r4, [r4] \n"
      "  str r4, [r3] \n" /* pbl_cur = sched_next */
      "  mov r0, #0 \n"
      "  msr basepri, r0 \n" SET_CUR_USER // arch_cur_user follows
      "  ldr r3, [r4] \n"                 // next->backend.sp
      "  add r12, r4, %[ctx] \n" RESTORE_MPU RESTORE_REGS RESTORE_FP
      "  msr psp, r3 \n"
      "  isb \n"
      "  bx r14 \n"
      "  .ltorg \n" ::[mask] "i"(ARCH_IRQ_PRIO_LOCK_HW),
      [user] "i"(USER_OFFSET), [ctx] "i"(CTX_OFFSET));
}

// Loads the first thread's context. MSP is reset to the top of the ISR stack.
PBL_NAKED static void prv_restore_first_thread(void) {
  __asm volatile(
      "  ldr r0, =0xE000ED08 \n" /* VTOR: initial MSP is the first vector */
      "  ldr r0, [r0] \n"
      "  ldr r0, [r0] \n"
      "  msr msp, r0 \n"
      "  ldr r3, =pbl_cur \n"
      "  ldr r4, [r3] \n"
      "  ldr r3, [r4] \n"
      "  add r12, r4, %[ctx] \n" RESTORE_MPU RESTORE_REGS
      "  msr psp, r3 \n"
      "  mov r0, #0 \n"
      "  msr basepri, r0 \n"
      "  isb \n"
      "  bx r14 \n"
      "  .ltorg \n" ::[ctx] "i"(CTX_OFFSET));
}

// ---- supervisor calls -------------------------------------------------------

#ifdef CONFIG_USERSPACE
static uintptr_t prv_original_sp(const uint32_t *frame, uint32_t exc_return) {
  uintptr_t sp = (uintptr_t)frame + 8 * sizeof(uint32_t);
  if (prv_fp_active(exc_return)) {
    sp += NUM_BASIC_FP_REGS * sizeof(uint32_t);
  }
  if (frame[7] & XPSR_STACK_PADDING) {
    sp += 4;
  }
  return sp;
}

//! Stack-argument words mirrored onto the syscall stack: syscalls with more
//! than four arguments read the extras from the caller's stack.
#define SYSCALL_STACK_ARG_WORDS 16u

// Moves the exception frame onto the thread's syscall stack, if it has one,
// so the syscall body runs there. Returns the stacked-LR slot.
static uint32_t *prv_relocate_to_syscall_stack(uint32_t *frame, uint32_t exc_return,
                                               uintptr_t orig_sp) {
  const struct pbl_thread *t = pbl_cur;
  if (t->syscall_stack == nullptr) {
    return &frame[5];
  }
  const uintptr_t base = (uintptr_t)t->syscall_stack;
  const uintptr_t caller_start = t->user_start;
  const uintptr_t caller_end = t->user_end;
  uint32_t *top = (uint32_t *)((base + t->syscall_stack_size) & ~7u);

  uint32_t *args = top - SYSCALL_STACK_ARG_WORDS;
  size_t args_size = 0;
  if (orig_sp >= caller_start && orig_sp < caller_end) {
    args_size = SYSCALL_STACK_ARG_WORDS * sizeof(uint32_t);
    if (caller_end - orig_sp < args_size) {
      args_size = caller_end - orig_sp;
    }
  }
  memset(args, 0, SYSCALL_STACK_ARG_WORDS * sizeof(uint32_t));
  memcpy(args, (const void *)orig_sp, args_size);

  uint32_t frame_words = prv_fp_active(exc_return) ? 8u + NUM_BASIC_FP_REGS : 8u;
  uint32_t *dst = args - frame_words;
  memcpy(dst, frame, frame_words * sizeof(uint32_t));
  dst[7] &= ~XPSR_STACK_PADDING;

#if HAS_PSPLIM && defined(CONFIG_KERNEL_STACK_GUARD)
  arm_psplim_set(base);
#else
  (void)base;
#endif
  arm_psp_set((uint32_t)dst);
  arm_isb();
  return &dst[5];
}

static void prv_raise_privilege(uint32_t *frame, uint32_t exc_return) {
  if (!arch_user_call_return(frame)) {
    if (!arch_syscall_raise_allowed(frame[6])) {
      return;
    }
    uintptr_t orig_sp = prv_original_sp(frame, exc_return);
    // The syscall returns through a frame written there.
    const struct pbl_thread *t = pbl_cur;
    if (t->syscall_stack != nullptr &&
        ((uintptr_t)frame < t->user_start || orig_sp > t->user_end)) {
      return;
    }
    uint32_t *lr_slot = prv_relocate_to_syscall_stack(frame, exc_return, orig_sp);
    arch_syscall_entered(orig_sp, prv_fp_active(exc_return), lr_slot);
  }
  arm_control_set(arm_control_get() & ~ARM_CONTROL_NPRIV);
  arm_isb();
}

// Drops privilege and goes back to the caller of the syscall, on its own stack. Returns the
// EXC_RETURN that does so.
static uint32_t prv_syscall_exit(const uint32_t *frame, uint32_t exc_return) {
  if ((arm_control_get() & ARM_CONTROL_NPRIV) != 0U || frame[6] != arch_syscall_exit_pc()) {
    return exc_return;
  }

  const struct pbl_thread *t = pbl_cur;
  const struct pbl_arch_thread *arch = &t->backend.arch;
  // FP state the syscall left behind is not the caller's.
  const bool fp = arch->syscall_fp && prv_fp_active(exc_return);
  const size_t size = (8U + (fp ? NUM_BASIC_FP_REGS : 0U)) * sizeof(uint32_t);
  uint32_t *user_frame = (uint32_t *)((arch->syscall_sp - size) & ~(uintptr_t)7U);
  const uint32_t r0 = frame[0];
  const uint32_t r1 = frame[1];

#if HAS_FPU
  if (prv_fp_active(exc_return)) {
    // Have the pending lazy save done, onto the stack being left.
    uint32_t fpscr;
    __asm volatile("vmrs %0, fpscr" : "=r"(fpscr)::"memory");
    (void)fpscr;
  }
  if (fp) {
    memmove(&user_frame[8], &frame[8], NUM_BASIC_FP_REGS * sizeof(uint32_t));
  }
#endif
  const bool padded = (uintptr_t)user_frame + size != arch->syscall_sp;
  *(struct hw_frame *)user_frame = (struct hw_frame){
    .r0 = r0,
    .r1 = r1,
    .lr = arch->syscall_lr,
    .pc = arch->syscall_lr & ~(uintptr_t)1U,
    .xpsr = INITIAL_XPSR | (padded ? XPSR_STACK_PADDING : 0U),
  };

#if HAS_PSPLIM
  arm_psplim_set(0U);
#endif
  arm_psp_set((uint32_t)user_frame);
#if HAS_PSPLIM && defined(CONFIG_KERNEL_STACK_GUARD)
  arm_psplim_set((uint32_t)t->stack);
#endif
  arm_control_set(arm_control_get() | ARM_CONTROL_NPRIV);
  arm_isb();
  return fp ? exc_return : (exc_return | EXC_RETURN_FP_INACTIVE);
}
#endif

// Returns the EXC_RETURN to leave the exception with.
PBL_NOINLINE PBL_USED static uint32_t prv_svc(uint32_t *frame, uint32_t exc_return) {
  uint8_t number = ((uint8_t *)frame[6])[-2];
  switch (number) {
    case SVC_START:
      // Only valid at boot, on the main stack: threads must not restore a context.
      if ((exc_return & EXC_RETURN_PSP) != 0U) {
        break;
      }
      // SVC at the same priority as the other kernel exceptions from here on.
      arm_shpr_set(ARM_EXC_SVCALL, (uint8_t)PBL_IRQ_PRIO_KERNEL);
      prv_restore_first_thread();
      break;
    case SVC_YIELD:
      arch_switch_request();
      break;
#ifdef CONFIG_USERSPACE
    case SVC_RAISE_PRIVILEGE:
      prv_raise_privilege(frame, exc_return);
      break;
    case SVC_SYSCALL_EXIT:
      return prv_syscall_exit(frame, exc_return);
#endif
    default:
      break;
  }
  return exc_return;
}

PBL_NAKED void SVC_Handler(void) {
  __asm volatile(
      "  tst lr, #4 \n"
      "  ite eq \n"
      "  mrseq r0, msp \n"
      "  mrsne r0, psp \n"
      "  mov r1, lr \n"
      "  bl prv_svc \n"
      "  bx r0 \n");
}

// ---- start and idle ---------------------------------------------------------

void arch_early_init(void) {
#if HAS_FPU
  arch_writel(arch_readl(ARM_SCB_CPACR) | ARM_SCB_CPACR_CP10_CP11_FULL, ARM_SCB_CPACR);
  arm_dsb();
  arm_isb();
#endif
#ifdef CONFIG_CPU_HAS_ICACHE
  pbl_icache_enable();
#endif
#ifdef CONFIG_CPU_HAS_DCACHE
  pbl_dcache_enable();
#endif
#ifndef CONFIG_MPU
  // Whatever came before the kernel may have left it on
  arch_writel(0U, ARM_MPU_CTRL);
  arm_dsb();
  arm_isb();
#endif

  // The configurable faults, rather than all escalating to a HardFault
  arm_shpr_set(ARM_EXC_MEMMANAGE, (uint8_t)ARCH_IRQ_PRIO_FAULT_HW);
  arm_shpr_set(ARM_EXC_BUSFAULT, (uint8_t)ARCH_IRQ_PRIO_FAULT_HW);
  arm_shpr_set(ARM_EXC_USAGEFAULT, (uint8_t)ARCH_IRQ_PRIO_FAULT_HW);

  arch_writel(arch_readl(ARM_SCB_SHCSR) | ARM_SCB_SHCSR_MEMFAULTENA | ARM_SCB_SHCSR_BUSFAULTENA |
                  ARM_SCB_SHCSR_USGFAULTENA,
              ARM_SCB_SHCSR);
  arch_writel(arch_readl(ARM_SCB_CCR) & ~ARM_SCB_CCR_DIV_0_TRP, ARM_SCB_CCR);
  arm_dsb();
  arm_isb();
}

void arch_start(void) {
  // PendSV at the lowest priority; SVC follows once started.
  arm_shpr_set(ARM_EXC_PENDSV, (uint8_t)PBL_IRQ_PRIO_KERNEL);

#if HAS_FPU
  arch_writel(arch_readl(ARM_FPU_FPCCR) | ARM_FPU_FPCCR_ASPEN | ARM_FPU_FPCCR_LSPEN, ARM_FPU_FPCCR);
  // This context is never returned to: with FP state, its exception frame would leave a lazy
  // save pending, written later over the stack the handlers use
  arm_control_set(arm_control_get() & ~ARM_CONTROL_FPCA);
#endif

  __asm volatile("  dsb \n svc %0 \n isb \n" ::"i"(SVC_START));
  for (;;) {
  }
}

void arch_idle(void) {
  // PRIMASK: an interrupt still wakes the CPU up, but only runs once the tick is back.
  arm_irq_disable();
  if (sched_idle_confirm()) {
    idle_enter(timeout_ticks_until_next());
  }
  arm_irq_enable();
}

// ---- introspection ----------------------------------------------------------

void arch_thread_saved_regs(const struct pbl_thread *t, struct pbl_thread_saved_regs *regs) {
  if (t == pbl_cur && arch_in_isr()) {
    // The running thread's registers are live on its stack, not saved.
    const uint32_t *frame = (const uint32_t *)arm_psp_get();
    *regs = (struct pbl_thread_saved_regs){
      .pc = frame[6],
      .lr = frame[5],
      .unprivileged = (arm_control_get() & ARM_CONTROL_NPRIV) != 0U,
    };
    return;
  }
  const struct hw_frame *frame = t->backend.sp;
  *regs = (struct pbl_thread_saved_regs){
    .pc = frame->pc,
    .lr = frame->lr,
    .unprivileged = (t->backend.arch.ctx.control & ARM_CONTROL_NPRIV) != 0U,
  };
}

void arch_coredump_saved_regs(const struct pbl_thread *t,
                              uint32_t regs[PBL_COREDUMP_NUM_REGISTERS]) {
  const struct arch_thread_context *ctx = &t->backend.arch.ctx;
  for (int i = 0; i < 8; i++) {
    regs[PBL_COREDUMP_REG_R4 + i] = ctx->r4_r11[i];
  }
  const struct hw_frame *frame = t->backend.sp;
  regs[PBL_COREDUMP_REG_R0] = frame->r0;
  regs[PBL_COREDUMP_REG_R1] = frame->r1;
  regs[PBL_COREDUMP_REG_R2] = frame->r2;
  regs[PBL_COREDUMP_REG_R3] = frame->r3;
  regs[PBL_COREDUMP_REG_R12] = frame->r12;
  regs[PBL_COREDUMP_REG_LR] = frame->lr;
  regs[PBL_COREDUMP_REG_PC] = frame->pc;
  regs[PBL_COREDUMP_REG_XPSR] = frame->xpsr;
  uintptr_t sp = (uintptr_t)(frame + 1);
  if (prv_fp_active(ctx->exc_return)) {
    sp += NUM_BASIC_FP_REGS * sizeof(uint32_t);
  }
  if (frame->xpsr & XPSR_STACK_PADDING) {
    sp += 4;
  }
  regs[PBL_COREDUMP_REG_SP] = sp;
}
