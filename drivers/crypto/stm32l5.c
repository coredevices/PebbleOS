/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/crypto/driver.h>
#include <pbl/drivers/crypto/stm32l5.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/stm32l5_aes.h>

#define AES_BLOCK_SIZE  16U
#define AES_BLOCK_WORDS (AES_BLOCK_SIZE / 4U)

// Blocks processed with interrupts locked
#define BURST_BLOCKS 8U

#define TIMEOUT_US 100U

static inline uint32_t prv_getreg(const struct pbl_crypto_stm32l5 *aes, uint32_t offset) {
  return pbl_readl(aes->base + offset);
}

static inline void prv_putreg(const struct pbl_crypto_stm32l5 *aes, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, aes->base + offset);
}

static int prv_wait_ccf(const struct pbl_crypto_stm32l5 *aes, uint32_t cr) {
  uint32_t sr;
  int ret;

  ret = PBL_POLL_BUSY_US(((sr = prv_getreg(aes, STM32L5_AES_SR_OFFSET)) &
                          (AES_SR_CCF | AES_SR_RDERR | AES_SR_WRERR)) != 0U,
                         0, TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(aes, STM32L5_AES_CR_OFFSET, cr | AES_CR_CCFC | AES_CR_ERRC);

  return (sr & (AES_SR_RDERR | AES_SR_WRERR)) != 0U ? -EIO : 0;
}

// The first word of the key goes to the highest key register
static void prv_load_key(const struct pbl_crypto_stm32l5 *aes, const uint8_t *key, size_t key_len) {
  const size_t nwords = key_len / 4U;

  for (size_t i = 0U; i < nwords; i++) {
    const size_t idx = nwords - 1U - i;
    const uint32_t offset = idx < 4U ? STM32L5_AES_KEYR0_OFFSET + (idx * 4U)
                                     : STM32L5_AES_KEYR4_OFFSET + ((idx - 4U) * 4U);

    prv_putreg(aes, offset, pbl_get_be32(&key[i * 4U]));
  }
}

static int prv_burst(const struct pbl_crypto_stm32l5 *aes, bool encrypt, const uint8_t *key,
                     size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  const uint32_t keysize = key_len == 32U ? AES_CR_KEYSIZE : 0U;
  uint32_t cr;
  int ret = 0;

  // Decryption runs on the last round key, which the coprocessor derives first
  if (!encrypt) {
    cr = PBL_FIELD_PREP(AES_CR_MODE_MASK, AES_CR_MODE_KEY_DERIVE) | keysize;
    prv_putreg(aes, STM32L5_AES_CR_OFFSET, cr);
    prv_load_key(aes, key, key_len);
    prv_putreg(aes, STM32L5_AES_CR_OFFSET, cr | AES_CR_EN);
    ret = prv_wait_ccf(aes, cr);
    if (ret != 0) {
      return ret;
    }
    cr = PBL_FIELD_PREP(AES_CR_MODE_MASK, AES_CR_MODE_DECRYPT) | keysize;
    prv_putreg(aes, STM32L5_AES_CR_OFFSET, cr);
  } else {
    cr = PBL_FIELD_PREP(AES_CR_MODE_MASK, AES_CR_MODE_ENCRYPT) | keysize;
    prv_putreg(aes, STM32L5_AES_CR_OFFSET, cr);
    prv_load_key(aes, key, key_len);
  }

  cr |= AES_CR_EN;
  prv_putreg(aes, STM32L5_AES_CR_OFFSET, cr);

  for (size_t b = 0U; b < nblocks; b++) {
    const uint8_t *src = &in[b * AES_BLOCK_SIZE];
    uint8_t *dst = &out[b * AES_BLOCK_SIZE];

    for (size_t w = 0U; w < AES_BLOCK_WORDS; w++) {
      prv_putreg(aes, STM32L5_AES_DINR_OFFSET, pbl_get_be32(&src[w * 4U]));
    }

    ret = prv_wait_ccf(aes, cr);
    if (ret != 0) {
      break;
    }

    for (size_t w = 0U; w < AES_BLOCK_WORDS; w++) {
      pbl_put_be32(prv_getreg(aes, STM32L5_AES_DOUTR_OFFSET), &dst[w * 4U]);
    }
  }

  prv_putreg(aes, STM32L5_AES_CR_OFFSET, 0U);

  return ret;
}

static size_t prv_aes_ecb(const struct pbl_crypto *crypto, bool encrypt, const uint8_t *key,
                          size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  const struct pbl_crypto_stm32l5 *aes =
      PBL_CONTAINER_OF(crypto, const struct pbl_crypto_stm32l5, crypto);
  size_t done = 0U;

  if (key_len != 16U && key_len != 32U) {
    return 0U;
  }

  while (done < nblocks) {
    const size_t burst = PBL_MIN(nblocks - done, BURST_BLOCKS);
    const size_t offset = done * AES_BLOCK_SIZE;
    int ret;

    pbl_irq_lock();
    ret = pbl_clk_enable(&aes->clk);
    if (ret == 0) {
      ret = prv_burst(aes, encrypt, key, key_len, &out[offset], &in[offset], burst);
      pbl_clk_disable(&aes->clk);
    }
    pbl_irq_unlock();

    if (ret != 0) {
      break;
    }

    done += burst;
  }

  return done;
}

const struct pbl_crypto_ops pbl_crypto_stm32l5_ops = {
  .aes_ecb = prv_aes_ecb,
};

#include PBL_DT_INSTANCES(st_stm32l5_aes)
