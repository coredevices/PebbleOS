/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_gpio_nrf54l_gpiote nRF54L GPIOTE
 * @ingroup drivers_gpio
 * @brief GPIO tasks and events of the nRF54L SoCs.
 *
 * Its channels raise the interrupt lines of the controllers of the GPIO ports that refer to it.
 * @{
 */

/** @brief Most channels of a GPIOTE. */
#define PBL_GPIO_NRF54L_GPIOTE_CHANNELS 8U

/** @brief Owner of a GPIOTE channel. */
struct pbl_gpio_nrf54l_gpiote_channel {
  /** Controller of the line, nullptr when free. */
  const struct pbl_intc *intc;
  /** Line of the controller. */
  uint8_t hwirq;
};

/** @brief GPIOTE state. */
struct pbl_gpio_nrf54l_gpiote_state {
  /** Owner of each channel. */
  struct pbl_gpio_nrf54l_gpiote_channel channels[PBL_GPIO_NRF54L_GPIOTE_CHANNELS];
};

/** @brief nRF54L GPIOTE. */
struct pbl_gpio_nrf54l_gpiote {
  /** Device. */
  struct pbl_device dev;
  /** State. */
  struct pbl_gpio_nrf54l_gpiote_state *state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt. */
  pbl_irq_t irq;
  /** Number of channels. */
  uint8_t num_channels;
};

/**
 * @brief Bind a channel to a pin, for a line of an interrupt controller.
 *
 * The channel stays allocated to the line until it is freed.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 * @param port Port number of the pin.
 * @param pin Pin.
 * @param type Edge, PBL_IRQ_TYPE_EDGE_*.
 * @return 0, @c -ENOTSUP for a level or @c -ENOMEM if all channels are in use.
 */
int pbl_gpio_nrf54l_gpiote_configure(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                     const struct pbl_intc *intc, uint32_t hwirq, uint32_t port,
                                     uint32_t pin, uint32_t type);

/**
 * @brief Raise the events of the channel of a line.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 * @return 0 or @c -EINVAL if the line has no channel.
 */
int pbl_gpio_nrf54l_gpiote_enable(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                  const struct pbl_intc *intc, uint32_t hwirq);

/**
 * @brief Stop the events of the channel of a line, leaving its input unsensed.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 * @return 0 or @c -EINVAL if the line has no channel.
 */
int pbl_gpio_nrf54l_gpiote_disable(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                   const struct pbl_intc *intc, uint32_t hwirq);

/**
 * @brief Unbind the channel of a line, leaving it to others.
 *
 * @param gpiote GPIOTE.
 * @param intc Controller of the line.
 * @param hwirq Line.
 */
void pbl_gpio_nrf54l_gpiote_free(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                 const struct pbl_intc *intc, uint32_t hwirq);

/** @cond INTERNAL_HIDDEN */
int pbl_gpio_nrf54l_gpiote_init(const struct pbl_device *dev);
void pbl_gpio_nrf54l_gpiote_irq_handler(const struct pbl_gpio_nrf54l_gpiote *gpiote);
/** @endcond */

/**
 * @brief Define an nRF54L GPIOTE.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt.
 * @param _num_channels Number of channels.
 */
#define PBL_GPIO_NRF54L_GPIOTE_DEFINE(sym, _name, _base, _irq, _num_channels) \
  PBL_DEVICE_STATE_DEFINE(sym);                                               \
  static struct pbl_gpio_nrf54l_gpiote_state sym##_gpiote_state;              \
  const struct pbl_gpio_nrf54l_gpiote sym = {                                 \
    .dev = PBL_DEVICE_INIT(sym, _name, pbl_gpio_nrf54l_gpiote_init, nullptr), \
    .state = &sym##_gpiote_state,                                             \
    .base = (_base),                                                          \
    .irq = (_irq),                                                            \
    .num_channels = (_num_channels),                                          \
  };                                                                          \
  PBL_DEVICE_REGISTER(sym, &sym.dev);                                         \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_GPIO_NRF54L_GPIOTE_IRQ_PRIO,               \
                      pbl_gpio_nrf54l_gpiote_irq_handler, &sym, 0)

/** @} */
