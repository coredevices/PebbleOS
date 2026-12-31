/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/intc.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_mmc, CONFIG_DRIVER_MMC_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_mmc_host_class, "mmc");

// For a card detect pin to follow its pull
#define CD_PULL_US 50U

static void prv_detect(struct pbl_work *work) {
  struct pbl_delayed_work *dwork = PBL_CONTAINER_OF(work, struct pbl_delayed_work, work);
  struct pbl_mmc_host_state *state = PBL_CONTAINER_OF(dwork, struct pbl_mmc_host_state, detect);
  struct pbl_mmc_listener *l;

  // Listeners are only ever added, and claim the host
  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  l = state->listeners;
  pbl_mutex_unlock(&state->lock);

  for (; l != nullptr; l = l->next) {
    l->card_detect_changed(state->host, l);
  }
}

static void prv_cd_edge(void *arg) {
  pbl_mmc_detect_change(arg);
}

static int prv_cd_init(const struct pbl_mmc_host *host) {
  struct pbl_irq_spec irq;
  int ret;

  ret = pbl_gpio_configure(&host->cd, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  // A host that is polled anyway, or a pin that cannot interrupt, is read on each poll
  if ((host->caps.flags & PBL_MMC_CAP_NEEDS_POLL) != 0U) {
    return 0;
  }

  ret = pbl_gpio_to_irq(&host->cd, PBL_IRQ_TYPE_EDGE_BOTH, &irq);
  if (ret == -ENOTSUP) {
    host->state->poll = true;
    return 0;
  }
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&irq, prv_cd_edge, (void *)host);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_enable(&irq);
}

int pbl_mmc_host_dev_init(const struct pbl_device *dev) {
  const struct pbl_mmc_host *host = PBL_CONTAINER_OF(dev, const struct pbl_mmc_host, dev);
  int ret;

  host->state->host = host;
  host->state->listeners = nullptr;
  host->state->poll = false;
  host->state->cd_saving = false;
  host->state->sdio_irq = nullptr;
  pbl_delayed_work_init(&host->state->detect, prv_detect);

  if (host->ops->init != nullptr) {
    ret = host->ops->init(host);
    if (ret != 0) {
      return ret;
    }
  }

  if (pbl_gpio_is_connected(&host->cd)) {
    return prv_cd_init(host);
  }

  return 0;
}

void pbl_mmc_detect_change(const struct pbl_mmc_host *host) {
  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &host->state->detect,
                                    PBL_MSEC(host->cd_debounce_ms));
}

static int prv_cd_pull(const struct pbl_mmc_host *host, bool on) {
  struct pbl_gpio cd = host->cd;

  if (!on) {
    cd.flags &= ~(PBL_GPIO_PULL_UP | PBL_GPIO_PULL_DOWN);
  }

  return pbl_gpio_configure(&cd, PBL_GPIO_INPUT);
}

int pbl_mmc_set_cd_saving(const struct pbl_mmc_host *host, bool on) {
  struct pbl_irq_spec irq;
  int ret;

  if (!pbl_gpio_is_connected(&host->cd) ||
      (host->cd.flags & (PBL_GPIO_PULL_UP | PBL_GPIO_PULL_DOWN)) == 0U) {
    return -ENOTSUP;
  }

  if (host->state->cd_saving == on) {
    return 0;
  }

  // Not to take the pull going for a change
  ret = pbl_gpio_to_irq(&host->cd, PBL_IRQ_TYPE_EDGE_BOTH, &irq);
  if (ret != 0) {
    return ret;
  }

  if (on) {
    ret = pbl_intc_disable(&irq);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_cd_pull(host, !on);
  if (ret != 0) {
    return ret;
  }
  host->state->cd_saving = on;

  if (on) {
    return 0;
  }

  pbl_busy_wait_us(CD_PULL_US);

  return pbl_intc_enable(&irq);
}

static int prv_cd_get_saving(const struct pbl_mmc_host *host) {
  int ret;

  ret = prv_cd_pull(host, true);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(CD_PULL_US);

  ret = pbl_gpio_get(&host->cd);
  (void)prv_cd_pull(host, false);

  return ret;
}

int pbl_mmc_get_cd(const struct pbl_mmc_host *host) {
  int ret;

  if (!pbl_device_is_ready(&host->dev)) {
    return -ENODEV;
  }

  if (pbl_gpio_is_connected(&host->cd)) {
    ret = host->state->cd_saving ? prv_cd_get_saving(host) : pbl_gpio_get(&host->cd);
    return (ret < 0) ? ret : (ret != 0);
  }

  if (host->ops->get_cd != nullptr) {
    return host->ops->get_cd(host);
  }

  return -ENOSYS;
}

void pbl_mmc_add_listener(const struct pbl_mmc_host *host, struct pbl_mmc_listener *listener) {
  pbl_mutex_lock(&host->state->lock, PBL_FOREVER);
  listener->next = host->state->listeners;
  host->state->listeners = listener;
  pbl_mutex_unlock(&host->state->lock);
}

void pbl_mmc_get_caps(const struct pbl_mmc_host *host, struct pbl_mmc_caps *caps) {
  *caps = host->caps;
  if (host->state->poll) {
    caps->flags |= PBL_MMC_CAP_NEEDS_POLL;
  }
}

int pbl_mmc_claim(const struct pbl_mmc_host *host) {
  if (!pbl_device_is_ready(&host->dev)) {
    return -ENODEV;
  }

  pbl_mutex_lock(&host->state->lock, PBL_FOREVER);

  return 0;
}

void pbl_mmc_release(const struct pbl_mmc_host *host) {
  pbl_mutex_unlock(&host->state->lock);
}

int pbl_mmc_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  pbl_mutex_assert_held(&host->state->lock, true);

  if ((ios->bus_width != 1U && ios->bus_width != 4U && ios->bus_width != 8U) ||
      ios->bus_width > host->caps.bus_width) {
    return -EINVAL;
  }

  return host->ops->set_ios(host, ios);
}

int pbl_mmc_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                    const struct pbl_mmc_data *data) {
  int ret;

  pbl_mutex_assert_held(&host->state->lock, true);

  if (data != nullptr &&
      (data->blocks == 0U || data->blocks > host->caps.max_blocks || data->blksz == 0U ||
       (data->blksz % 4U) != 0U || ((uintptr_t)data->buf % PBL_MMC_DATA_ALIGN) != 0U)) {
    return -EINVAL;
  }

  ret = host->ops->request(host, cmd, data);
  if (ret != 0) {
    PBL_LOG_DBG("CMD%u failed (%d)", cmd->opcode, ret);
  }

  return ret;
}

int pbl_mmc_sdio_irq_enable(const struct pbl_mmc_host *host, pbl_mmc_sdio_irq_handler_t handler,
                            void *arg) {
  struct pbl_mmc_host_state *state = host->state;

  if ((host->caps.flags & PBL_MMC_CAP_SDIO_IRQ) == 0U) {
    return -ENOTSUP;
  }

  host->ops->sdio_irq_enable(host, false);
  state->sdio_irq_arg = arg;
  state->sdio_irq = handler;
  if (handler != nullptr) {
    host->ops->sdio_irq_enable(host, true);
  }

  return 0;
}

void pbl_mmc_sdio_irq_ack(const struct pbl_mmc_host *host) {
  if (host->state->sdio_irq != nullptr) {
    host->ops->sdio_irq_enable(host, true);
  }
}

void pbl_mmc_sdio_irq(const struct pbl_mmc_host *host) {
  pbl_mmc_sdio_irq_handler_t handler = host->state->sdio_irq;

  if (handler != nullptr) {
    handler(host, host->state->sdio_irq_arg);
  }
}
