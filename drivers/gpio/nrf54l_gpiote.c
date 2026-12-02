/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/nrf54l_gpiote.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/nrf54l_gpiote.h>

static_assert(PBL_GPIO_NRF54L_GPIOTE_CHANNELS >= NRF54L_GPIOTE_NUM_CHANNELS);

static inline uint32_t prv_getreg(const struct pbl_gpio_nrf54l_gpiote *gpiote, uint32_t offset) {
  return pbl_readl(gpiote->base + offset);
}

static inline void prv_putreg(const struct pbl_gpio_nrf54l_gpiote *gpiote, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, gpiote->base + offset);
}

static int prv_channel_find(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                            const struct pbl_intc *intc, uint32_t hwirq) {
  for (uint32_t ch = 0U; ch < gpiote->num_channels; ch++) {
    const struct pbl_gpio_nrf54l_gpiote_channel *channel = &gpiote->state->channels[ch];

    if (channel->intc == intc && (intc == nullptr || channel->hwirq == hwirq)) {
      return (int)ch;
    }
  }

  return -ENOENT;
}

int pbl_gpio_nrf54l_gpiote_configure(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                     const struct pbl_intc *intc, uint32_t hwirq, uint32_t port,
                                     uint32_t pin, uint32_t type) {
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

  pbl_irq_lock();
  ch = prv_channel_find(gpiote, intc, hwirq);
  if (ch < 0) {
    ch = prv_channel_find(gpiote, nullptr, 0U);
    if (ch >= 0) {
      gpiote->state->channels[ch].intc = intc;
      gpiote->state->channels[ch].hwirq = (uint8_t)hwirq;
    }
  }
  pbl_irq_unlock();

  if (ch < 0) {
    return -ENOMEM;
  }

  prv_putreg(gpiote, NRF54L_GPIOTE_CONFIG_OFFSET(ch),
             PBL_FIELD_PREP(GPIOTE_CONFIG_PSEL_MASK, pin) |
                 PBL_FIELD_PREP(GPIOTE_CONFIG_PORT_MASK, port) |
                 PBL_FIELD_PREP(GPIOTE_CONFIG_POLARITY_MASK, polarity));

  return 0;
}

int pbl_gpio_nrf54l_gpiote_enable(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                  const struct pbl_intc *intc, uint32_t hwirq) {
  int ch = prv_channel_find(gpiote, intc, hwirq);

  if (ch < 0) {
    return -EINVAL;
  }

  prv_putreg(gpiote, NRF54L_GPIOTE_EVENTS_IN_OFFSET(ch), 0U);
  pbl_modifyl(GPIOTE_CONFIG_MODE_MASK,
              PBL_FIELD_PREP(GPIOTE_CONFIG_MODE_MASK, GPIOTE_CONFIG_MODE_EVENT),
              gpiote->base + NRF54L_GPIOTE_CONFIG_OFFSET(ch));
  prv_putreg(gpiote, NRF54L_GPIOTE_INTENSET_OFFSET, GPIOTE_INT_IN(ch));

  return 0;
}

int pbl_gpio_nrf54l_gpiote_disable(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                   const struct pbl_intc *intc, uint32_t hwirq) {
  int ch = prv_channel_find(gpiote, intc, hwirq);

  if (ch < 0) {
    return -EINVAL;
  }

  prv_putreg(gpiote, NRF54L_GPIOTE_INTENCLR_OFFSET, GPIOTE_INT_IN(ch));
  pbl_modifyl(GPIOTE_CONFIG_MODE_MASK, 0U, gpiote->base + NRF54L_GPIOTE_CONFIG_OFFSET(ch));
  prv_putreg(gpiote, NRF54L_GPIOTE_EVENTS_IN_OFFSET(ch), 0U);

  return 0;
}

void pbl_gpio_nrf54l_gpiote_free(const struct pbl_gpio_nrf54l_gpiote *gpiote,
                                 const struct pbl_intc *intc, uint32_t hwirq) {
  int ch = prv_channel_find(gpiote, intc, hwirq);

  if (ch < 0) {
    return;
  }

  prv_putreg(gpiote, NRF54L_GPIOTE_CONFIG_OFFSET(ch), 0U);
  gpiote->state->channels[ch].intc = nullptr;
}

void pbl_gpio_nrf54l_gpiote_irq_handler(const struct pbl_gpio_nrf54l_gpiote *gpiote) {
  uint32_t inten = prv_getreg(gpiote, NRF54L_GPIOTE_INTENSET_OFFSET);

  for (uint32_t ch = 0U; ch < gpiote->num_channels; ch++) {
    const struct pbl_gpio_nrf54l_gpiote_channel *channel = &gpiote->state->channels[ch];

    if ((inten & GPIOTE_INT_IN(ch)) == 0U ||
        prv_getreg(gpiote, NRF54L_GPIOTE_EVENTS_IN_OFFSET(ch)) == 0U) {
      continue;
    }

    prv_putreg(gpiote, NRF54L_GPIOTE_EVENTS_IN_OFFSET(ch), 0U);
    (void)prv_getreg(gpiote, NRF54L_GPIOTE_EVENTS_IN_OFFSET(ch));

    if (channel->intc != nullptr) {
      pbl_intc_dispatch(channel->intc, channel->hwirq);
    }
  }
}

int pbl_gpio_nrf54l_gpiote_init(const struct pbl_device *dev) {
  const struct pbl_gpio_nrf54l_gpiote *gpiote =
      PBL_CONTAINER_OF(dev, const struct pbl_gpio_nrf54l_gpiote, dev);

  if (gpiote->num_channels > PBL_GPIO_NRF54L_GPIOTE_CHANNELS) {
    return -EINVAL;
  }

  pbl_irq_enable(gpiote->irq);

  return 0;
}

#include PBL_DT_INSTANCES(nordic_nrf54l15_gpiote)
