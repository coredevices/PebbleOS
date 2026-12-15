/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/intc.h>

/**
 * @defgroup drivers_intc_driver Interrupt controller drivers
 * @ingroup drivers_intc
 * @brief Interface for interrupt controller drivers.
 *
 * A driver embeds a struct pbl_intc in its instance, sets it up with PBL_INTC_STATE_DEFINE() and
 * PBL_INTC_INIT(), implements the struct pbl_intc_ops the class calls, and calls
 * pbl_intc_dispatch() for each pending line.
 * @{
 */

/** @brief Class of the interrupt controllers. */
extern const struct pbl_device_class pbl_intc_class;

/** @brief Interrupt controller driver operations, called with interrupts locked. */
struct pbl_intc_ops {
  /** Set the trigger type of a disabled line. Returns 0, @c -ENOTSUP or a negative errno. */
  int (*configure)(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type);
  /** Unmask a line. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_intc *intc, uint32_t hwirq);
  /** Mask a line. Returns 0 or a negative errno. */
  int (*disable)(const struct pbl_intc *intc, uint32_t hwirq);
  /**
   * Make a line a wake source from power-off with a wake type (see pbl_intc_set_wake()), or not
   * with 0. Optional. Returns 0, @c -ENOTSUP or a negative errno.
   */
  int (*set_wake)(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type);
  /** Release what configure() took for a disabled line, and its wake setting. Optional. */
  void (*free)(const struct pbl_intc *intc, uint32_t hwirq);
  /** Raise a line by software. Optional. Returns 0, @c -ENOTSUP or a negative errno. */
  int (*trigger)(const struct pbl_intc *intc, uint32_t hwirq);
  /** Drop what a line latched. Optional. Returns 0, @c -ENOTSUP or a negative errno. */
  int (*clear_pending)(const struct pbl_intc *intc, uint32_t hwirq);
};

/** @brief Runtime state of a line. */
struct pbl_intc_line {
  /** Handler, NULL if the line is free. */
  pbl_intc_handler_t handler;
  /** Handler argument. */
  void *arg;
};

/** @brief An interrupt controller. */
struct pbl_intc {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_intc_ops *ops;
  /** State of each line, or of each line with a slot. */
  struct pbl_intc_line *lines;
  /** Controller holding each line, for controllers sharing their lines, or NULL. */
  const struct pbl_intc **owners;
  /** Slot in lines of each line, PBL_INTC_NO_SLOT for none, or NULL for a slot per line. */
  const uint8_t *slots;
  /** Enabled lines, one bit each. */
  uint32_t *enabled;
  /** Number of lines. */
  uint16_t num_irqs;
};

/** @brief Slot of a line that cannot be requested. */
#define PBL_INTC_NO_SLOT UINT8_MAX

/**
 * @brief The state of a line, or NULL for a line out of range or without a slot.
 *
 * @param intc Controller.
 * @param hwirq Line.
 */
static inline struct pbl_intc_line *pbl_intc_line(const struct pbl_intc *intc, uint32_t hwirq) {
  if (hwirq >= intc->num_irqs) {
    return nullptr;
  }

  if (intc->slots == nullptr) {
    return &intc->lines[hwirq];
  }

  return intc->slots[hwirq] == PBL_INTC_NO_SLOT ? nullptr : &intc->lines[intc->slots[hwirq]];
}

/**
 * @brief Define the class state of interrupt controller @p sym, for the driver's define macro.
 *
 * @param sym Symbol of the controller instance.
 * @param _num_irqs Number of lines.
 */
#define PBL_INTC_STATE_DEFINE(sym, _num_irqs)              \
  PBL_DEVICE_STATE_DEFINE(sym);                            \
  static struct pbl_intc_line sym##_intc_lines[_num_irqs]; \
  static uint32_t sym##_intc_enabled[PBL_DIV_ROUND_UP(_num_irqs, 32U)]

/**
 * @brief Initializer for the struct pbl_intc of controller @p sym, with the line state given.
 *
 * For controllers whose lines are those of one set, a line being taken by one controller at a
 * time, as the ports of a pin controller each line of its EXTI serves: they share the state of
 * the lines, and a line one of them took is busy for the others, which cannot free, mask or
 * otherwise act on it.
 *
 * @param sym Symbol of the controller instance, with its device state defined by
 * PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _lines Array of the struct pbl_intc_line of each line.
 * @param _enabled Array of the enabled lines, a bit each.
 * @param _owners Array of the controller holding each line, shared as @p _lines, or NULL for
 * lines of this controller alone.
 */
#define PBL_INTC_INIT_LINES(sym, _name, _init, _parent, _ops, _lines, _enabled, _owners) \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_intc_class),           \
    .ops = (_ops),                                                                       \
    .lines = (_lines),                                                                   \
    .enabled = (_enabled),                                                               \
    .owners = (_owners),                                                                 \
    .num_irqs = PBL_ARRAY_SIZE(_lines),                                                  \
  }

/**
 * @brief Initializer for the struct pbl_intc of controller @p sym, with state for some lines.
 *
 * For controllers of many lines a few of which can be used, as those the tree gives a user:
 * only the lines with a slot can be requested, and have state.
 *
 * @param sym Symbol of the controller instance, with its device state defined by
 * PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _lines Array of the struct pbl_intc_line of each slot.
 * @param _enabled Array of the enabled lines, a bit each.
 * @param _slots Array of the slot of each line, @ref PBL_INTC_NO_SLOT for none.
 */
#define PBL_INTC_INIT_SLOTS(sym, _name, _init, _parent, _ops, _lines, _enabled, _slots) \
  {                                                                                     \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_intc_class),          \
    .ops = (_ops),                                                                      \
    .lines = (_lines),                                                                  \
    .slots = (_slots),                                                                  \
    .enabled = (_enabled),                                                              \
    .num_irqs = PBL_ARRAY_SIZE(_slots),                                                 \
  }

/**
 * @brief Initializer for the struct pbl_intc of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_INTC_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_INTC_INIT(sym, _name, _init, _parent, _ops)                                       \
  PBL_INTC_INIT_LINES(sym, _name, _init, _parent, _ops, sym##_intc_lines, sym##_intc_enabled, \
                      nullptr)

/**
 * @brief Run the handler of a pending line.
 *
 * A line without a handler is disabled.
 *
 * @param intc Controller.
 * @param hwirq Pending line.
 */
void pbl_intc_dispatch(const struct pbl_intc *intc, uint32_t hwirq);

/** @} */
