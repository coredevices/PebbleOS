/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/ram/xccela_psram.h>
#include <pbl/drivers/xccela.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

// Mode registers
#define MR0 0U
#define MR1 1U
#define MR2 2U
#define MR4 4U
#define MR6 6U
#define MR8 8U

#define MR0_FIXED_LATENCY     PBL_BIT(5)
#define MR0_READ_LATENCY_MASK PBL_GENMASK(4, 2)
#define MR0_DRIVE_HALF        1U

#define MR1_VENDOR_MASK     PBL_GENMASK(4, 0)
#define MR1_VENDOR_APMEMORY 0x0dU

#define MR2_DENSITY_MASK PBL_GENMASK(2, 0)

#define MR4_WRITE_LATENCY_MASK PBL_GENMASK(7, 5)
// Refresh less often when the temperature allows
#define MR4_SLOW_REFRESH PBL_BIT(3)

#define MR6_HALF_SLEEP      0xf0U
#define MR6_DEEP_POWER_DOWN 0xc0U

// Bursts wrap at 2 KiB
#define MR8_BURST_2K 0x3U

// From the supply to the first access
#define POWER_UP_US 150U
// The first reset out of deep power-down takes longer than the 2 us of the others
#define RESET_US 50U
// From the wake-up pulse to the first access, out of half sleep or deep power-down
#define EXIT_US 150U
// Shortest time in half sleep, even if the CPU does not get to sleep
#define HALF_SLEEP_US 150U
// Margin for the memory to enter deep power-down before the controller is gated
#define DPD_SETTLE_US 100U

#define CS_LOW_MAX_NS    4000U
#define CS_HIGH_MIN_NS   18U
#define READ_RECOVERY_NS 60U

// Fastest clock of each latency, and the codes the memory gives it
static const struct {
  uint32_t max_hz;
  uint8_t clocks;
  uint8_t read_code;
  uint8_t write_code;
} s_latencies[] = {
  {66000000U, 3U, 0U, 0U},  {109000000U, 4U, 1U, 4U}, {133000000U, 5U, 2U, 2U},
  {166000000U, 6U, 3U, 6U}, {200000000U, 7U, 4U, 1U},
};

// By density code
static const uint8_t s_sizes_mib[] = {
  [1] = 4U, [3] = 8U, [5] = 16U, [6] = 64U, [7] = 32U,
};

static const struct pbl_ram_xccela_psram *prv_ram(const struct pbl_ram *ram) {
  return PBL_CONTAINER_OF(ram, const struct pbl_ram_xccela_psram, ram);
}

static int prv_write_regs(const struct pbl_xccela *bus, uint8_t read_code, uint8_t write_code) {
  int ret;

  ret = pbl_xccela_write_reg(bus, MR8, MR8_BURST_2K);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_xccela_write_reg(
      bus, MR0,
      MR0_FIXED_LATENCY | PBL_FIELD_PREP(MR0_READ_LATENCY_MASK, read_code) | MR0_DRIVE_HALF);
  if (ret != 0) {
    return ret;
  }

  return pbl_xccela_write_reg(
      bus, MR4, PBL_FIELD_PREP(MR4_WRITE_LATENCY_MASK, write_code) | MR4_SLOW_REFRESH);
}

// Wakes the memory up, whatever state it is in, and sets it and its bus up: deep power-down
// resets its configuration
static int prv_bring_up(const struct pbl_ram *ram) {
  const struct pbl_xccela *bus = prv_ram(ram)->bus;
  struct pbl_xccela_config cfg = {
    .cs_low_max_ns = CS_LOW_MAX_NS,
    .cs_high_min_ns = CS_HIGH_MIN_NS,
    .read_recovery_ns = READ_RECOVERY_NS,
  };
  uint32_t rate_hz;
  size_t i;
  int ret;

  ret = pbl_xccela_wake(bus);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(EXIT_US);

  ret = pbl_xccela_get_rate(bus, &rate_hz);
  if (ret != 0) {
    return ret;
  }

  for (i = 0U; i < PBL_ARRAY_SIZE(s_latencies) && rate_hz > s_latencies[i].max_hz; i++) {
  }
  if (i == PBL_ARRAY_SIZE(s_latencies)) {
    return -ERANGE;
  }

  // Fixed latency reads always take the time of one that waits for a refresh
  cfg.read_latency = 2U * s_latencies[i].clocks;
  cfg.write_latency = s_latencies[i].clocks;
  cfg.reg_latency = s_latencies[i].clocks;

  ret = pbl_xccela_configure(bus, &cfg, &ram->state->base);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_xccela_reset(bus);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(RESET_US);

  return prv_write_regs(bus, s_latencies[i].read_code, s_latencies[i].write_code);
}

static int prv_power_on(const struct pbl_ram *ram) {
  const struct pbl_ram_xccela_psram *psram = prv_ram(ram);
  int ret;

  ret = pbl_regulator_enable(psram->vcc);
  if (ret != 0) {
    return ret;
  }
  // It may just have been powered
  pbl_busy_wait_us(POWER_UP_US);

  ret = pbl_xccela_enable(psram->bus);
  if (ret != 0) {
    goto err_vcc;
  }

  ret = prv_bring_up(ram);
  if (ret != 0) {
    goto err_bus;
  }

  return 0;

err_bus:
  pbl_xccela_disable(psram->bus);
err_vcc:
  (void)pbl_regulator_disable(psram->vcc);

  return ret;
}

// Deep power-down too, for a supply that others keep on
static int prv_power_off(const struct pbl_ram *ram) {
  const struct pbl_xccela *bus = prv_ram(ram)->bus;
  int ret;

  ret = pbl_xccela_write_reg(bus, MR6, MR6_DEEP_POWER_DOWN);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(DPD_SETTLE_US);
  pbl_xccela_disable(bus);

  return pbl_regulator_disable(prv_ram(ram)->vcc);
}

static int prv_retain(const struct pbl_ram *ram) {
  int ret;

  ret = pbl_xccela_write_reg(prv_ram(ram)->bus, MR6, MR6_HALF_SLEEP);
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

  return pbl_xccela_read_reg(prv_ram(ram)->bus, MR0, &val);
}

static int prv_identify(const struct pbl_ram *ram) {
  const struct pbl_xccela *bus = prv_ram(ram)->bus;
  uint8_t density;
  uint8_t val;
  int ret;

  ret = pbl_xccela_read_reg(bus, MR1, &val);
  if (ret != 0) {
    return ret;
  }
  if (PBL_FIELD_GET(MR1_VENDOR_MASK, val) != MR1_VENDOR_APMEMORY) {
    return -ENODEV;
  }

  ret = pbl_xccela_read_reg(bus, MR2, &val);
  if (ret != 0) {
    return ret;
  }
  density = PBL_FIELD_GET(MR2_DENSITY_MASK, val);
  if (density >= PBL_ARRAY_SIZE(s_sizes_mib) || s_sizes_mib[density] == 0U) {
    return -ENODEV;
  }
  ram->state->size = (size_t)s_sizes_mib[density] * 1024U * 1024U;

  return 0;
}

static int prv_init(const struct pbl_ram *ram) {
  int ret;

  ret = prv_power_on(ram);
  if (ret != 0) {
    return ret;
  }

  ret = prv_identify(ram);
  if (ret != 0) {
    (void)prv_power_off(ram);
    return ret;
  }

  // Off until it is used
  return prv_power_off(ram);
}

const struct pbl_ram_ops pbl_ram_xccela_psram_ops = {
  .init = prv_init,
  .power_on = prv_power_on,
  .power_off = prv_power_off,
  .retain = prv_retain,
  .resume = prv_resume,
  .quiesce = prv_quiesce,
};

#include PBL_DT_INSTANCES(apmemory_xccela_psram)
