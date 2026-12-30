/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/nvmem/at24.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

// Largest memory with a byte of address, and the size of its blocks
#define SMALL_MAX  2048U
#define BLOCK_SIZE 256U

// A memory storing a page does not answer: most take up to 5 ms, none over 10 ms
#define WRITE_CYCLE_MS  5U
#define BUSY_TIMEOUT_MS 25U

static inline const struct pbl_nvmem_at24 *prv_at24(const struct pbl_nvmem *nvmem) {
  return PBL_CONTAINER_OF(nvmem, const struct pbl_nvmem_at24, nvmem);
}

static bool prv_small(const struct pbl_nvmem_at24 *at24) {
  return at24->nvmem.size <= SMALL_MAX;
}

// The device and address bytes of an offset; returns the number of address bytes
static uint32_t prv_address(const struct pbl_nvmem_at24 *at24, unsigned int offset,
                            struct pbl_i2c_dev *dev, uint8_t *addr) {
  *dev = at24->i2c;

  if (prv_small(at24)) {
    dev->addr += (uint16_t)(offset / BLOCK_SIZE);
    addr[0] = (uint8_t)offset;
    return 1U;
  }

  addr[0] = (uint8_t)(offset >> 8);
  addr[1] = (uint8_t)offset;

  return 2U;
}

static int prv_transfer(const struct pbl_i2c_dev *dev, struct pbl_i2c_msg *msgs, uint8_t num) {
  int ret;

  for (uint32_t ms = 0U;; ms++) {
    ret = pbl_i2c_transfer(dev, msgs, num);
    if (ret != -ENXIO || ms == BUSY_TIMEOUT_MS) {
      return ret;
    }
    pbl_sleep_ms(1U);
  }
}

static int prv_read_locked(const struct pbl_nvmem_at24 *at24, unsigned int offset, uint8_t *buf,
                           size_t bytes) {
  while (bytes > 0U) {
    struct pbl_i2c_dev dev;
    uint8_t addr[2];
    uint32_t addr_len = prv_address(at24, offset, &dev, addr);
    // A read does not go from a block to the next one, at another address
    size_t len = prv_small(at24) ? PBL_MIN(bytes, BLOCK_SIZE - (offset % BLOCK_SIZE)) : bytes;
    struct pbl_i2c_msg msgs[] = {
      {.buf = addr, .len = addr_len, .flags = PBL_I2C_MSG_WRITE},
      {.buf = buf, .len = (uint32_t)len, .flags = PBL_I2C_MSG_READ},
    };
    int ret;

    ret = prv_transfer(&dev, msgs, PBL_ARRAY_SIZE(msgs));
    if (ret != 0) {
      return ret;
    }

    offset += len;
    buf += len;
    bytes -= len;
  }

  return 0;
}

static int prv_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val, size_t bytes) {
  const struct pbl_nvmem_at24 *at24 = prv_at24(nvmem);
  int ret;

  pbl_mutex_lock(&at24->state->lock, PBL_FOREVER);
  ret = prv_read_locked(at24, offset, val, bytes);
  pbl_mutex_unlock(&at24->state->lock);

  return ret;
}

static int prv_write_locked(const struct pbl_nvmem_at24 *at24, unsigned int offset,
                            const uint8_t *buf, size_t bytes) {
  while (bytes > 0U) {
    struct pbl_i2c_dev dev;
    uint8_t addr[2];
    uint32_t addr_len = prv_address(at24, offset, &dev, addr);
    size_t len = PBL_MIN(bytes, at24->page_size - (offset % at24->page_size));
    struct pbl_i2c_msg msgs[] = {
      {.buf = addr, .len = addr_len, .flags = PBL_I2C_MSG_WRITE},
      {.buf = (uint8_t *)buf, .len = (uint32_t)len, .flags = PBL_I2C_MSG_NOSTART},
    };
    int ret;

    ret = prv_transfer(&dev, msgs, PBL_ARRAY_SIZE(msgs));
    if (ret != 0) {
      return ret;
    }

    // Most memories answer the next transfer after this; the others have it tried again
    pbl_sleep_ms(WRITE_CYCLE_MS);

    offset += len;
    buf += len;
    bytes -= len;
  }

  return 0;
}

static int prv_write(const struct pbl_nvmem *nvmem, unsigned int offset, const void *val,
                     size_t bytes) {
  const struct pbl_nvmem_at24 *at24 = prv_at24(nvmem);
  int ret;

  if (at24->read_only) {
    return -EROFS;
  }

  pbl_mutex_lock(&at24->state->lock, PBL_FOREVER);
  ret = prv_write_locked(at24, offset, val, bytes);
  pbl_mutex_unlock(&at24->state->lock);

  return ret;
}

int pbl_nvmem_at24_init(const struct pbl_device *dev) {
  const struct pbl_nvmem_at24 *at24 = prv_at24(PBL_CONTAINER_OF(dev, const struct pbl_nvmem, dev));

  pbl_mutex_init(&at24->state->lock);

  return 0;
}

const struct pbl_nvmem_ops pbl_nvmem_at24_ops = {
  .reg_read = prv_read,
  .reg_write = prv_write,
};

#include PBL_DT_INSTANCES(at24)
