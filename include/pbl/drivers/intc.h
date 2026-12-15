/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_intc Interrupt controller
 * @ingroup drivers
 * @brief Secondary interrupt controller class.
 *
 * A secondary interrupt controller, a GPIO port or a peripheral that funnels several interrupt
 * sources into one SoC line, is a struct pbl_intc device. SoC lines themselves are bound at
 * build time with PBL_IRQ_CONNECT() (see @ref kernel_irq) and are not part of this class.
 *
 * A consumer holds a struct pbl_irq_spec naming the controller, the line on it and its trigger
 * type, as wired on the board, and lists the controller among its device dependencies. It
 * requests the line once and enables it while it wants interrupts:
 *
 * @code{.c}
 * .int1 = PBL_IRQ_SPEC(&dt_gpio1_intc, 38, PBL_IRQ_TYPE_EDGE_RISING),
 *
 * static void prv_int1_handler(void *arg) {
 *   // ISR context
 * }
 *
 * pbl_intc_request(&dev->int1, prv_int1_handler, dev);
 * pbl_intc_enable(&dev->int1);
 * @endcode
 *
 * The controller driver calls pbl_intc_dispatch() from its SoC interrupt handler for each
 * pending line.
 * @{
 */

/**
 * @name Trigger types
 * Physical trigger of a line, as wired on the board.
 * @{
 */
/** Rising edge. */
#define PBL_IRQ_TYPE_EDGE_RISING 1U
/** Falling edge. */
#define PBL_IRQ_TYPE_EDGE_FALLING 2U
/** Both edges. */
#define PBL_IRQ_TYPE_EDGE_BOTH (PBL_IRQ_TYPE_EDGE_RISING | PBL_IRQ_TYPE_EDGE_FALLING)
/** High level. */
#define PBL_IRQ_TYPE_LEVEL_HIGH 4U
/** Low level. */
#define PBL_IRQ_TYPE_LEVEL_LOW 8U
/** @} */

/** @brief Line handler, called in ISR context. */
typedef void (*pbl_intc_handler_t)(void *arg);

struct pbl_intc;

/** @brief An interrupt line, as used by a consumer. */
struct pbl_irq_spec {
  /** Controller, NULL if not connected. */
  const struct pbl_intc *intc;
  /** Line number on the controller. */
  uint16_t hwirq;
  /** Trigger type. */
  uint8_t type;
};

/**
 * @brief Initializer for a struct pbl_irq_spec.
 *
 * @param _intc Interrupt controller.
 * @param _hwirq Line number on the controller.
 * @param _type Trigger type.
 */
#define PBL_IRQ_SPEC(_intc, _hwirq, _type) {.intc = (_intc), .hwirq = (_hwirq), .type = (_type)}

/** @brief Initializer for a struct pbl_irq_spec of a line that is not connected. */
#define PBL_IRQ_SPEC_NONE {.intc = nullptr}

/**
 * @brief Check whether an interrupt line is connected.
 *
 * @param spec Line.
 * @return True if the line has a controller.
 */
static inline bool pbl_irq_spec_is_connected(const struct pbl_irq_spec *spec) {
  return spec->intc != nullptr;
}

/**
 * @brief Install the handler of a line and set its trigger type.
 *
 * The line is left disabled.
 *
 * @param spec Line, on a ready controller.
 * @param handler Handler, called in ISR context.
 * @param arg Handler argument.
 * @return 0, @c -EBUSY if the line is already requested, @c -EINVAL for an invalid line or type,
 * @c -ENOTSUP if the controller does not support the type, or another negative errno.
 */
int pbl_intc_request(const struct pbl_irq_spec *spec, pbl_intc_handler_t handler, void *arg);

/**
 * @brief Disable a line and remove its handler.
 *
 * @param spec Requested line.
 * @return 0, @c -EINVAL if the line is not requested, or another negative errno.
 */
int pbl_intc_free(const struct pbl_irq_spec *spec);

/**
 * @brief Enable a requested line.
 *
 * @param spec Requested line.
 * @return 0, @c -EINVAL if the line is not requested, or another negative errno.
 */
int pbl_intc_enable(const struct pbl_irq_spec *spec);

/**
 * @brief Disable a requested line.
 *
 * @param spec Requested line.
 * @return 0, @c -EINVAL if the line is not requested, or another negative errno.
 */
int pbl_intc_disable(const struct pbl_irq_spec *spec);

/**
 * @brief Let a requested line wake the system from power-off, or stop it.
 *
 * The controller arms the line when the SoC powers off, whatever its trigger type. With
 * @ref PBL_IRQ_TYPE_LEVEL_HIGH or @ref PBL_IRQ_TYPE_LEVEL_LOW it wakes the system on that level,
 * at once if the line is already at it. With @ref PBL_IRQ_TYPE_EDGE_BOTH it wakes the system on a
 * change from the level at power-off.
 *
 * @param spec Requested line.
 * @param type Wake type, or 0 for the line not to wake the system.
 * @return 0, @c -EINVAL if the line is not requested or for an invalid type, @c -ENOTSUP if the
 * controller cannot wake the system on it, or another negative errno.
 */
int pbl_intc_set_wake(const struct pbl_irq_spec *spec, uint32_t type);

/**
 * @brief Raise a requested line by software, as if the device behind it had.
 *
 * The handler runs from the interrupt of the line, once enabled.
 *
 * @param spec Requested line.
 * @return 0, @c -EINVAL if the line is not requested, @c -ENOTSUP if the controller cannot raise
 * it, or another negative errno.
 */
int pbl_intc_trigger(const struct pbl_irq_spec *spec);

/**
 * @brief Drop what a requested line latched, as an edge while it was disabled.
 *
 * A line enabled afterwards only fires for what comes next.
 *
 * @param spec Requested line.
 * @return 0, @c -EINVAL if the line is not requested, @c -ENOTSUP if the controller cannot drop
 * it, or another negative errno.
 */
int pbl_intc_clear_pending(const struct pbl_irq_spec *spec);

/** @} */
