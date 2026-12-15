/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/flash/s29vs.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_flash_s29vs, CONFIG_DRIVER_FLASH_LOG_LEVEL);

// Command and argument cycles, in words from the sector
#define CMD_ADDR 0x555U
#define ARG_ADDR 0x2aaU

#define CMD_WRITE_BUFFER_LOAD 0x25U
#define CMD_BUFFER_TO_FLASH   0x29U
#define CMD_ERASE_RESUME      0x30U
#define CMD_SECTOR_LOCK       0x60U
#define CMD_READ_STATUS       0x70U
#define CMD_CLEAR_STATUS      0x71U
#define CMD_ERASE_SETUP       0x80U
#define CMD_ERASE_SUSPEND     0xb0U
#define CMD_CONFIG_ENTRY      0xd0U
#define CMD_RESET             0xf0U
#define ARG_SECTOR_ERASE      0x30U

// A6 of the sector lock cycle selects unlock
#define LOCK_UNLOCK_OFFSET 0x80U

#define SR_BANK_BUSY         PBL_BIT(0)
#define SR_SECTOR_LOCKED     PBL_BIT(1)
#define SR_PROGRAM_SUSPENDED PBL_BIT(2)
#define SR_PROGRAM_ERROR     PBL_BIT(4)
#define SR_ERASE_ERROR       PBL_BIT(5)
#define SR_ERASE_SUSPENDED   PBL_BIT(6)
#define SR_READY             PBL_BIT(7)

// Configuration register
#define CR_ASYNC            PBL_BIT(15)
#define CR_WAIT_MASK        PBL_GENMASK(14, 11)
#define CR_RDY_HIGH         PBL_BIT(10)
#define CR_RDY_WITH_DATA    PBL_BIT(8)
#define CR_DRIVE_HALF       PBL_BIT(7)
#define CR_BURST_MASK       PBL_GENMASK(2, 0)
#define CR_BURST_CONTINUOUS 0U

#define BURST_MAX_HZ 108000000U

#define CMD_CFI_QUERY  0x98U
#define CFI_QUERY_ADDR 0x55U

// CFI query structure, in words
#define CFI_QRY           0x10U
#define CFI_CMD_SET       0x13U
#define CFI_PRI_ADDR      0x15U
#define CFI_BUF_WRITE_US  0x20U
#define CFI_ERASE_MS      0x21U
#define CFI_BUF_WRITE_MAX 0x24U
#define CFI_SIZE          0x27U
#define CFI_BUF_SIZE      0x2aU
#define CFI_NUM_REGIONS   0x2cU
#define CFI_REGIONS       0x2dU

#define CFI_CMD_SET_AMD_STD 0x0002U

#define RESET_PULSE_US     10U
#define RESET_RECOVERY_US  30U
#define SUSPEND_TIMEOUT_US 100U

// Deselected, the part stands by: only the bus pins switch
#define PM_SWITCH_US 20U

static const struct pbl_flash_s29vs *prv_s29vs(const struct pbl_flash *flash) {
  return PBL_CONTAINER_OF(flash, const struct pbl_flash_s29vs, flash);
}

static volatile uint16_t *prv_word(const struct pbl_flash_s29vs *s29vs, uint32_t addr) {
  return (volatile uint16_t *)(s29vs->mem + addr);
}

static void prv_cmd(const struct pbl_flash_s29vs *s29vs, uint32_t sector, uint16_t cmd) {
  prv_word(s29vs, sector)[CMD_ADDR] = cmd;
}

static void prv_arg(const struct pbl_flash_s29vs *s29vs, uint32_t sector, uint16_t arg) {
  prv_word(s29vs, sector)[ARG_ADDR] = arg;
}

static uint8_t prv_status(const struct pbl_flash_s29vs *s29vs, uint32_t sector) {
  prv_cmd(s29vs, sector, CMD_READ_STATUS);

  return (uint8_t)*prv_word(s29vs, sector);
}

// Sectors are locked at power up, and kept locked outside of programs and erases
static void prv_lock(const struct pbl_flash_s29vs *s29vs, uint32_t sector, bool lock) {
  prv_cmd(s29vs, 0U, CMD_SECTOR_LOCK);
  prv_arg(s29vs, 0U, CMD_SECTOR_LOCK);
  *prv_word(s29vs, sector + (lock ? 0U : LOCK_UNLOCK_OFFSET)) = CMD_SECTOR_LOCK;
}

// The erase unit of the region @p addr is in
static uint32_t prv_unit(const struct pbl_flash_s29vs *s29vs, uint32_t addr) {
  const struct pbl_flash_s29vs_data *data = s29vs->data;

  for (uint8_t i = 0U; i < data->num_regions; i++) {
    if (addr < data->regions[i].end) {
      return data->regions[i].unit;
    }
  }

  return data->geometry.sector_size;
}

static uint32_t prv_sector(const struct pbl_flash_s29vs *s29vs, uint32_t addr) {
  return addr & ~(prv_unit(s29vs, addr) - 1U);
}

static int prv_wait_ready(const struct pbl_flash_s29vs *s29vs, uint32_t sector, uint8_t *sr,
                          uint32_t timeout_us) {
  return PBL_POLL_BUSY_US(((*sr = prv_status(s29vs, sector)) & SR_READY) != 0U, 1U, timeout_us);
}

static uint16_t prv_cfi_word(const struct pbl_flash_s29vs *s29vs, uint32_t offs) {
  volatile uint16_t *w = prv_word(s29vs, 0U);

  return (uint16_t)((w[offs] & 0xffU) | ((w[offs + 1U] & 0xffU) << 8));
}

// Geometry and timings from the CFI query structure, read in query mode
static int prv_cfi(const struct pbl_flash_s29vs *s29vs) {
  struct pbl_flash_s29vs_data *data = s29vs->data;
  struct pbl_flash_geometry *geo = &data->geometry;
  volatile uint16_t *w = prv_word(s29vs, 0U);
  uint32_t end = 0U;
  uint8_t num_regions;

  if ((w[CFI_QRY] & 0xffU) != 'Q' || (w[CFI_QRY + 1U] & 0xffU) != 'R' ||
      (w[CFI_QRY + 2U] & 0xffU) != 'Y' || prv_cfi_word(s29vs, CFI_CMD_SET) != CFI_CMD_SET_AMD_STD) {
    return -ENODEV;
  }

  num_regions = (uint8_t)(w[CFI_NUM_REGIONS] & 0xffU);
  if (num_regions == 0U || num_regions > PBL_ARRAY_SIZE(data->regions)) {
    return -ENOTSUP;
  }

  memset(data, 0, sizeof(*data));
  for (uint8_t i = 0U; i < num_regions; i++) {
    uint32_t count = (uint32_t)prv_cfi_word(s29vs, CFI_REGIONS + 4U * i) + 1U;
    uint32_t unit = (uint32_t)prv_cfi_word(s29vs, CFI_REGIONS + 4U * i + 2U) * 256U;

    end += count * unit;
    data->regions[i].end = end;
    data->regions[i].unit = unit;
    geo->sector_size = PBL_MAX(geo->sector_size, unit);
  }
  data->num_regions = num_regions;

  geo->size = 1UL << (w[CFI_SIZE] & 0xffU);
  geo->page_size = 1UL << (w[CFI_BUF_SIZE] & 0xffU);
  geo->subsector_size = geo->sector_size;
  geo->sector_erase_ms = (uint16_t)(1U << (w[CFI_ERASE_MS] & 0xffU));
  geo->subsector_erase_ms = geo->sector_erase_ms;
  data->program_timeout_us = (1UL << (w[CFI_BUF_WRITE_US] & 0xffU))
                             << (w[CFI_BUF_WRITE_MAX] & 0xffU);

  // Small sectors must fill whole large ones, which the class erases
  for (uint8_t i = 0U; i < num_regions; i++) {
    if ((data->regions[i].end % geo->sector_size) != 0U) {
      return -ENOTSUP;
    }
  }

  if (end != geo->size || geo->size > s29vs->size) {
    return -EINVAL;
  }

  return 0;
}

// Back to asynchronous reads, as the part powers up
static int prv_reset(const struct pbl_flash_s29vs *s29vs) {
  int ret;

  ret = pbl_memc_set_burst(s29vs->memc, s29vs->mem, false);
  if (ret != 0 && ret != -ENOTSUP) {
    return ret;
  }

  ret = pbl_gpio_configure(&s29vs->reset, PBL_GPIO_OUTPUT_ACTIVE);
  if (ret != 0) {
    return ret;
  }

  pbl_busy_wait_us(RESET_PULSE_US);
  pbl_gpio_set(&s29vs->reset, false);
  pbl_busy_wait_us(RESET_RECOVERY_US);

  return 0;
}

// Initial access latency the part needs at @p hz, in clock cycles
static uint32_t prv_min_wait(uint32_t hz) {
  static const uint32_t max_hz[] = {
    40000000U, 54000000U, 66000000U, 80000000U, 95000000U, 104000000U,
  };
  uint32_t i = 0U;

  while (i < PBL_ARRAY_SIZE(max_hz) && hz >= max_hz[i]) {
    i++;
  }

  return 4U + i;
}

static void prv_config_write(const struct pbl_flash_s29vs *s29vs, uint16_t cr) {
  prv_cmd(s29vs, 0U, CMD_CONFIG_ENTRY);
  prv_cmd(s29vs, 0U, CMD_WRITE_BUFFER_LOAD);
  prv_arg(s29vs, 0U, 0U);
  *prv_word(s29vs, 0U) = cr;
  prv_cmd(s29vs, 0U, CMD_BUFFER_TO_FLASH);
  prv_cmd(s29vs, 0U, CMD_RESET);
}

// Synchronous burst reads, at the clock and latency of the window when it has them
static int prv_burst_init(const struct pbl_flash_s29vs *s29vs) {
  struct pbl_memc_burst burst;
  uint16_t cr;
  uint8_t sr;
  int ret;

  ret = pbl_memc_get_burst(s29vs->memc, s29vs->mem, &burst);
  if (ret == -ENOTSUP) {
    return 0;
  }
  if (ret != 0) {
    return ret;
  }

  // The wait-state field holds the latency of the bus, two cycles short of the part's own
  if (burst.hz > BURST_MAX_HZ || burst.latency + 2U < prv_min_wait(burst.hz) ||
      burst.latency > PBL_FIELD_GET(CR_WAIT_MASK, CR_WAIT_MASK)) {
    PBL_LOG_ERR("Bad burst: %" PRIu32 " Hz, %u cycles", burst.hz, burst.latency);
    return -EINVAL;
  }

  prv_cmd(s29vs, 0U, CMD_CONFIG_ENTRY);
  cr = *prv_word(s29vs, 0U);
  prv_cmd(s29vs, 0U, CMD_RESET);

  cr &= ~(CR_ASYNC | CR_WAIT_MASK | CR_RDY_WITH_DATA | CR_DRIVE_HALF | CR_BURST_MASK);
  cr |= PBL_FIELD_PREP(CR_WAIT_MASK, burst.latency) | CR_RDY_HIGH |
        PBL_FIELD_PREP(CR_BURST_MASK, CR_BURST_CONTINUOUS);
  prv_config_write(s29vs, cr);

  ret = pbl_memc_set_burst(s29vs->memc, s29vs->mem, true);
  if (ret != 0) {
    return ret;
  }

  return prv_wait_ready(s29vs, 0U, &sr, RESET_RECOVERY_US);
}

static int prv_init(const struct pbl_flash *flash) {
  const struct pbl_flash_s29vs *s29vs = prv_s29vs(flash);
  int ret;

  ret = prv_reset(s29vs);
  if (ret != 0) {
    return ret;
  }

  prv_word(s29vs, 0U)[CFI_QUERY_ADDR] = CMD_CFI_QUERY;
  ret = prv_cfi(s29vs);
  prv_cmd(s29vs, 0U, CMD_RESET);
  if (ret != 0) {
    PBL_LOG_ERR("Bad CFI query: %d", ret);
    return ret;
  }

  ret = prv_burst_init(s29vs);
  if (ret != 0) {
    return ret;
  }

  pbl_flash_set_map(flash, (const void *)s29vs->mem, flash->geometry->size);

  return 0;
}

static int prv_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len) {
  memcpy(buf, (const void *)(prv_s29vs(flash)->mem + addr), len);

  return 0;
}

static int prv_program(const struct pbl_flash_s29vs *s29vs, uint32_t addr, const uint8_t *src,
                       size_t len) {
  const uint32_t sector = prv_sector(s29vs, addr);
  const uint32_t first = addr & ~1U;
  const uint32_t words = (addr + len + 1U - first) / 2U;
  volatile uint16_t *dst = prv_word(s29vs, first);
  uint8_t sr;
  int ret;

  prv_cmd(s29vs, sector, CMD_CLEAR_STATUS);
  sr = prv_status(s29vs, sector);
  if ((sr & SR_READY) == 0U || (sr & SR_PROGRAM_SUSPENDED) != 0U) {
    return -EBUSY;
  }

  prv_lock(s29vs, sector, false);
  prv_cmd(s29vs, sector, CMD_WRITE_BUFFER_LOAD);
  prv_arg(s29vs, sector, (uint16_t)(words - 1U));

  // Bytes outside of the range are written as 0xff, which leaves them as they are
  for (uint32_t i = 0U; i < words; i++) {
    uint32_t a = first + 2U * i;
    uint16_t lo = (a >= addr && a < addr + len) ? src[a - addr] : 0xffU;
    uint16_t hi = (a + 1U >= addr && a + 1U < addr + len) ? src[a + 1U - addr] : 0xffU;

    dst[i] = lo | (uint16_t)(hi << 8);
  }

  prv_cmd(s29vs, sector, CMD_BUFFER_TO_FLASH);
  ret = prv_wait_ready(s29vs, sector, &sr, s29vs->data->program_timeout_us);
  prv_lock(s29vs, sector, true);
  if (ret != 0) {
    return ret;
  }

  if ((sr & SR_SECTOR_LOCKED) != 0U) {
    return -EACCES;
  }

  if ((sr & SR_PROGRAM_ERROR) != 0U) {
    return -EIO;
  }

  return 0;
}

static int prv_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len) {
  const struct pbl_flash_s29vs *s29vs = prv_s29vs(flash);
  const uint32_t page_size = flash->geometry->page_size;
  const uint8_t *src = buf;
  int ret;

  while (len > 0U) {
    size_t chunk = PBL_MIN(len, page_size - (addr % page_size));

    ret = prv_program(s29vs, addr, src, chunk);
    if (ret != 0) {
      return ret;
    }

    addr += chunk;
    src += chunk;
    len -= chunk;
  }

  return 0;
}

static int prv_erase_start(const struct pbl_flash_s29vs *s29vs, uint32_t sector) {
  uint8_t sr;

  prv_cmd(s29vs, sector, CMD_CLEAR_STATUS);
  sr = prv_status(s29vs, sector);
  if ((sr & SR_READY) == 0U || (sr & SR_ERASE_SUSPENDED) != 0U) {
    return -EBUSY;
  }

  prv_lock(s29vs, sector, false);
  prv_cmd(s29vs, sector, CMD_ERASE_SETUP);
  prv_arg(s29vs, sector, ARG_SECTOR_ERASE);
  prv_lock(s29vs, sector, true);

  sr = prv_status(s29vs, sector);
  if ((sr & SR_READY) != 0U && (sr & SR_SECTOR_LOCKED) != 0U) {
    return -EACCES;
  }

  return 0;
}

static int prv_erase(const struct pbl_flash *flash, uint32_t addr, uint32_t size) {
  const struct pbl_flash_s29vs *s29vs = prv_s29vs(flash);
  struct pbl_flash_s29vs_data *data = s29vs->data;

  if (size != flash->geometry->sector_size || (addr % size) != 0U) {
    return -EINVAL;
  }

  data->erase_addr = addr;
  data->erase_end = addr + size;
  data->erase_paused = false;
  data->erase_finished = false;

  return prv_erase_start(s29vs, addr);
}

static int prv_erase_error(uint8_t sr) {
  return ((sr & (SR_ERASE_ERROR | SR_SECTOR_LOCKED)) != 0U) ? -EIO : 0;
}

// Moves to the next small sector once one is erased; false when there is none left
static bool prv_erase_next(const struct pbl_flash_s29vs *s29vs) {
  struct pbl_flash_s29vs_data *data = s29vs->data;

  data->erase_addr += prv_unit(s29vs, data->erase_addr);

  return data->erase_addr < data->erase_end;
}

static int prv_erase_status(const struct pbl_flash *flash) {
  const struct pbl_flash_s29vs *s29vs = prv_s29vs(flash);
  struct pbl_flash_s29vs_data *data = s29vs->data;
  uint8_t sr;
  int ret;

  if (data->erase_finished) {
    return data->erase_result;
  }

  if (data->erase_paused) {
    return -EAGAIN;
  }

  sr = prv_status(s29vs, data->erase_addr);
  if ((sr & SR_READY) == 0U) {
    return -EBUSY;
  }

  if ((sr & SR_ERASE_SUSPENDED) != 0U) {
    return -EAGAIN;
  }

  ret = prv_erase_error(sr);
  if (ret != 0) {
    return ret;
  }

  if (!prv_erase_next(s29vs)) {
    return 0;
  }

  ret = prv_erase_start(s29vs, data->erase_addr);
  if (ret != 0) {
    return ret;
  }

  return -EBUSY;
}

static int prv_erase_suspend(const struct pbl_flash *flash) {
  const struct pbl_flash_s29vs *s29vs = prv_s29vs(flash);
  struct pbl_flash_s29vs_data *data = s29vs->data;
  uint8_t sr;
  int ret;

  sr = prv_status(s29vs, data->erase_addr);
  if ((sr & SR_READY) == 0U) {
    prv_cmd(s29vs, data->erase_addr, CMD_ERASE_SUSPEND);
    ret = prv_wait_ready(s29vs, data->erase_addr, &sr, SUSPEND_TIMEOUT_US);
    if (ret != 0) {
      return ret;
    }

    if ((sr & SR_ERASE_SUSPENDED) != 0U) {
      return 0;
    }
  }

  // The erase of the sector ended: its result is kept, as a later program clears the status
  data->erase_result = prv_erase_error(sr);
  if (data->erase_result != 0 || !prv_erase_next(s29vs)) {
    data->erase_finished = true;
    return 1;
  }

  // Hold the next small sector back
  data->erase_paused = true;

  return 0;
}

static int prv_erase_resume(const struct pbl_flash *flash) {
  const struct pbl_flash_s29vs *s29vs = prv_s29vs(flash);
  struct pbl_flash_s29vs_data *data = s29vs->data;

  if (data->erase_paused) {
    data->erase_paused = false;
    return prv_erase_start(s29vs, data->erase_addr);
  }

  prv_cmd(s29vs, data->erase_addr, CMD_ERASE_RESUME);

  return 0;
}

static int prv_pm_suspend(const struct pbl_flash *flash) {
  return pbl_memc_pm_suspend(prv_s29vs(flash)->memc);
}

static void prv_pm_resume(const struct pbl_flash *flash) {
  pbl_memc_pm_resume(prv_s29vs(flash)->memc);
}

static void prv_pm_times(const struct pbl_flash *flash, uint32_t *enter_us, uint32_t *exit_us) {
  *enter_us = PM_SWITCH_US;
  *exit_us = PM_SWITCH_US;
}

// The boot code reads the part asynchronously
static void prv_stop(const struct pbl_flash *flash) {
  (void)prv_reset(prv_s29vs(flash));
}

const struct pbl_flash_ops pbl_flash_s29vs_ops = {
  .init = prv_init,
  .read = prv_read,
  .write = prv_write,
  .erase = prv_erase,
  .erase_status = prv_erase_status,
  .erase_suspend = prv_erase_suspend,
  .erase_resume = prv_erase_resume,
  .pm_suspend = prv_pm_suspend,
  .pm_resume = prv_pm_resume,
  .pm_times = prv_pm_times,
  .stop = prv_stop,
};

#include PBL_DT_INSTANCES(spansion_s29vs128r)
