/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/rng/driver.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_rng_class, "rng");

int pbl_rng_dev_init(const struct pbl_device *dev) {
  const struct pbl_rng *rng = PBL_CONTAINER_OF(dev, const struct pbl_rng, dev);

  if (rng->ops->init == nullptr) {
    return 0;
  }

  return rng->ops->init(rng);
}

int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  uint8_t *out = buf;

  if (!pbl_device_is_ready(&rng->dev)) {
    return -ENODEV;
  }

  while (len > 0U) {
    uint32_t word;
    size_t n = len < sizeof(word) ? len : sizeof(word);
    int ret;

    ret = rng->ops->read_word(rng, &word);
    if (ret != 0) {
      return ret;
    }

    memcpy(out, &word, n);
    out += n;
    len -= n;
  }

  return 0;
}
