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

#define INITIAL_XPSR           0x01000000u
#define INITIAL_EXC_RETURN     0xfffffffdu
#define CONTROL_PRIVILEGED     0x02u
#define CONTROL_UNPRIVILEGED   0x03u
#define EXC_RETURN_FP_INACTIVE 0x10u
#define XPSR_STACK_PADDING     0x200u

struct pbl_thread *pbl_cur;

#ifdef CONFIG_ARM_SYSTICK_CYCLE_COUNTER
volatile uint32_t arch_cycle_hi;

void SysTick_Handler(void);

void SysTick_Handler(void) {
  arch_cycle_hi++;
}
#endif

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

//! Saved context, lowest address first. Matches the layout core dump tooling
//! learned from the FreeRTOS port so the canonical register walk is unchanged.
struct saved_context {
  uint32_t control;
  uint32_t r4_r11[8];
#if HAS_PSPLIM
  uint32_t psplim;
#endif
  uint32_t exc_return;
  // s16-s31 follow when exc_return says the FP context is active, then the
  // hardware frame: r0-r3, r12, lr, pc, xpsr (and s0-s15, fpscr, reserved).
  uint32_t r0;
  uint32_t r1;
  uint32_t r2;
  uint32_t r3;
  uint32_t r12;
  uint32_t lr;
  uint32_t pc;
  uint32_t xpsr;
};

#define NUM_EXTRA_FP_REGS 16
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
  uint16_t ctx_control;
  uint16_t ctx_r4;
  uint16_t ctx_exc_return;
  uint16_t ctx_hw;       // hardware frame when no FP context is stacked
  uint16_t ctx_fp_extra; // bytes of s16-s31 that precede it otherwise
};

const struct pbl_kernel_debug_layout pbl_kernel_debug_layout PBL_USED = {
  .version = 1,
  .thread_sp = offsetof(struct pbl_thread, backend.sp),
  .thread_all_next = offsetof(struct pbl_thread, backend.all_next),
  .thread_state = offsetof(struct pbl_thread, backend.state),
  .thread_id = offsetof(struct pbl_thread, id),
  .thread_name = offsetof(struct pbl_thread, name),
  .thread_name_len = PBL_THREAD_NAME_LEN,
  .ctx_control = offsetof(struct saved_context, control),
  .ctx_r4 = offsetof(struct saved_context, r4_r11),
  .ctx_exc_return = offsetof(struct saved_context, exc_return),
  .ctx_hw = offsetof(struct saved_context, r0),
  .ctx_fp_extra = NUM_EXTRA_FP_REGS * sizeof(uint32_t),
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
  struct saved_context *ctx = (struct saved_context *)(top - sizeof(struct saved_context));
  memset(ctx, 0, sizeof(*ctx));
#ifdef CONFIG_USERSPACE
  ctx->control = t->privileged ? CONTROL_PRIVILEGED : CONTROL_UNPRIVILEGED;
  t->backend.arch.user = !t->privileged;
#else
  ctx->control = CONTROL_PRIVILEGED;
#endif
#if HAS_PSPLIM && defined(CONFIG_KERNEL_STACK_GUARD)
  ctx->psplim = (uint32_t)t->stack;
#endif
  ctx->exc_return = INITIAL_EXC_RETURN;
  ctx->r0 = (uint32_t)arg;
  ctx->lr = (uint32_t)prv_thread_return;
  ctx->pc = (uint32_t)entry;
  ctx->xpsr = INITIAL_XPSR;
  t->backend.sp = ctx;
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

#ifndef CONFIG_ARMV6_M
// Faults and zero-latency interrupts stay enabled.
#define HEAP_LOCK_BASEPRI ARCH_IRQ_PRIO_LOCK_HW
#endif

static bool s_heap_locked;
#ifndef CONFIG_ARMV6_M
static uint32_t s_heap_basepri;
#endif

void arch_heap_lock(void) {
  if ((arm_primask_get() & ARM_PRIMASK_PM) == 0U) {
#ifdef CONFIG_ARMV6_M
    arm_irq_disable();
#else
    s_heap_basepri = arm_basepri_get();
    arm_basepri_set(HEAP_LOCK_BASEPRI);
#endif
    s_heap_locked = true;
  }
}

void arch_heap_unlock(void) {
  if (s_heap_locked) {
    s_heap_locked = false;
#ifdef CONFIG_ARMV6_M
    arm_irq_enable();
#else
    arm_basepri_set(s_heap_basepri);
#endif
  }
}

// Taken when the interrupt lock is dropped, which ends in a barrier, or the ISR returns.
void arch_switch_request(void) {
  arch_writel(ARM_SCB_ICSR_PENDSVSET, ARM_SCB_ICSR);
}

// ---- context switch ---------------------------------------------------------

#define STR_(x) #x
#define STR(x)  STR_(x)

#if HAS_FPU
#define SAVE_FP    "  tst r14, #0x10 \n it eq \n vstmdbeq r0!, {s16-s31} \n"
#define RESTORE_FP "  tst r14, #0x10 \n it eq \n vldmiaeq r0!, {s16-s31} \n"
#else
#define SAVE_FP    ""
#define RESTORE_FP ""
#endif

#if HAS_PSPLIM
#define SAVE_REGS    "  mrs r1, control \n mrs r12, psplim \n stmdb r0!, {r1, r4-r12, r14} \n"
#define RESTORE_REGS "  ldmia r0!, {r3, r4-r12, r14} \n msr control, r3 \n msr psplim, r12 \n"
#else
#define SAVE_REGS    "  mrs r1, control \n stmdb r0!, {r1, r4-r11, r14} \n"
#define RESTORE_REGS "  ldmia r0!, {r3, r4-r11, r14} \n msr control, r3 \n"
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

#ifdef CONFIG_ARMV6_M
// r0 = saved context; ends in the thread.
PBL_NAKED PBL_USED static void prv_restore_context(void) {
  __asm volatile(
      "  add r0, #20 \n"
      "  ldmia r0!, {r4-r7} \n"
      "  mov r8, r4 \n"
      "  mov r9, r5 \n"
      "  mov r10, r6 \n"
      "  mov r11, r7 \n"
      "  ldmia r0!, {r1} \n"
      "  mov lr, r1 \n"
      "  mov r2, r0 \n"
      "  sub r0, #40 \n"
      "  ldmia r0!, {r3-r7} \n"
      "  msr control, r3 \n"
      "  msr psp, r2 \n"
      "  isb \n"
      "  bx lr \n");
}

// Thumb-1: r8-r11 go through the low registers, and a frame of 10 words is stored upwards from
// its lowest address, as the layout wants.
PBL_NAKED void PendSV_Handler(void) {
  __asm volatile(
      "  mrs r0, psp \n"
      "  sub r0, #40 \n"
      "  ldr r3, =pbl_cur \n"
      "  ldr r2, [r3] \n"
      "  str r0, [r2] \n" /* pbl_cur->backend.sp */
      "  mrs r1, control \n"
      "  stmia r0!, {r1, r4-r7} \n"
      "  mov r4, r8 \n"
      "  mov r5, r9 \n"
      "  mov r6, r10 \n"
      "  mov r7, r11 \n"
      "  stmia r0!, {r4-r7} \n"
      "  mov r1, lr \n"
      "  str r1, [r0] \n"
      "  cpsid i \n"
      "  ldr r4, =sched_next \n"
      "  ldr r4, [r4] \n"
      "  str r4, [r3] \n" /* pbl_cur = sched_next */
      "  cpsie i \n"
      "  ldr r0, [r4] \n" /* next->backend.sp */
      "  ldr r1, =prv_restore_context \n"
      "  bx r1 \n"
      "  .ltorg \n");
}

// Loads the first thread's context. MSP is reset to the top of the ISR stack.
PBL_NAKED static void prv_restore_first_thread(void) {
  __asm volatile(
      "  ldr r0, =arch_vector_table \n" /* initial MSP is the first vector */
      "  ldr r0, [r0] \n"
      "  msr msp, r0 \n"
      "  ldr r3, =pbl_cur \n"
      "  ldr r4, [r3] \n"
      "  ldr r0, [r4] \n"
      "  ldr r1, =prv_restore_context \n"
      "  bx r1 \n"
      "  .ltorg \n");
}
#else
PBL_NAKED void PendSV_Handler(void) {
  __asm volatile(
      "  mrs r0, psp \n"
      "  ldr r3, =pbl_cur \n"
      "  ldr r2, [r3] \n" SAVE_FP SAVE_REGS
      "  str r0, [r2] \n" /* pbl_cur->backend.sp */
      // r4-r11 and r14 are saved, and loaded again below: free to use from here on.
      "  mov r0, %[mask] \n"
      "  msr basepri, r0 \n"
      "  ldr r4, =sched_next \n"
      "  ldr r4, [r4] \n"
      "  str r4, [r3] \n" /* pbl_cur = sched_next */
      "  mov r0, #0 \n"
      "  msr basepri, r0 \n" SET_CUR_USER // arch_cur_user follows
      "  ldr r0, [r4] \n"                 // next->backend.sp
      RESTORE_MPU RESTORE_REGS RESTORE_FP
      "  msr psp, r0 \n"
      "  isb \n"
      "  bx r14 \n"
      "  .ltorg \n" ::[mask] "i"(ARCH_IRQ_PRIO_LOCK_HW),
      [user] "i"(USER_OFFSET));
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
      "  ldr r0, [r4] \n" RESTORE_MPU RESTORE_REGS
      "  msr psp, r0 \n"
      "  mov r0, #0 \n"
      "  msr basepri, r0 \n"
      "  isb \n"
      "  bx r14 \n"
      "  .ltorg \n");
}
#endif // CONFIG_ARMV6_M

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
    uint32_t *lr_slot = prv_relocate_to_syscall_stack(frame, exc_return, orig_sp);
    arch_syscall_entered(orig_sp, lr_slot);
  }
  arm_control_set(arm_control_get() & ~ARM_CONTROL_NPRIV);
  arm_isb();
}
#endif

PBL_NOINLINE PBL_USED static void prv_svc(uint32_t *frame, uint32_t exc_return) {
  uint8_t number = ((uint8_t *)frame[6])[-2];
  switch (number) {
    case SVC_START:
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
#endif
    default:
      break;
  }
}

PBL_NAKED void SVC_Handler(void) {
#ifdef CONFIG_ARMV6_M
  __asm volatile(
      "  mov r1, lr \n"
      "  mov r0, #4 \n"
      "  tst r0, r1 \n"
      "  bne 1f \n"
      "  mrs r0, msp \n"
      "  b 2f \n"
      "1: \n"
      "  mrs r0, psp \n"
      "2: \n"
      "  ldr r2, =prv_svc \n"
      "  bx r2 \n"
      "  .ltorg \n");
#else
  __asm volatile(
      "  tst lr, #4 \n"
      "  ite eq \n"
      "  mrseq r0, msp \n"
      "  mrsne r0, psp \n"
      "  mov r1, lr \n"
      "  b prv_svc \n");
#endif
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
#if defined(CONFIG_ARCH_HAS_MPU) && !defined(CONFIG_MPU)
  // Whatever came before the kernel may have left it on
  arch_writel(0U, ARM_MPU_CTRL);
  arm_dsb();
  arm_isb();
#endif

#ifndef CONFIG_ARMV6_M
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
#endif
}

void arch_start(void) {
  // PendSV at the lowest priority; SVC follows once started.
  arm_shpr_set(ARM_EXC_PENDSV, (uint8_t)PBL_IRQ_PRIO_KERNEL);
#ifdef CONFIG_ARM_SYSTICK_CYCLE_COUNTER
  // Nothing preempts the count of a wrap
  arm_shpr_set(ARM_EXC_SYSTICK, 0U);
#endif

#if HAS_FPU
  arch_writel(arch_readl(ARM_FPU_FPCCR) | ARM_FPU_FPCCR_ASPEN | ARM_FPU_FPCCR_LSPEN, ARM_FPU_FPCCR);
  // This context is never returned to: with FP state, its exception frame would leave a lazy
  // save pending, written later over the stack the handlers use
  arm_control_set(arm_control_get() & ~ARM_CONTROL_FPCA);
#endif

#ifdef CONFIG_ARMV6_M
  // An SVC taken with PRIMASK set escalates to HardFault
  arm_irq_enable();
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
  const struct saved_context *ctx = t->backend.sp;
  const uint32_t *hw = &ctx->r0;
  if (prv_fp_active(ctx->exc_return)) {
    hw += NUM_EXTRA_FP_REGS;
  }
  *regs = (struct pbl_thread_saved_regs){
    .pc = hw[6],
    .lr = hw[5],
    .unprivileged = (ctx->control & ARM_CONTROL_NPRIV) != 0U
  };
}

void arch_coredump_saved_regs(const struct pbl_thread *t,
                              uint32_t regs[PBL_COREDUMP_NUM_REGISTERS]) {
  const struct saved_context *ctx = t->backend.sp;
  for (int i = 0; i < 8; i++) {
    regs[PBL_COREDUMP_REG_R4 + i] = ctx->r4_r11[i];
  }
  const uint32_t *hw = &ctx->r0;
  bool fp = prv_fp_active(ctx->exc_return);
  if (fp) {
    hw += NUM_EXTRA_FP_REGS;
  }
  regs[PBL_COREDUMP_REG_R0] = hw[0];
  regs[PBL_COREDUMP_REG_R1] = hw[1];
  regs[PBL_COREDUMP_REG_R2] = hw[2];
  regs[PBL_COREDUMP_REG_R3] = hw[3];
  regs[PBL_COREDUMP_REG_R12] = hw[4];
  regs[PBL_COREDUMP_REG_LR] = hw[5];
  regs[PBL_COREDUMP_REG_PC] = hw[6];
  regs[PBL_COREDUMP_REG_XPSR] = hw[7];
  uintptr_t sp = (uintptr_t)&hw[8];
  if (fp) {
    sp += NUM_BASIC_FP_REGS * sizeof(uint32_t);
  }
  if (hw[7] & XPSR_STACK_PADDING) {
    sp += 4;
  }
  regs[PBL_COREDUMP_REG_SP] = sp;
}
