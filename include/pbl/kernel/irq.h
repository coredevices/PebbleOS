/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

/**
 * @defgroup kernel_irq Interrupts
 * @ingroup kernel
 * @brief Interrupt locking and build-time interrupt binding.
 *
 * SoC interrupt lines are bound to their handlers at build time; there is no runtime handler
 * registration and the vector table lives in flash. A line is named after its
 * `PBL_SOC_IRQN_<line>` define in the SoC's @c soc_irqs.h. Binding a line twice fails to link.
 * pbl_irq_init() programs the priority of every bound line at boot, so drivers only enable and
 * disable them:
 *
 * @code{.c}
 * PBL_IRQ_CONNECT(I2C1, 5, pbl_i2c_sf32lb_irq_handler, &s_i2c1, 0);
 *
 * PBL_IRQ_DIRECT(AON, 0, PBL_IRQ_ZERO_LATENCY) {
 *   // handler body; must not call the kernel
 * }
 *
 * void i2c_init(void) {
 *   pbl_irq_enable(PBL_IRQN(I2C1));
 * }
 * @endcode
 *
 * pbl_irq_lock() masks every interrupt that may call the kernel, and is how kernel objects
 * protect their state:
 *
 * @code{.c}
 * pbl_irq_lock();
 * s_pending |= flag;
 * pbl_irq_unlock();
 * @endcode
 * @{
 */

/**
 * @brief Priority register value of the kernel's own interrupts (tick, context switch).
 *
 * Raw 8-bit value, the least urgent level of the controller.
 */
#define PBL_IRQ_PRIO_KERNEL ARCH_IRQ_PRIO_KERNEL
/**
 * @brief Mask every interrupt that may call the kernel.
 *
 * Nestable; balance each call with pbl_irq_unlock(). Usable from threads and ISRs. Interrupts
 * flagged @ref PBL_IRQ_ZERO_LATENCY are not masked.
 */
void pbl_irq_lock(void);
/** @brief Undo one pbl_irq_lock(), unmasking interrupts at the outermost one. */
void pbl_irq_unlock(void);

/**
 * @brief Check whether the caller runs in interrupt context.
 *
 * @return true in an ISR or exception handler.
 */
bool pbl_in_isr(void);
/**
 * @brief Check whether pbl_irq_lock() is in effect.
 *
 * @return true if interrupts are locked.
 */
bool pbl_irq_is_locked(void);

/** @brief Line of the SoC interrupt controller. */
typedef uint16_t pbl_irq_t;

/**
 * @brief Number of a SoC interrupt line from @c soc_irqs.h.
 *
 * For example, @c PBL_IRQN(I2C1) is @c PBL_SOC_IRQN_I2C1.
 *
 * @param line Line name.
 */
#define PBL_IRQN(line) ((pbl_irq_t)PBL_SOC_IRQN_##line)

/**
 * @brief Flag for an ISR that runs above every other interrupt.
 *
 * pbl_irq_lock() does not mask it, and it must not call into the kernel. It needs
 * @c CONFIG_KERNEL_ZERO_LATENCY_IRQS, and its priority is ignored: such lines share the level
 * reserved for them.
 */
#define PBL_IRQ_ZERO_LATENCY (1U << 0)

/**
 * @def PBL_IRQ_RAM
 * @brief Run a time-critical ISR, or a function it calls, from RAM.
 *
 * This may improve the response to the interrupt on SoCs whose flash is slow. Bind the line with
 * PBL_IRQ_CONNECT_RAM(), PBL_IRQ_CONNECT_NUM_RAM() or PBL_IRQ_DIRECT_RAM() so that its entry runs
 * from RAM too. What uses them selects @c CONFIG_RAMFUNC, without which binding such a line
 * fails to build. Unlike @ref PBL_SECTION_RAM, the function may still be inlined, into
 * flash code too.
 */
#ifdef CONFIG_RAMFUNC
#define PBL_IRQ_RAM               PBL_SECTION(".ramfunc.text")
#define PBL_IRQ_RAM_ASSERT(_name) static_assert(1, "")
#else
#define PBL_IRQ_RAM
#define PBL_IRQ_RAM_ASSERT(_name) \
  static_assert(0, _name ": a line bound to run from RAM needs CONFIG_RAMFUNC selected")
#endif

#include <pbl_arch_irq.h>

/** @brief Least urgent priority an interrupt may have. */
#define PBL_IRQ_PRIO_LOWEST ARCH_IRQ_PRIO_LOWEST

/**
 * @brief Bind a SoC interrupt line to a handler at build time.
 *
 * The handler is called as @c isr(arg) with whatever type @p isr takes; an empty @p arg calls
 * @c isr(). Expands to a definition at file scope.
 *
 * @param line Line name, as in @c soc_irqs.h.
 * @param prio Priority, 0 being the most urgent interrupt that may call the kernel.
 * @param isr Handler function.
 * @param arg Argument passed to @p isr, may be empty.
 * @param flags 0 or @ref PBL_IRQ_ZERO_LATENCY.
 */
#define PBL_IRQ_CONNECT(line, prio, isr, arg, flags) \
  ARCH_IRQ_CONNECT(PBL_SOC_IRQN_##line, #line, prio, isr, arg, flags, )

/**
 * @brief PBL_IRQ_CONNECT() for a time-critical line, its entry marked @ref PBL_IRQ_RAM.
 *
 * Mark @p isr with @ref PBL_IRQ_RAM too.
 *
 * @param line Line name, as in @c soc_irqs.h.
 * @param prio Priority, 0 being the most urgent interrupt that may call the kernel.
 * @param isr Handler function.
 * @param arg Argument passed to @p isr, may be empty.
 * @param flags 0 or @ref PBL_IRQ_ZERO_LATENCY.
 */
#define PBL_IRQ_CONNECT_RAM(line, prio, isr, arg, flags) \
  PBL_IRQ_RAM_ASSERT(#line);                             \
  ARCH_IRQ_CONNECT(PBL_SOC_IRQN_##line, #line, prio, isr, arg, flags, PBL_IRQ_RAM)

/**
 * @brief PBL_IRQ_CONNECT() with the line given by number, for generated code.
 *
 * @param n Line number, a literal.
 * @param prio Priority, 0 being the most urgent interrupt that may call the kernel.
 * @param isr Handler function.
 * @param arg Argument passed to @p isr, may be empty.
 * @param flags 0 or @ref PBL_IRQ_ZERO_LATENCY.
 */
#define PBL_IRQ_CONNECT_NUM(n, prio, isr, arg, flags) \
  ARCH_IRQ_CONNECT(n, #n, prio, isr, arg, flags, )

/**
 * @brief PBL_IRQ_CONNECT_RAM() with the line given by number, for generated code.
 *
 * @param n Line number, a literal.
 * @param prio Priority, 0 being the most urgent interrupt that may call the kernel.
 * @param isr Handler function.
 * @param arg Argument passed to @p isr, may be empty.
 * @param flags 0 or @ref PBL_IRQ_ZERO_LATENCY.
 */
#define PBL_IRQ_CONNECT_NUM_RAM(n, prio, isr, arg, flags) \
  PBL_IRQ_RAM_ASSERT(#n);                                 \
  ARCH_IRQ_CONNECT(n, #n, prio, isr, arg, flags, PBL_IRQ_RAM)

/**
 * @brief Bind a SoC interrupt line to the handler body that follows the macro.
 *
 * @param line Line name, as in @c soc_irqs.h.
 * @param prio Priority, 0 being the most urgent interrupt that may call the kernel.
 * @param flags 0 or @ref PBL_IRQ_ZERO_LATENCY.
 */
#define PBL_IRQ_DIRECT(line, prio, flags) ARCH_IRQ_DIRECT(PBL_SOC_IRQN_##line, #line, prio, flags, )

/**
 * @brief PBL_IRQ_DIRECT() for a time-critical line, its handler marked @ref PBL_IRQ_RAM.
 *
 * @param line Line name, as in @c soc_irqs.h.
 * @param prio Priority, 0 being the most urgent interrupt that may call the kernel.
 * @param flags 0 or @ref PBL_IRQ_ZERO_LATENCY.
 */
#define PBL_IRQ_DIRECT_RAM(line, prio, flags) \
  PBL_IRQ_RAM_ASSERT(#line);                  \
  ARCH_IRQ_DIRECT(PBL_SOC_IRQN_##line, #line, prio, flags, PBL_IRQ_RAM)

/**
 * @brief Install the vector table and program the priority of every bound line.
 *
 * Called once at boot, before any interrupt is enabled.
 */
void pbl_irq_init(void);

/**
 * @brief Enable an interrupt line.
 *
 * @param irq Line, see @ref PBL_IRQN.
 */
void pbl_irq_enable(pbl_irq_t irq);
/**
 * @brief Disable an interrupt line.
 *
 * @param irq Line, see @ref PBL_IRQN.
 */
void pbl_irq_disable(pbl_irq_t irq);
/**
 * @brief Check whether an interrupt line is enabled.
 *
 * @param irq Line, see @ref PBL_IRQN.
 * @return true if enabled.
 */
bool pbl_irq_is_enabled(pbl_irq_t irq);
/**
 * @brief Mark an interrupt line pending, so its handler runs once enabled and unmasked.
 *
 * @param irq Line, see @ref PBL_IRQN.
 */
void pbl_irq_set_pending(pbl_irq_t irq);
/**
 * @brief Clear the pending state of an interrupt line.
 *
 * @param irq Line, see @ref PBL_IRQN.
 */
void pbl_irq_clear_pending(pbl_irq_t irq);

/**
 * @brief Mask every interrupt, @ref PBL_IRQ_ZERO_LATENCY ones included.
 *
 * Always inlined, like the rest of this group, for code that runs from RAM while the flash is
 * unreadable and so calls nothing. Restore with the returned key; not nestable otherwise.
 *
 * @return Key for pbl_irq_restore_all().
 */
static PBL_ALWAYS_INLINE unsigned int pbl_irq_disable_all(void) {
  return arch_irq_disable_all();
}

/**
 * @brief Restore the interrupt mask that pbl_irq_disable_all() replaced.
 *
 * @param key Value pbl_irq_disable_all() returned.
 */
static PBL_ALWAYS_INLINE void pbl_irq_restore_all(unsigned int key) {
  arch_irq_restore_all(key);
}

#ifdef CONFIG_ARCH_HAS_IRQ_WINDOW
/**
 * @brief Check for an interrupt that pbl_irq_window() would let run.
 *
 * An enabled, pending interrupt more urgent than both the kernel's own interrupts and the
 * caller's pbl_irq_lock(). Never one when every interrupt was masked already before
 * pbl_irq_disable_all().
 *
 * @param key Value pbl_irq_disable_all() returned.
 * @return true if pbl_irq_window() would run a handler.
 */
static PBL_ALWAYS_INLINE bool pbl_irq_window_pending(unsigned int key) {
  return arch_irq_window_pending(key);
}

/**
 * @brief Let the pending interrupts run, then mask every interrupt again.
 *
 * Only those more urgent than the kernel's own interrupts and the caller's pbl_irq_lock(), so
 * no thread switch happens. Call between pbl_irq_disable_all() and pbl_irq_restore_all(); the
 * handlers run from wherever they are linked.
 */
static PBL_ALWAYS_INLINE void pbl_irq_window(void) {
  arch_irq_window();
}
#endif

/** @} */
