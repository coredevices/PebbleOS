/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/nrf5_gpiote.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/nrf52_gpiote.h>

static inline uint32_t prv_getreg(const struct pbl_gpio_nrf5_gpiote *gpiote, uint32_t offset) {
  return pbl_readl(gpiote->base + offset);
}

static inline void prv_putreg(const struct pbl_gpio_nrf5_gpiote *gpiote, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, gpiote->base + offset);
}

static bool prv_is_free(const struct pbl_gpio_nrf5_gpiote_channel *channel) {
  return channel->intc == nullptr && !channel->reserved;
}

static int prv_channel_find(const struct pbl_gpio_nrf5_gpiote *gpiote, const struct pbl_intc *intc,
                            uint32_t hwirq) {
  for (uint32_t ch = 0U; ch < PBL_GPIO_NRF5_GPIOTE_CHANNELS; ch++) {
    const struct pbl_gpio_nrf5_gpiote_channel *channel = &gpiote->state->channels[ch];

    if (channel->intc == intc && channel->hwirq == hwirq) {
      return (int)ch;
    }
  }

  return -ENOENT;
}

static int prv_channel_alloc(const struct pbl_gpio_nrf5_gpiote *gpiote) {
  for (uint32_t ch = 0U; ch < PBL_GPIO_NRF5_GPIOTE_CHANNELS; ch++) {
    if (prv_is_free(&gpiote->state->channels[ch])) {
      return (int)ch;
    }
  }

  return -ENOMEM;
}

int pbl_gpio_nrf5_gpiote_alloc(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t *channel) {
  int ch;

  pbl_irq_lock();
  ch = prv_channel_alloc(gpiote);
  if (ch >= 0) {
    gpiote->state->channels[ch].reserved = true;
  }
  pbl_irq_unlock();

  if (ch < 0) {
    return ch;
  }

  *channel = (uint8_t)ch;

  return 0;
}

void pbl_gpio_nrf5_gpiote_task_configure(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t channel,
                                         uint32_t psel) {
  prv_putreg(gpiote, NRF52_GPIOTE_CONFIG_OFFSET(channel),
             PBL_FIELD_PREP(GPIOTE_CONFIG_MODE_MASK, GPIOTE_CONFIG_MODE_TASK) |
                 PBL_FIELD_PREP(GPIOTE_CONFIG_PSEL_MASK, psel % 32U) |
                 (psel >= 32U ? GPIOTE_CONFIG_PORT : 0U));
}

uintptr_t pbl_gpio_nrf5_gpiote_task_addr(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t channel,
                                         bool high) {
  return gpiote->base +
         (high ? NRF52_GPIOTE_TASKS_SET_OFFSET(channel) : NRF52_GPIOTE_TASKS_CLR_OFFSET(channel));
}

void pbl_gpio_nrf5_gpiote_task_trigger(const struct pbl_gpio_nrf5_gpiote *gpiote, uint8_t channel,
                                       bool high) {
  pbl_writel(1U, pbl_gpio_nrf5_gpiote_task_addr(gpiote, channel, high));
}

int pbl_gpio_nrf5_gpiote_configure(const struct pbl_gpio_nrf5_gpiote *gpiote,
                                   const struct pbl_intc *intc, uint32_t hwirq, uint32_t psel,
                                   uint32_t type) {
  uint32_t polarity;
  int ch;

  switch (type) {
    case PBL_IRQ_TYPE_EDGE_RISING:
      polarity = GPIOTE_CONFIG_POLARITY_LOTOHI;
      break;
    case PBL_IRQ_TYPE_EDGE_FALLING:
      polarity = GPIOTE_CONFIG_POLARITY_HITOLO;
      break;
    case PBL_IRQ_TYPE_EDGE_BOTH:
      polarity = GPIOTE_CONFIG_POLARITY_TOGGLE;
      break;
    default:
      return -ENOTSUP;
  }

  ch = prv_channel_find(gpiote, intc, hwirq);
  if (ch < 0) {
    ch = prv_channel_alloc(gpiote);
    if (ch < 0) {
      return ch;
    }
    gpiote->state->channels[ch].intc = intc;
    gpiote->state->channels[ch].hwirq = (uint8_t)hwirq;
  }

  prv_putreg(gpiote, NRF52_GPIOTE_CONFIG_OFFSET(ch),
             PBL_FIELD_PREP(GPIOTE_CONFIG_PSEL_MASK, psel % 32U) |
                 (psel >= 32U ? GPIOTE_CONFIG_PORT : 0U) |
                 PBL_FIELD_PREP(GPIOTE_CONFIG_POLARITY_MASK, polarity));

  return 0;
}

int pbl_gpio_nrf5_gpiote_enable(const struct pbl_gpio_nrf5_gpiote *gpiote,
                                const struct pbl_intc *intc, uint32_t hwirq) {
  int ch = prv_channel_find(gpiote, intc, hwirq);

  if (ch < 0) {
    return -EINVAL;
  }

  prv_putreg(gpiote, NRF52_GPIOTE_EVENTS_IN_OFFSET(ch), 0U);
  pbl_modifyl(GPIOTE_CONFIG_MODE_MASK,
              PBL_FIELD_PREP(GPIOTE_CONFIG_MODE_MASK, GPIOTE_CONFIG_MODE_EVENT),
              gpiote->base + NRF52_GPIOTE_CONFIG_OFFSET(ch));
  prv_putreg(gpiote, NRF52_GPIOTE_INTENSET_OFFSET, GPIOTE_INT_IN(ch));

  return 0;
}

// Event mode keeps the input sensed, so a disabled line also leaves it
int pbl_gpio_nrf5_gpiote_disable(const struct pbl_gpio_nrf5_gpiote *gpiote,
                                 const struct pbl_intc *intc, uint32_t hwirq) {
  int ch = prv_channel_find(gpiote, intc, hwirq);

  if (ch < 0) {
    return -EINVAL;
  }

  prv_putreg(gpiote, NRF52_GPIOTE_INTENCLR_OFFSET, GPIOTE_INT_IN(ch));
  pbl_modifyl(GPIOTE_CONFIG_MODE_MASK, 0U, gpiote->base + NRF52_GPIOTE_CONFIG_OFFSET(ch));
  prv_putreg(gpiote, NRF52_GPIOTE_EVENTS_IN_OFFSET(ch), 0U);

  return 0;
}

// GPIOTE has few channels, so one a line no longer needs goes back to the others
void pbl_gpio_nrf5_gpiote_free(const struct pbl_gpio_nrf5_gpiote *gpiote,
                               const struct pbl_intc *intc, uint32_t hwirq) {
  int ch = prv_channel_find(gpiote, intc, hwirq);

  if (ch < 0) {
    return;
  }

  prv_putreg(gpiote, NRF52_GPIOTE_CONFIG_OFFSET(ch), 0U);
  gpiote->state->channels[ch].intc = nullptr;
}

void pbl_gpio_nrf5_gpiote_irq_handler(const struct pbl_gpio_nrf5_gpiote *gpiote) {
  uint32_t inten = prv_getreg(gpiote, NRF52_GPIOTE_INTENSET_OFFSET);

  for (uint32_t ch = 0U; ch < PBL_GPIO_NRF5_GPIOTE_CHANNELS; ch++) {
    const struct pbl_gpio_nrf5_gpiote_channel *channel = &gpiote->state->channels[ch];

    if ((inten & GPIOTE_INT_IN(ch)) == 0U ||
        prv_getreg(gpiote, NRF52_GPIOTE_EVENTS_IN_OFFSET(ch)) == 0U) {
      continue;
    }

    prv_putreg(gpiote, NRF52_GPIOTE_EVENTS_IN_OFFSET(ch), 0U);
    (void)prv_getreg(gpiote, NRF52_GPIOTE_EVENTS_IN_OFFSET(ch));

    if (channel->intc != nullptr) {
      pbl_intc_dispatch(channel->intc, channel->hwirq);
    }
  }
}

int pbl_gpio_nrf5_gpiote_init(const struct pbl_device *dev) {
  const struct pbl_gpio_nrf5_gpiote *gpiote =
      PBL_CONTAINER_OF(dev, const struct pbl_gpio_nrf5_gpiote, dev);

  pbl_irq_enable(gpiote->irq);

  return 0;
}

#include PBL_DT_INSTANCES(nordic_nrf52832_gpiote)
