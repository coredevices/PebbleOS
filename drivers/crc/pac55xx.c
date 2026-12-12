/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/crc/driver.h>
#include <pbl/drivers/crc/pac55xx.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/section.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

#include <hardware/pac55xx_crc.h>

PBL_LOG_MODULE_DECLARE(driver_crc, CONFIG_DRIVER_CRC_LOG_LEVEL);

#define CTL_CRC16_XMODEM PBL_FIELD_PREP(CRC_CTL_POLYSEL_MASK, CRC_CTL_POLYSEL_CCITT)

// Longest run fed to the unit with interrupts locked
#define BURST_LEN 256U

static inline uint32_t prv_getreg(const struct pbl_crc_pac55xx *unit, uint32_t offset) {
  return pbl_readl(unit->base + offset);
}

static inline void prv_putreg(const struct pbl_crc_pac55xx *unit, uint32_t offset, uint32_t value) {
  pbl_writel(value, unit->base + offset);
}

// A read right after the last write can return the value from before it
static uint16_t prv_result(const struct pbl_crc_pac55xx *unit) {
  pbl_wmb();

  return (uint16_t)PBL_FIELD_GET(CRC_OUT_MASK, prv_getreg(unit, PAC55XX_CRC_OUT_OFFSET));
}

// From flash, how fast the loop runs depends on where it lands in the flash cache
static PBL_SECTION_RAM uint16_t prv_burst(const struct pbl_crc_pac55xx *unit, uint16_t value,
                                          const uint8_t *data, size_t len) {
  // Writing the seed loads the running value
  prv_putreg(unit, PAC55XX_CRC_CTL_OFFSET, CTL_CRC16_XMODEM);
  prv_putreg(unit, PAC55XX_CRC_SEED_OFFSET, value);

  // The unit takes a word's bytes from the least significant one, each MSB first
  const size_t words = len & ~(size_t)3;
  for (size_t i = 0; i < words; i += 4) {
    prv_putreg(unit, PAC55XX_CRC_DIN_OFFSET, pbl_get_le32(&data[i]));
  }

  value = prv_result(unit);
  if (words == len) {
    return value;
  }

  prv_putreg(unit, PAC55XX_CRC_CTL_OFFSET, CTL_CRC16_XMODEM | CRC_CTL_DATAWIDTH_8);
  prv_putreg(unit, PAC55XX_CRC_SEED_OFFSET, value);
  for (size_t i = words; i < len; i++) {
    prv_putreg(unit, PAC55XX_CRC_DIN_OFFSET, data[i]);
  }

  return prv_result(unit);
}

static size_t prv_compute(const struct pbl_crc_pac55xx *unit, uint16_t *value, const void *data,
                          size_t len) {
  const uint8_t *bytes = data;
  size_t done = 0;

  while (done < len) {
    const size_t burst = (len - done < BURST_LEN) ? (len - done) : BURST_LEN;

    pbl_irq_lock();
    *value = prv_burst(unit, *value, &bytes[done], burst);
    pbl_irq_unlock();
    done += burst;
  }

  return done;
}

static int prv_init(const struct pbl_crc *crc) {
  const struct pbl_crc_pac55xx *unit = PBL_CONTAINER_OF(crc, const struct pbl_crc_pac55xx, crc);
  static const char vector[] = "0123456789abcdef";
  const size_t len = sizeof(vector) - 1;
  const uint16_t expected = 0xe8a5U;

  uint16_t whole = 0U;
  prv_compute(unit, &whole, vector, len);

  // Split inside a word, so that the bytes past the last word go in one at a time
  uint16_t resumed = 0U;
  prv_compute(unit, &resumed, vector, 7);
  prv_compute(unit, &resumed, &vector[7], len - 7);

  if ((whole != expected) || (resumed != expected)) {
    PBL_LOG_ERR("CRC unit self-test failed: 0x%04" PRIx16 "/0x%04" PRIx16 ", expected 0x%04" PRIx16,
                whole, resumed, expected);
    return -EIO;
  }

  return 0;
}

static size_t prv_crc16_xmodem(const struct pbl_crc *crc, uint16_t *value, const void *data,
                               size_t len) {
  return prv_compute(PBL_CONTAINER_OF(crc, const struct pbl_crc_pac55xx, crc), value, data, len);
}

const struct pbl_crc_ops pbl_crc_pac55xx_ops = {
  .init = prv_init,
  .crc16_xmodem = prv_crc16_xmodem,
};

#include PBL_DT_INSTANCES(qorvo_pac55723_crc)
