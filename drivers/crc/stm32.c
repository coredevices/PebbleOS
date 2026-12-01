/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/crc.h>
#include <pbl/drivers/crc/stm32.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bitops.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_crc.h>

PBL_LOG_MODULE_DECLARE(driver_crc, CONFIG_DRIVER_CRC_LOG_LEVEL);

#define CRC32_POLY 0x04C11DB7U

#define CR_CRC32_LEGACY PBL_FIELD_PREP(CRC_CR_POLYSIZE_MASK, CRC_CR_POLYSIZE_32)
#define CR_CRC32 \
  (CR_CRC32_LEGACY | PBL_FIELD_PREP(CRC_CR_REV_IN_MASK, CRC_CR_REV_IN_WORD) | CRC_CR_REV_OUT)

// Longest run fed to the unit with interrupts locked
#define BURST_LEN 256U

enum algo {
  ALGO_CRC32,
  ALGO_CRC32_LEGACY,
};

static inline uint32_t prv_getreg(const struct pbl_crc_stm32 *unit, uint32_t offset) {
  return pbl_readl(unit->base + offset);
}

static inline void prv_putreg(const struct pbl_crc_stm32 *unit, uint32_t offset, uint32_t value) {
  pbl_writel(value, unit->base + offset);
}

// A write to the data register stalls the bus until the unit has taken the previous word
static uint32_t prv_burst(const struct pbl_crc_stm32 *unit, enum algo algo, uint32_t value,
                          const uint8_t *data, size_t len) {
  // The unit keeps its register unreflected: a reflected CRC-32 resumes from the bit-reversed
  // complement of its output.
  const uint32_t cr = (algo == ALGO_CRC32) ? CR_CRC32 : CR_CRC32_LEGACY;

  prv_putreg(unit, STM32_CRC_POL_OFFSET, CRC32_POLY);
  prv_putreg(unit, STM32_CRC_INIT_OFFSET, (algo == ALGO_CRC32) ? pbl_bitrev32(~value) : value);
  prv_putreg(unit, STM32_CRC_CR_OFFSET, cr | CRC_CR_RESET);

  // The unit takes each word MSB first, as the legacy checksum does; reversing the whole word
  // feeds a reflected CRC-32 its bytes in memory order.
  for (size_t i = 0; i < len; i += 4) {
    prv_putreg(unit, STM32_CRC_DR_OFFSET, pbl_get_le32(&data[i]));
  }

  value = prv_getreg(unit, STM32_CRC_DR_OFFSET);

  return (algo == ALGO_CRC32) ? ~value : value;
}

static size_t prv_compute(const struct pbl_crc_stm32 *unit, enum algo algo, uint32_t *value,
                          const void *data, size_t len) {
  const uint8_t *bytes = data;
  const size_t total = len & ~(size_t)3;
  size_t done = 0;

  // The gate is shared and counted: it stays open across the bursts of a call
  if (total == 0U || pbl_clk_enable(&unit->clk) != 0) {
    return 0;
  }

  while (done < total) {
    const size_t burst = (total - done < BURST_LEN) ? (total - done) : BURST_LEN;

    pbl_irq_lock();
    *value = prv_burst(unit, algo, *value, &bytes[done], burst);
    pbl_irq_unlock();
    done += burst;
  }

  pbl_clk_disable(&unit->clk);

  return done;
}

static int prv_check(const struct pbl_crc_stm32 *unit, enum algo algo, uint32_t init,
                     uint32_t expected) {
  static const char vector[] = "0123456789abcdef";
  const size_t len = sizeof(vector) - 1;

  uint32_t whole = init;
  prv_compute(unit, algo, &whole, vector, len);

  uint32_t resumed = init;
  prv_compute(unit, algo, &resumed, vector, len / 2);
  prv_compute(unit, algo, &resumed, &vector[len / 2], len / 2);

  if ((whole != expected) || (resumed != expected)) {
    PBL_LOG_ERR("CRC unit self-test failed (algo %d): 0x%08" PRIx32 "/0x%08" PRIx32
                ", expected 0x%08" PRIx32,
                algo, whole, resumed, expected);
    return -EIO;
  }

  return 0;
}

static int prv_init(const struct pbl_crc *crc) {
  const struct pbl_crc_stm32 *unit = PBL_CONTAINER_OF(crc, const struct pbl_crc_stm32, crc);
  int ret;

  ret = pbl_device_init(&unit->clk.ctrl->dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_check(unit, ALGO_CRC32, 0, 0x68c4f033U);
  if (ret != 0) {
    return ret;
  }

  return prv_check(unit, ALGO_CRC32_LEGACY, 0xffffffffU, 0x50b663c0U);
}

static size_t prv_crc32(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len) {
  return prv_compute(PBL_CONTAINER_OF(crc, const struct pbl_crc_stm32, crc), ALGO_CRC32, value,
                     data, len);
}

static size_t prv_crc32_legacy(const struct pbl_crc *crc, uint32_t *reg, const void *data,
                               size_t len) {
  return prv_compute(PBL_CONTAINER_OF(crc, const struct pbl_crc_stm32, crc), ALGO_CRC32_LEGACY, reg,
                     data, len);
}

const struct pbl_crc_ops pbl_crc_stm32_ops = {
  .init = prv_init,
  .crc32 = prv_crc32,
  .crc32_legacy = prv_crc32_legacy,
};

#include PBL_DT_INSTANCES(st_stm32f7_crc)
