/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/mmc/driver.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_mmc, CONFIG_DRIVER_MMC_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_mmc_host_class, "mmc");

int pbl_mmc_host_dev_init(const struct pbl_device *dev) {
  const struct pbl_mmc_host *host = PBL_CONTAINER_OF(dev, const struct pbl_mmc_host, dev);

  if (host->ops->init == nullptr) {
    return 0;
  }

  return host->ops->init(host);
}

void pbl_mmc_get_caps(const struct pbl_mmc_host *host, struct pbl_mmc_caps *caps) {
  *caps = host->caps;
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
       (data->blksz % 4U) != 0U || ((uintptr_t)data->buf % 4U) != 0U)) {
    return -EINVAL;
  }

  ret = host->ops->request(host, cmd, data);
  if (ret != 0) {
    PBL_LOG_DBG("CMD%u failed (%d)", cmd->opcode, ret);
  }

  return ret;
}
