/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/hwspinlock.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_intc_stm32_exti STM32 EXTI
 * @ingroup drivers_intc
 *
 * The extended interrupt and event controller of the STM32F4, STM32G4, STM32H7 and STM32L5, and
 * the one of the GD32E507, which has the registers of the STM32F4: each line raises an interrupt of
 * the NVIC, given by the tree, which lines may share. Configurable lines latch their edges, direct
 * ones, given with @ref PBL_IRQ_TYPE_LEVEL_HIGH, pass a peripheral interrupt through and only wake
 * the core. On an STM32H7 with two cores, which share it, a line unmasked on one core is busy for
 * the other.
 *
 * A configurable line only latches an edge while unmasked, so disabling it leaves it unmasked: an
 * edge it then takes masks it, and enabling it again raises that edge once more.
 *
 * @{
 */

/** @brief The slot of each line, @ref PBL_INTC_NO_SLOT for a line without an interrupt. */
#define PBL_INTC_STM32_EXTI_SLOTS(...) {__VA_ARGS__}

/** @brief Words of the masks of the lines: 89 lines on the STM32H7, 44 on the STM32G4, 43 on the
 * STM32L5. */
#ifdef CONFIG_DT_HAS_ST_STM32H7_EXTI_ENABLED
#define PBL_INTC_STM32_EXTI_WORDS 3U
#else
#define PBL_INTC_STM32_EXTI_WORDS 2U
#endif

/** @brief State. */
struct pbl_intc_stm32_exti_state {
  /** Lines configured as direct ones. */
  uint32_t direct[PBL_INTC_STM32_EXTI_WORDS];
  /** Lines requested and disabled. */
  uint32_t disabled[PBL_INTC_STM32_EXTI_WORDS];
  /** Configurable lines that took an edge while disabled. */
  uint32_t missed[PBL_INTC_STM32_EXTI_WORDS];
};

/** @brief STM32 EXTI. */
struct pbl_intc_stm32_exti {
  /** Interrupt controller. */
  struct pbl_intc intc;
  /** Registers. */
  uintptr_t base;
#ifdef CONFIG_HWSPINLOCK
  /** Lock of the registers shared with the other core. */
  struct pbl_hwspinlock hwlock;
#endif
  /** Interrupt of the NVIC each slot raises. */
  const uint16_t *parents;
  /** State. */
  struct pbl_intc_stm32_exti_state *state;
};

/** @brief An interrupt of the NVIC and the lines raising it. */
struct pbl_intc_stm32_exti_parent {
  /** Controller. */
  const struct pbl_intc_stm32_exti *exti;
  /** Lines. */
  uint32_t lines[PBL_INTC_STM32_EXTI_WORDS];
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_intc_ops pbl_intc_stm32_exti_ops;
void pbl_intc_stm32_exti_isr(const struct pbl_intc_stm32_exti_parent *parent);
/** @endcond */

/**
 * @brief Connect an interrupt of the NVIC to the lines raising it.
 *
 * @param sym Symbol of the controller.
 * @param _irq Interrupt.
 * @param ... Mask of the lines, as words.
 */
#define PBL_INTC_STM32_EXTI_PARENT(sym, _irq, ...)                                    \
  static const struct pbl_intc_stm32_exti_parent sym##_parent_##_irq = {              \
    .exti = &sym##_inst,                                                              \
    .lines = {__VA_ARGS__},                                                           \
  };                                                                                  \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_INTC_STM32_EXTI_IRQ_PRIO, pbl_intc_stm32_exti_isr, \
                      &sym##_parent_##_irq, 0);

/** @cond INTERNAL_HIDDEN */
#ifdef CONFIG_HWSPINLOCK
#define PBL_INTC_STM32_EXTI_HWLOCK(...) .hwlock = __VA_ARGS__,
#else
#define PBL_INTC_STM32_EXTI_HWLOCK(...)
#endif
/** @endcond */

/**
 * @brief Define the EXTI.
 *
 * Only the lines with a slot, those with an interrupt of the NVIC the tree gives a user, can be
 * requested, and have state.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Registers.
 * @param _hwlock Lock, from PBL_HWSPINLOCK(), or PBL_HWSPINLOCK_NONE.
 * @param _connect PBL_INTC_STM32_EXTI_PARENT() of each interrupt of the NVIC.
 * @param _slot_map PBL_INTC_STM32_EXTI_SLOTS() of the slot of each line.
 * @param ... Interrupt of the NVIC of each slot.
 */
#define PBL_INTC_STM32_EXTI_DEFINE(sym, _name, _base, _hwlock, _connect, _slot_map, ...)   \
  extern const struct pbl_intc_stm32_exti sym##_inst;                                      \
  static const uint8_t sym##_slots[] = _slot_map;                                          \
  static const uint16_t sym##_parents[] = {__VA_ARGS__};                                   \
  static_assert(PBL_ARRAY_SIZE(sym##_slots) <= PBL_INTC_STM32_EXTI_WORDS * 32U);           \
  static struct pbl_intc_stm32_exti_state sym##_exti_state;                                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                            \
  static struct pbl_intc_line sym##_intc_lines[PBL_ARRAY_SIZE(sym##_parents)];             \
  static uint32_t sym##_intc_enabled[PBL_DIV_ROUND_UP(PBL_ARRAY_SIZE(sym##_slots), 32U)];  \
  _connect PBL_DEVICE_INSTANCE(sym, struct pbl_intc_stm32_exti, struct pbl_intc, intc) = { \
    .intc = PBL_INTC_INIT_SLOTS(sym, _name, nullptr, nullptr, &pbl_intc_stm32_exti_ops,    \
                                sym##_intc_lines, sym##_intc_enabled, sym##_slots),        \
    .base = (_base),                                                                       \
    .parents = sym##_parents,                                                              \
    .state = &sym##_exti_state,                                                            \
    PBL_INTC_STM32_EXTI_HWLOCK(_hwlock)                                                    \
  }

/** @} */
