/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/esc/driver.h>
#include <pbl/drivers/esc/lan9252.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_esc_lan9252, CONFIG_DRIVER_ESC_LOG_LEVEL);

#define LAN9252_CMD_WRITE    0x02U
#define LAN9252_CMD_FASTREAD 0x0bU

#define LAN9252_ADDR_INC PBL_BIT(14)
#define LAN9252_ADDR_DEC PBL_BIT(15)

#define LAN9252_PRAM_RD_DATA 0x000U
#define LAN9252_PRAM_WR_DATA 0x020U
// Each FIFO answers at 8 consecutive DWORD addresses
#define LAN9252_PRAM_FIFO_BURST 8U

#define LAN9252_ID_REV         0x050U
#define LAN9252_ID_REV_CHIP_ID PBL_GENMASK(31, 16)
#define LAN9252_ID_REV_REV     PBL_GENMASK(15, 0)
#define LAN9252_CHIP_ID        0x9252U

#define LAN9252_IRQ_CFG          0x054U
#define LAN9252_IRQ_CFG_IRQ_EN   PBL_BIT(8)
#define LAN9252_IRQ_CFG_IRQ_POL  PBL_BIT(4)
#define LAN9252_IRQ_CFG_IRQ_TYPE PBL_BIT(0)

#define LAN9252_INT_EN       0x05cU
#define LAN9252_INT_ECAT_INT PBL_BIT(0)

#define LAN9252_BYTE_TEST     0x064U
#define LAN9252_BYTE_TEST_VAL 0x87654321U

#define LAN9252_HW_CFG       0x074U
#define LAN9252_HW_CFG_READY PBL_BIT(27)

#define LAN9252_ECAT_CSR_DATA 0x300U
#define LAN9252_ECAT_CSR_CMD  0x304U
#define LAN9252_CSR_BUSY      PBL_BIT(31)
#define LAN9252_CSR_READ      PBL_BIT(30)
#define LAN9252_CSR_SIZE      PBL_GENMASK(18, 16)
#define LAN9252_CSR_ADDR      PBL_GENMASK(15, 0)

#define LAN9252_PRAM_RD_ADDR_LEN 0x308U
#define LAN9252_PRAM_RD_CMD      0x30cU
#define LAN9252_PRAM_WR_ADDR_LEN 0x310U
#define LAN9252_PRAM_WR_CMD      0x314U
#define LAN9252_PRAM_ADDR        PBL_GENMASK(15, 0)
#define LAN9252_PRAM_LEN         PBL_GENMASK(31, 16)
#define LAN9252_PRAM_BUSY        PBL_BIT(31)
#define LAN9252_PRAM_ABORT       PBL_BIT(30)
#define LAN9252_PRAM_AVAIL_CNT   PBL_GENMASK(12, 8)
#define LAN9252_PRAM_AVAIL       PBL_BIT(0)

#define LAN9252_RESET_ASSERT_US   1000U
#define LAN9252_BYTE_TEST_MS      250U
#define LAN9252_READY_MS          1000U
#define LAN9252_ACCESS_TIMEOUT_US 10000U

static int prv_read_burst(const struct pbl_esc_lan9252 *lan, uint16_t addr, void *buf,
                          uint32_t len) {
  uint8_t hdr[4] = {LAN9252_CMD_FASTREAD};

  pbl_put_be16(addr, &hdr[1]);

  return pbl_spi_write_read(&lan->spi, hdr, sizeof(hdr), buf, len);
}

static int prv_write_burst(const struct pbl_esc_lan9252 *lan, uint16_t addr, const void *buf,
                           uint32_t len) {
  uint8_t hdr[3] = {LAN9252_CMD_WRITE};
  const struct pbl_spi_xfer xfers[] = {
    {.tx_buf = hdr, .len = sizeof(hdr)},
    {.tx_buf = buf, .len = len},
  };

  pbl_put_be16(addr, &hdr[1]);

  return pbl_spi_transfer(&lan->spi, xfers, PBL_ARRAY_SIZE(xfers));
}

static int prv_read32(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint32_t *val) {
  uint8_t buf[4];
  int ret;

  ret = prv_read_burst(lan, addr, buf, sizeof(buf));
  if (ret != 0) {
    return ret;
  }

  *val = pbl_get_le32(buf);

  return 0;
}

static int prv_write32(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint32_t val) {
  uint8_t buf[4];

  pbl_put_le32(val, buf);

  return prv_write_burst(lan, addr, buf, sizeof(buf));
}

static int prv_write64(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint32_t lo, uint32_t hi) {
  uint8_t buf[8];

  pbl_put_le32(lo, &buf[0]);
  pbl_put_le32(hi, &buf[4]);

  return prv_write_burst(lan, addr | LAN9252_ADDR_INC, buf, sizeof(buf));
}

// Reads the command register, then the data register, in one burst
static int prv_csr_wait(const struct pbl_esc_lan9252 *lan, uint32_t *data) {
  const uint64_t deadline = pbl_uptime_us() + LAN9252_ACCESS_TIMEOUT_US;
  uint8_t buf[8];
  int ret;

  do {
    ret = prv_read_burst(lan, LAN9252_ECAT_CSR_CMD | LAN9252_ADDR_DEC, buf, sizeof(buf));
    if (ret != 0) {
      return ret;
    }
    if ((pbl_get_le32(&buf[0]) & LAN9252_CSR_BUSY) == 0U) {
      *data = pbl_get_le32(&buf[4]);
      return 0;
    }
  } while (pbl_uptime_us() < deadline);

  PBL_LOG_ERR("ESC register access timed out");

  return -ETIMEDOUT;
}

static uint32_t prv_csr_size(uint16_t addr, size_t len) {
  if ((addr & 3U) == 0U && len >= 4U) {
    return 4U;
  }
  if ((addr & 1U) == 0U && len >= 2U) {
    return 2U;
  }

  return 1U;
}

static int prv_csr_read(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint8_t *buf,
                        size_t len) {
  uint8_t data[4];
  uint32_t size;
  uint32_t val;
  int ret;

  while (len > 0U) {
    size = prv_csr_size(addr, len);

    ret = prv_write32(lan, LAN9252_ECAT_CSR_CMD,
                      LAN9252_CSR_BUSY | LAN9252_CSR_READ | PBL_FIELD_PREP(LAN9252_CSR_SIZE, size) |
                          PBL_FIELD_PREP(LAN9252_CSR_ADDR, addr));
    if (ret != 0) {
      return ret;
    }

    ret = prv_csr_wait(lan, &val);
    if (ret != 0) {
      return ret;
    }

    pbl_put_le32(val, data);
    memcpy(buf, data, size);

    addr += size;
    buf += size;
    len -= size;
  }

  return 0;
}

static int prv_csr_write(const struct pbl_esc_lan9252 *lan, uint16_t addr, const uint8_t *buf,
                         size_t len) {
  uint8_t data[4];
  uint32_t size;
  uint32_t val;
  int ret;

  while (len > 0U) {
    size = prv_csr_size(addr, len);

    memset(data, 0, sizeof(data));
    memcpy(data, buf, size);

    ret = prv_write64(lan, LAN9252_ECAT_CSR_DATA, pbl_get_le32(data),
                      LAN9252_CSR_BUSY | PBL_FIELD_PREP(LAN9252_CSR_SIZE, size) |
                          PBL_FIELD_PREP(LAN9252_CSR_ADDR, addr));
    if (ret != 0) {
      return ret;
    }

    ret = prv_csr_wait(lan, &val);
    if (ret != 0) {
      return ret;
    }

    addr += size;
    buf += size;
    len -= size;
  }

  return 0;
}

// Waits for the FIFO of a process RAM command to have data, or room
static int prv_pram_wait_avail(const struct pbl_esc_lan9252 *lan, uint16_t cmd_reg, uint32_t *cnt) {
  const uint64_t deadline = pbl_uptime_us() + LAN9252_ACCESS_TIMEOUT_US;
  uint32_t cmd;
  int ret;

  do {
    ret = prv_read32(lan, cmd_reg, &cmd);
    if (ret != 0) {
      return ret;
    }
    if ((cmd & LAN9252_PRAM_AVAIL) != 0U) {
      *cnt = PBL_MAX(PBL_FIELD_GET(LAN9252_PRAM_AVAIL_CNT, cmd), 1U);
      return 0;
    }
  } while (pbl_uptime_us() < deadline);

  PBL_LOG_ERR("Process RAM FIFO timed out");

  return -ETIMEDOUT;
}

static int prv_pram_wait_idle(const struct pbl_esc_lan9252 *lan, uint16_t cmd_reg) {
  const uint64_t deadline = pbl_uptime_us() + LAN9252_ACCESS_TIMEOUT_US;
  uint32_t cmd;
  int ret;

  do {
    ret = prv_read32(lan, cmd_reg, &cmd);
    if (ret != 0) {
      return ret;
    }
    if ((cmd & LAN9252_PRAM_BUSY) == 0U) {
      return 0;
    }
  } while (pbl_uptime_us() < deadline);

  PBL_LOG_ERR("Process RAM access timed out");

  return -ETIMEDOUT;
}

// FIFO DWORDs hold the bytes in the lanes of their addresses
static int prv_pram_read_fifo(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint8_t *buf,
                              size_t len) {
  uint8_t fifo[LAN9252_PRAM_FIFO_BURST * 4U];
  uint32_t lane = addr & 3U;
  uint32_t dwords = PBL_DIV_ROUND_UP(lane + len, 4U);
  uint32_t cnt;
  uint32_t n;
  size_t chunk;
  int ret;

  ret = prv_write64(lan, LAN9252_PRAM_RD_ADDR_LEN,
                    PBL_FIELD_PREP(LAN9252_PRAM_ADDR, addr) | PBL_FIELD_PREP(LAN9252_PRAM_LEN, len),
                    LAN9252_PRAM_BUSY);
  if (ret != 0) {
    return ret;
  }

  while (dwords > 0U) {
    ret = prv_pram_wait_avail(lan, LAN9252_PRAM_RD_CMD, &cnt);
    if (ret != 0) {
      return ret;
    }

    n = PBL_MIN(PBL_MIN(cnt, dwords), LAN9252_PRAM_FIFO_BURST);
    ret = prv_read_burst(lan, LAN9252_PRAM_RD_DATA | LAN9252_ADDR_INC, fifo, n * 4U);
    if (ret != 0) {
      return ret;
    }

    chunk = PBL_MIN(n * 4U - lane, len);
    memcpy(buf, &fifo[lane], chunk);
    buf += chunk;
    len -= chunk;
    lane = 0U;
    dwords -= n;
  }

  return 0;
}

static int prv_pram_write_fifo(const struct pbl_esc_lan9252 *lan, uint16_t addr, const uint8_t *buf,
                               size_t len) {
  uint8_t fifo[LAN9252_PRAM_FIFO_BURST * 4U];
  uint32_t lane = addr & 3U;
  uint32_t dwords = PBL_DIV_ROUND_UP(lane + len, 4U);
  uint32_t cnt;
  uint32_t n;
  size_t chunk;
  int ret;

  ret = prv_write64(lan, LAN9252_PRAM_WR_ADDR_LEN,
                    PBL_FIELD_PREP(LAN9252_PRAM_ADDR, addr) | PBL_FIELD_PREP(LAN9252_PRAM_LEN, len),
                    LAN9252_PRAM_BUSY);
  if (ret != 0) {
    return ret;
  }

  while (dwords > 0U) {
    ret = prv_pram_wait_avail(lan, LAN9252_PRAM_WR_CMD, &cnt);
    if (ret != 0) {
      return ret;
    }

    n = PBL_MIN(PBL_MIN(cnt, dwords), LAN9252_PRAM_FIFO_BURST);
    chunk = PBL_MIN(n * 4U - lane, len);
    memset(fifo, 0, n * 4U);
    memcpy(&fifo[lane], buf, chunk);

    ret = prv_write_burst(lan, LAN9252_PRAM_WR_DATA | LAN9252_ADDR_INC, fifo, n * 4U);
    if (ret != 0) {
      return ret;
    }

    buf += chunk;
    len -= chunk;
    lane = 0U;
    dwords -= n;
  }

  return prv_pram_wait_idle(lan, LAN9252_PRAM_WR_CMD);
}

static int prv_pram_read(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint8_t *buf,
                         size_t len) {
  int ret = prv_pram_read_fifo(lan, addr, buf, len);

  if (ret != 0) {
    (void)prv_write32(lan, LAN9252_PRAM_RD_CMD, LAN9252_PRAM_ABORT);
  }

  return ret;
}

static int prv_pram_write(const struct pbl_esc_lan9252 *lan, uint16_t addr, const uint8_t *buf,
                          size_t len) {
  int ret = prv_pram_write_fifo(lan, addr, buf, len);

  if (ret != 0) {
    (void)prv_write32(lan, LAN9252_PRAM_WR_CMD, LAN9252_PRAM_ABORT);
  }

  return ret;
}

static int prv_read(const struct pbl_esc *esc, uint16_t addr, void *buf, size_t len) {
  const struct pbl_esc_lan9252 *lan = PBL_CONTAINER_OF(esc, const struct pbl_esc_lan9252, esc);
  uint8_t *dst = buf;
  size_t csr_len = 0U;
  int ret;

  if (addr < PBL_ESC_RAM_START) {
    csr_len = PBL_MIN(len, PBL_ESC_RAM_START - addr);
    ret = prv_csr_read(lan, addr, dst, csr_len);
    if (ret != 0 || csr_len == len) {
      return ret;
    }
  }

  return prv_pram_read(lan, addr + csr_len, &dst[csr_len], len - csr_len);
}

static int prv_write(const struct pbl_esc *esc, uint16_t addr, const void *buf, size_t len) {
  const struct pbl_esc_lan9252 *lan = PBL_CONTAINER_OF(esc, const struct pbl_esc_lan9252, esc);
  const uint8_t *src = buf;
  size_t csr_len = 0U;
  int ret;

  if (addr < PBL_ESC_RAM_START) {
    csr_len = PBL_MIN(len, PBL_ESC_RAM_START - addr);
    ret = prv_csr_write(lan, addr, src, csr_len);
    if (ret != 0 || csr_len == len) {
      return ret;
    }
  }

  return prv_pram_write(lan, addr + csr_len, &src[csr_len], len - csr_len);
}

static int prv_set_events(const struct pbl_esc *esc, bool enable) {
  const struct pbl_esc_lan9252 *lan = PBL_CONTAINER_OF(esc, const struct pbl_esc_lan9252, esc);
  int ret;

  if (!pbl_irq_spec_is_connected(&lan->irq)) {
    return -ENOTSUP;
  }

  if (!enable) {
    ret = pbl_intc_disable(&lan->irq);
    if (ret != 0) {
      return ret;
    }

    return prv_write32(lan, LAN9252_INT_EN, 0U);
  }

  ret = pbl_intc_enable(&lan->irq);
  if (ret != 0) {
    return ret;
  }

  // IRQ asserts now if events are pending, an edge for the enabled line
  ret = prv_write32(lan, LAN9252_INT_EN, LAN9252_INT_ECAT_INT);
  if (ret != 0) {
    (void)pbl_intc_disable(&lan->irq);
  }

  return ret;
}

static void prv_irq_handler(void *arg) {
  const struct pbl_esc_lan9252 *lan = arg;

  pbl_esc_report_events(&lan->esc, PBL_ESC_EVENT_IRQ);
}

static int prv_poll(const struct pbl_esc_lan9252 *lan, uint16_t addr, uint32_t mask, uint32_t val,
                    uint32_t timeout_ms) {
  uint32_t reg;
  int ret;

  for (uint32_t ms = 0U; ms <= timeout_ms; ms++) {
    ret = prv_read32(lan, addr, &reg);
    if (ret != 0) {
      return ret;
    }
    if ((reg & mask) == val) {
      return 0;
    }
    pbl_sleep_ms(1U);
  }

  return -ETIMEDOUT;
}

static int prv_irq_setup(const struct pbl_esc_lan9252 *lan) {
  const uint32_t type = lan->irq.type;
  const bool active_high = (type & PBL_IRQ_TYPE_EDGE_RISING) != 0U;
  uint32_t cfg = LAN9252_IRQ_CFG_IRQ_EN;
  int ret;

  if (type != PBL_IRQ_TYPE_EDGE_RISING && type != PBL_IRQ_TYPE_EDGE_FALLING) {
    PBL_LOG_ERR("IRQ needs a rising or falling edge trigger");
    return -EINVAL;
  }

  if (lan->open_drain) {
    if (active_high) {
      PBL_LOG_ERR("An open-drain IRQ is active low");
      return -EINVAL;
    }
  } else {
    cfg |= LAN9252_IRQ_CFG_IRQ_TYPE;
    if (active_high) {
      cfg |= LAN9252_IRQ_CFG_IRQ_POL;
    }
  }

  ret = prv_write32(lan, LAN9252_IRQ_CFG, cfg);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&lan->irq, prv_irq_handler, (void *)lan);
  if (ret != 0) {
    PBL_LOG_ERR("Could not request the interrupt (%d)", ret);
  }

  return ret;
}

static int prv_init(const struct pbl_esc *esc) {
  const struct pbl_esc_lan9252 *lan = PBL_CONTAINER_OF(esc, const struct pbl_esc_lan9252, esc);
  uint32_t id_rev;
  int ret;

  ret = pbl_spi_setup(&lan->spi);
  if (ret != 0) {
    return ret;
  }

  if (pbl_gpio_is_connected(&lan->reset)) {
    ret = pbl_gpio_configure(&lan->reset, PBL_GPIO_OUTPUT_ACTIVE);
    if (ret != 0) {
      return ret;
    }
    pbl_sleep_us(LAN9252_RESET_ASSERT_US);
    ret = pbl_gpio_set(&lan->reset, false);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_poll(lan, LAN9252_BYTE_TEST, UINT32_MAX, LAN9252_BYTE_TEST_VAL, LAN9252_BYTE_TEST_MS);
  if (ret == -ETIMEDOUT) {
    PBL_LOG_ERR("No controller");
    return -ENODEV;
  }
  if (ret != 0) {
    return ret;
  }

  ret = prv_poll(lan, LAN9252_HW_CFG, LAN9252_HW_CFG_READY, LAN9252_HW_CFG_READY, LAN9252_READY_MS);
  if (ret != 0) {
    PBL_LOG_ERR("Controller not ready (%d)", ret);
    return ret;
  }

  ret = prv_read32(lan, LAN9252_ID_REV, &id_rev);
  if (ret != 0) {
    return ret;
  }

  if (PBL_FIELD_GET(LAN9252_ID_REV_CHIP_ID, id_rev) != LAN9252_CHIP_ID) {
    PBL_LOG_ERR("Unexpected chip ID: 0x%08" PRIx32, id_rev);
    return -ENODEV;
  }

  PBL_LOG_DBG("Revision %" PRIu32, PBL_FIELD_GET(LAN9252_ID_REV_REV, id_rev));

  ret = prv_write32(lan, LAN9252_INT_EN, 0U);
  if (ret != 0) {
    return ret;
  }

  if (!pbl_irq_spec_is_connected(&lan->irq)) {
    return 0;
  }

  return prv_irq_setup(lan);
}

const struct pbl_esc_ops pbl_esc_lan9252_ops = {
  .init = prv_init,
  .read = prv_read,
  .write = prv_write,
  .set_events = prv_set_events,
};

#include PBL_DT_INSTANCES(microchip_lan9252)
