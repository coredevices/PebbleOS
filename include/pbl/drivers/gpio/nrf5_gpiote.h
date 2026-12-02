/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_gpio_nrf5_gpiote nRF5 GPIOTE
 * @ingroup drivers_gpio
 * @brief GPIO tasks and events of the nRF5 SoCs.
 *
 * Its channels raise the interrupt lines of the GPIO ports' controllers, and drive pins from tasks
 * for other drivers.
 * @{
 */

/** @brief Number of GPIOTE channels. */
#define PBL_GPIO_NRF5_GPIOTE_CHANNELS 8U

/** @brief Owner of a GPIOTE channel. */
struct pbl_gpio_nrf5_gpiote_channel {
  /** Controller of the line, nullptr when free or reserved. */
  const struct pbl_intc *intc;
  /** Line of the controller. */
  uint8_t hwirq;
  /** Whether a driver reserved the channel for its tasks. */
  bool reserved;
};

/** @brief GPIOTE state. */
struct pbl_gpio_nrf5_gpiote_state {
  /** Owner of each channel. */
  struct pbl_gpio_nrf5_gpiote_channel channels[PBL_GPIO_NRF5_GPIOTE_CHANNELS];
};

/** @brief nRF5 GPIOTE. */
struct pbl_gpio_nrf5_gpiote {
  /** Device. */
  struct pbl_device dev;
  /** State. */
  struct pbl_gpio_nrf5_gpiote_state *state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt. */
  pbl_irq_t irq;
};

/**
 * @brief Allocate a channel for the tasks of a driver.
 *
 * @param gpiote GPIOTE.
 * @param[out] channel Allocated channel.
 * @return 0 or @c -ENOMEM if all channels are in use.
 */
int pbl_gpio_nrf5_gpiote_alloc(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t *channel);

/**
 * @brief Drive a pin from the tasks of an allocated channel.
 *
 * @param gpiote GPIOTE.
 * @param channel Channel from pbl_gpio_nrf5_gpiote_alloc().
 * @param psel Absolute pin.
 */
void pbl_gpio_nrf5_gpiote_task_configure(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t channel,
                                         uint32_t psel);

/**
 * @brief Drive the pin of a task channel high or low.
 *
 * @param gpiote GPIOTE.
 * @param channel Task channel.
 * @param high Whether to drive it high.
 */
void pbl_gpio_nrf5_gpiote_task_trigger(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t channel,
                                       bool high);

/**
 * @brief Address of the task driving the pin of a task channel high or low, for PPI.
 *
 * @param gpiote GPIOTE.
 * @param channel Task channel.
 * @param high Whether the task drives it high.
 * @return Task address.
 */
uintptr_t pbl_gpio_nrf5_gpiote_task_addr(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t channel,
                                         bool high);

/**
 * @brief Bind a channel to a pin, for a line of an interrupt controller.
 *
 * The channel stays allocated to the line until it is freed.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 * @param psel Absolute pin.
 * @param type Edge, PBL_IRQ_TYPE_EDGE_*.
 * @return 0, @c -ENOTSUP for a level or @c -ENOMEM if all channels are in use.
 */
int pbl_gpio_nrf5_gpiote_configure(const struct pbl_gpio_nrf5_gpiote *gpiote,
                                   const struct pbl_intc *intc, uint32_t hwirq, uint32_t psel,
                                   uint32_t type);

/**
 * @brief Raise the events of the channel of a line.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 * @return 0 or @c -EINVAL if the line has no channel.
 */
int pbl_gpio_nrf5_gpiote_enable(const struct pbl_gpio_nrf5_gpiote *gpiote,
                                const struct pbl_intc *intc, uint32_t hwirq);

/**
 * @brief Stop the events of the channel of a line, leaving its input unsensed.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 * @return 0 or @c -EINVAL if the line has no channel.
 */
int pbl_gpio_nrf5_gpiote_disable(const struct pbl_gpio_nrf5_gpiote *gpiote,
                                 const struct pbl_intc *intc, uint32_t hwirq);

/**
 * @brief Unbind the channel of a line, leaving it to others.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 */
void pbl_gpio_nrf5_gpiote_free(const struct pbl_gpio_nrf5_gpiote *gpiote,
                               const struct pbl_intc *intc, uint32_t hwirq);

/** @cond INTERNAL_HIDDEN */
int pbl_gpio_nrf5_gpiote_init(const struct pbl_device *dev);
void pbl_gpio_nrf5_gpiote_irq_handler(const struct pbl_gpio_nrf5_gpiote *gpiote);
/** @endcond */

/**
 * @brief Define an nRF5 GPIOTE.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt.
 */
#define PBL_GPIO_NRF5_GPIOTE_DEFINE(sym, _name, _base, _irq)                                    \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                 \
  static struct pbl_gpio_nrf5_gpiote_state sym##_gpiote_state;                                  \
  const struct pbl_gpio_nrf5_gpiote sym = {                                                     \
    .dev = PBL_DEVICE_INIT(sym, _name, pbl_gpio_nrf5_gpiote_init, nullptr),                     \
    .state = &sym##_gpiote_state,                                                               \
    .base = (_base),                                                                            \
    .irq = (_irq),                                                                              \
  };                                                                                            \
  PBL_DEVICE_REGISTER(sym, &sym.dev);                                                           \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_GPIO_NRF5_GPIOTE_IRQ_PRIO, pbl_gpio_nrf5_gpiote_irq_handler, \
                      &sym, 0)

/** @} */
