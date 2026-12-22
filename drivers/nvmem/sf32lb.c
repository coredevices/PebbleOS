/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/nvmem/sf32lb.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/sf32lb52_efusec.h>

#define RD_STROBE_NS    500U
#define PCLK_MAX_HZ     120000000U
#define READ_TIMEOUT_US 2000U

// Reads need the HPSYS LDO raised
#define VOUT_BOOST     3U
#define VOUT_SETTLE_US 20U

static const struct pbl_nvmem_sf32lb *prv_efuse(const struct pbl_nvmem *nvmem) {
  return PBL_CONTAINER_OF(nvmem, const struct pbl_nvmem_sf32lb, nvmem);
}

static int prv_set_timing(const struct pbl_nvmem_sf32lb *efuse) {
  uint64_t rate_mhz;
  uint32_t pclk_hz;
  uint32_t thrck;
  int ret;

  ret = pbl_clk_get_rate(&efuse->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  pclk_hz = (uint32_t)(rate_mhz / 1000U);
  if (pclk_hz > PCLK_MAX_HZ) {
    return -ERANGE;
  }

  thrck = (uint32_t)(((uint64_t)RD_STROBE_NS * pclk_hz) / PBL_NSEC_PER_SEC) + 1U;
  pbl_modifyl(EFUSEC_TIMR_THRCK_MASK, PBL_FIELD_PREP(EFUSEC_TIMR_THRCK_MASK, thrck),
              efuse->base + SF32LB52_EFUSEC_TIMR_OFFSET);

  return 0;
}

static_assert(SF32LB52_EFUSE_SIZE == SF32LB52_EFUSEC_BANK_SIZE * SF32LB52_EFUSEC_NUM_BANKS);
static_assert(SF32LB57_EFUSE_SIZE == SF32LB52_EFUSEC_BANK_SIZE * 3U);

// Raise the HPSYS LDO for a read, where the series needs it, returning what to restore
static uint32_t prv_vout_boost(const struct pbl_nvmem_sf32lb *efuse) {
  const uint32_t max = PBL_FIELD_GET(efuse->vout_mask, UINT32_MAX);
  const uint32_t vout_saved = pbl_readl(efuse->vout) & efuse->vout_mask;
  uint32_t vout_read = PBL_FIELD_GET(efuse->vout_mask, vout_saved) + VOUT_BOOST;

  if (vout_read < efuse->vout_min) {
    vout_read = efuse->vout_min;
  } else if (vout_read > max) {
    vout_read = max;
  }

  pbl_modifyl(efuse->vout_mask, PBL_FIELD_PREP(efuse->vout_mask, vout_read), efuse->vout);
  pbl_busy_wait_us(VOUT_SETTLE_US);

  return vout_saved;
}

static int prv_read_bank(const struct pbl_nvmem_sf32lb *efuse, unsigned int bank,
                         unsigned int offset, uint8_t *val, size_t bytes) {
  const uintptr_t data = efuse->base + SF32LB52_EFUSEC_BANK_DATA_OFFSET(bank);
  const uintptr_t sr = efuse->base + SF32LB52_EFUSEC_SR_OFFSET;
  const uintptr_t cr = efuse->base + SF32LB52_EFUSEC_CR_OFFSET;
  uint32_t vout_saved = 0U;
  int ret;

  if (efuse->vout != 0U) {
    vout_saved = prv_vout_boost(efuse);
  }

  pbl_writel(PBL_FIELD_PREP(EFUSEC_CR_BANKSEL_MASK, bank), cr);
  pbl_modifyl(0U, EFUSEC_CR_EN, cr);

  ret = PBL_POLL_BUSY_US((pbl_readl(sr) & EFUSEC_SR_DONE) != 0U, 1U, READ_TIMEOUT_US);
  pbl_modifyl(0U, EFUSEC_SR_DONE, sr);

  if (ret == 0) {
    for (size_t i = 0U; i < bytes; i += SF32LB52_EFUSE_WORD_SIZE) {
      uint32_t word = pbl_readl(data + offset + i);

      memcpy(&val[i], &word, sizeof(word));
    }
  }

  if (efuse->vout != 0U) {
    pbl_modifyl(efuse->vout_mask, vout_saved, efuse->vout);
  }

  return ret;
}

static int prv_read_locked(const struct pbl_nvmem_sf32lb *efuse, unsigned int offset, uint8_t *val,
                           size_t bytes) {
  int ret;

  if (efuse->read_timing) {
    ret = prv_set_timing(efuse);
    if (ret != 0) {
      return ret;
    }
  }

  while (bytes > 0U) {
    const unsigned int bank_offset = offset % SF32LB52_EFUSEC_BANK_SIZE;
    const size_t len = PBL_MIN(bytes, SF32LB52_EFUSEC_BANK_SIZE - bank_offset);

    ret = prv_read_bank(efuse, offset / SF32LB52_EFUSEC_BANK_SIZE, bank_offset, val, len);
    if (ret != 0) {
      return ret;
    }

    offset += len;
    val += len;
    bytes -= len;
  }

  return 0;
}

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  const struct pbl_nvmem_sf32lb *efuse = prv_efuse(nvmem);
  int ret;

  ret = pbl_clk_enable(&efuse->clk);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_lock();
  ret = prv_read_locked(efuse, offset, val, bytes);
  pbl_irq_unlock();

  (void)pbl_clk_disable(&efuse->clk);

  return ret;
}

const struct pbl_nvmem_ops pbl_nvmem_sf32lb_ops = {
  .reg_read = prv_reg_read,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_efuse_nvmem)
#include PBL_DT_INSTANCES(sifli_sf32lb57_efuse_nvmem)
#include PBL_DT_INSTANCES(sifli_sf32lb58_efuse_nvmem)
