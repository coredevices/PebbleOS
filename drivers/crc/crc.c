/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/crc/driver.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_crc, CONFIG_DRIVER_CRC_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_crc_class, "crc");

int pbl_crc_dev_init(const struct pbl_device *dev) {
  const struct pbl_crc *crc = PBL_CONTAINER_OF(dev, const struct pbl_crc, dev);

  if (crc->ops->init == nullptr) {
    return 0;
  }

  return crc->ops->init(crc);
}

// Before the unit is up, if it failed its self-test or lacks the algorithm, callers fall back to
// software
size_t pbl_crc_crc16_xmodem(const struct pbl_crc *crc, uint16_t *value, const void *data,
                            size_t len) {
  if (!pbl_device_is_ready(&crc->dev) || crc->ops->crc16_xmodem == nullptr) {
    return 0;
  }

  return crc->ops->crc16_xmodem(crc, value, data, len);
}

size_t pbl_crc_crc32(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len) {
  if (!pbl_device_is_ready(&crc->dev) || crc->ops->crc32 == nullptr) {
    return 0;
  }

  return crc->ops->crc32(crc, value, data, len);
}

size_t pbl_crc_crc32_legacy(const struct pbl_crc *crc, uint32_t *reg, const void *data,
                            size_t len) {
  if (!pbl_device_is_ready(&crc->dev) || crc->ops->crc32_legacy == nullptr) {
    return 0;
  }

  return crc->ops->crc32_legacy(crc, reg, data, len);
}
