/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/ram/xccela.h>
#include <pbl/drivers/xccela.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

// Mode registers
#define REG_MR0 0U
#define REG_MR1 1U
#define REG_MR2 2U
#define REG_MR4 4U
#define REG_MR6 6U
#define REG_MR8 8U

#define MR0_DRIVE_HALF      PBL_FIELD_PREP(PBL_GENMASK(1, 0), 1U)
#define MR0_READ_LAT_MASK   PBL_GENMASK(4, 2)
#define MR0_FIXED_LATENCY   PBL_BIT(5)
#define MR2_DENSITY_MASK    PBL_GENMASK(2, 0)
#define MR4_WRITE_LAT_MASK  PBL_GENMASK(7, 5)
#define MR6_HALF_SLEEP      0xf0U
#define MR6_DEEP_POWER_DOWN 0xc0U
#define MR8_BURST_2K        0x3U
#define MR8_X16             PBL_BIT(6)

// From the supply to the first access
#define POWER_UP_US 150U
// The first reset out of deep power-down takes longer than the others
#define RESET_US 50U
// From the wake-up pulse to the first access, out of half sleep or deep power-down
#define EXIT_US 150U
// The memory stays in half sleep at least this, even if the CPU does not get to sleep
#define HALF_SLEEP_US 150U
// The memory stays in deep power-down at least this
#define DPD_US 500U

#define CS_LOW_MAX_NS    4000U
#define CS_HIGH_MIN_NS   18U
#define READ_RECOVERY_NS 60U

// Fastest clock of each latency, and its codes in MR0 and MR4
static const struct {
  uint32_t max_hz;
  uint8_t clocks;
  uint8_t read_code;
  uint8_t write_code;
} s_latencies[] = {
  {66000000U, 3U, 0U, 0U},  {109000000U, 4U, 1U, 4U}, {133000000U, 5U, 2U, 2U},
  {166000000U, 6U, 3U, 6U}, {200000000U, 7U, 4U, 1U},
};

// By density code, 0 for the reserved ones
static const uint8_t s_size_mib[] = {0U, 4U, 0U, 8U, 0U, 16U, 64U, 32U};

static const struct pbl_ram_xccela *prv_ram(const struct pbl_ram *ram) {
  return PBL_CONTAINER_OF(ram, const struct pbl_ram_xccela, ram);
}

static int prv_latency(const struct pbl_xccela *bus, size_t *idx) {
  uint32_t rate_hz;
  int ret;

  ret = pbl_xccela_get_rate(bus, &rate_hz);
  if (ret != 0) {
    return ret;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_latencies); i++) {
    if (rate_hz <= s_latencies[i].max_hz) {
      *idx = i;
      return 0;
    }
  }

  return -ERANGE;
}

// Wakes the memory up, whatever state it is in, resets it and sets it and its bus up. The latency
// is fixed: twice the one of the clock for reads, which covers a refresh.
static int prv_bring_up(const struct pbl_ram *ram) {
  const struct pbl_ram_xccela *xram = prv_ram(ram);
  const struct pbl_xccela *bus = xram->bus;
  struct pbl_xccela_config cfg = {
    .cs_low_max_ns = CS_LOW_MAX_NS,
    .cs_high_min_ns = CS_HIGH_MIN_NS,
    .read_recovery_ns = READ_RECOVERY_NS,
  };
  size_t lat;
  int ret;

  ret = prv_latency(bus, &lat);
  if (ret != 0) {
    return ret;
  }
  cfg.read_latency = 2U * s_latencies[lat].clocks;
  cfg.write_latency = s_latencies[lat].clocks;
  cfg.reg_latency = s_latencies[lat].clocks;

  ret = pbl_xccela_configure(bus, &cfg, &ram->state->base);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_xccela_wake(bus);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(EXIT_US);

  ret = pbl_xccela_reset(bus);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(RESET_US);

  ret = pbl_xccela_write_reg(bus, REG_MR8, MR8_BURST_2K | (xram->bus_width == 16U ? MR8_X16 : 0U));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_xccela_set_width(bus, xram->bus_width);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_xccela_write_reg(bus, REG_MR0,
                             MR0_FIXED_LATENCY |
                                 PBL_FIELD_PREP(MR0_READ_LAT_MASK, s_latencies[lat].read_code) |
                                 MR0_DRIVE_HALF);
  if (ret != 0) {
    return ret;
  }

  return pbl_xccela_write_reg(bus, REG_MR4,
                              PBL_FIELD_PREP(MR4_WRITE_LAT_MASK, s_latencies[lat].write_code));
}

static int prv_power_on(const struct pbl_ram *ram) {
  const struct pbl_xccela *bus = prv_ram(ram)->bus;
  int ret;

  ret = pbl_xccela_enable(bus);
  if (ret != 0) {
    return ret;
  }

  ret = prv_bring_up(ram);
  if (ret != 0) {
    pbl_xccela_disable(bus);
  }

  return ret;
}

static int prv_power_off(const struct pbl_ram *ram) {
  const struct pbl_xccela *bus = prv_ram(ram)->bus;
  int ret;

  ret = pbl_xccela_write_reg(bus, REG_MR6, MR6_DEEP_POWER_DOWN);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(DPD_US);
  pbl_xccela_disable(bus);

  return 0;
}

static int prv_retain(const struct pbl_ram *ram) {
  int ret;

  ret = pbl_xccela_write_reg(prv_ram(ram)->bus, REG_MR6, MR6_HALF_SLEEP);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(HALF_SLEEP_US);

  return 0;
}

static int prv_resume(const struct pbl_ram *ram) {
  int ret;

  ret = pbl_xccela_wake(prv_ram(ram)->bus);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(EXIT_US);

  return 0;
}

// A register read only completes once the memory has taken the writes before it
static int prv_quiesce(const struct pbl_ram *ram) {
  uint8_t val;

  return pbl_xccela_read_reg(prv_ram(ram)->bus, REG_MR0, &val);
}

static int prv_probe(const struct pbl_ram *ram) {
  const struct pbl_xccela *bus = prv_ram(ram)->bus;
  uint8_t mr1;
  uint8_t mr2;
  int ret;

  ret = pbl_xccela_read_reg(bus, REG_MR1, &mr1);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_xccela_read_reg(bus, REG_MR2, &mr2);
  if (ret != 0) {
    return ret;
  }

  ram->state->size = PBL_MIB((size_t)s_size_mib[PBL_FIELD_GET(MR2_DENSITY_MASK, mr2)]);
  if (mr1 == 0U || mr1 == UINT8_MAX || ram->state->size == 0U) {
    return -ENODEV;
  }

  return 0;
}

static int prv_init(const struct pbl_ram *ram) {
  const struct pbl_ram_xccela *xram = prv_ram(ram);
  int ret;

  ret = pbl_regulator_enable(xram->vcc);
  if (ret != 0) {
    return ret;
  }
  // It may just have been powered
  pbl_busy_wait_us(POWER_UP_US);

  ret = prv_power_on(ram);
  if (ret != 0) {
    goto err_vcc;
  }

  ret = prv_probe(ram);
  if (ret != 0) {
    pbl_xccela_disable(xram->bus);
    goto err_vcc;
  }

  // Off until it is used
  prv_power_off(ram);

  return 0;

err_vcc:
  (void)pbl_regulator_disable(xram->vcc);

  return ret;
}

const struct pbl_ram_ops pbl_ram_xccela_ops = {
  .init = prv_init,
  .power_on = prv_power_on,
  .power_off = prv_power_off,
  .retain = prv_retain,
  .resume = prv_resume,
  .quiesce = prv_quiesce,
};

#include PBL_DT_INSTANCES(apmemory_xccela_psram)
