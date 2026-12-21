/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/crypto/driver.h>
#include <pbl/drivers/crypto/sf32lb.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_aes.h>

#define SHA256_BLOCK_SIZE 64U
#define AES_BLOCK_SIZE    16U

// Bytes processed with interrupts locked: four SHA-256 blocks, or eight AES blocks in and out
#define BURST_LEN 256U

#define SHA256_BURST_BLOCKS (BURST_LEN / SHA256_BLOCK_SIZE)
#define AES_BURST_BLOCKS    (BURST_LEN / 2U / AES_BLOCK_SIZE)
#define AES_OUT_OFFSET      (BURST_LEN / 2U)

#define TIMEOUT_US 1000U

#define HASH_SETTING PBL_FIELD_PREP(AES_HASH_SETTING_MODE_MASK, AES_HASH_SETTING_MODE_SHA256)

// The engine masters the bus: data goes through a buffer in SRAM, which needs no address
// translation and owns its cache lines.
static uint8_t s_buf[BURST_LEN] PBL_ALIGNED(PBL_DCACHE_LINE_SIZE);

static_assert((AES_OUT_OFFSET % PBL_DCACHE_LINE_SIZE) == 0U);

static inline uint32_t prv_getreg(const struct pbl_crypto_sf32lb *engine, uint32_t offset) {
  return pbl_readl(engine->base + offset);
}

static inline void prv_putreg(const struct pbl_crypto_sf32lb *engine, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, engine->base + offset);
}

static int prv_wait(const struct pbl_crypto_sf32lb *engine, uint32_t busy, uint32_t errors,
                    uint32_t reset) {
  int ret = PBL_POLL_BUSY_US((prv_getreg(engine, SF32LB52_AES_STATUS_OFFSET) & busy) == 0U, 0,
                             TIMEOUT_US);
  const uint32_t irq = prv_getreg(engine, SF32LB52_AES_IRQ_OFFSET);

  prv_putreg(engine, SF32LB52_AES_IRQ_OFFSET, irq);
  if ((ret == 0) && ((irq & errors) != 0U)) {
    ret = -EIO;
  }
  if (ret != 0) {
    prv_putreg(engine, SF32LB52_AES_COMMAND_OFFSET, reset);
    prv_putreg(engine, SF32LB52_AES_COMMAND_OFFSET, 0);
  }

  return ret;
}

static int prv_sha256_burst(const struct pbl_crypto_sf32lb *engine, uint32_t state[8],
                            const uint8_t *data, size_t nblocks) {
  const size_t len = nblocks * SHA256_BLOCK_SIZE;
  int ret;

  memcpy(s_buf, data, len);
  pbl_dcache_flush_range(s_buf, len);

  prv_putreg(engine, SF32LB52_AES_COMMAND_OFFSET, AES_COMMAND_HASH_RESET);
  prv_putreg(engine, SF32LB52_AES_COMMAND_OFFSET, 0);

  // The engine holds the chaining value as big-endian words.
  for (unsigned int i = 0; i < 8U; i++) {
    prv_putreg(engine, SF32LB52_AES_HASH_IV_OFFSET(i), PBL_BSWAP32(state[i]));
  }
  // The load takes the mode and IV selection from before the write that triggers it.
  prv_putreg(engine, SF32LB52_AES_HASH_SETTING_OFFSET, HASH_SETTING | AES_HASH_SETTING_IV_SEL);
  prv_putreg(engine, SF32LB52_AES_HASH_SETTING_OFFSET,
             HASH_SETTING | AES_HASH_SETTING_IV_SEL | AES_HASH_SETTING_IV_LOAD);
  prv_putreg(engine, SF32LB52_AES_HASH_SETTING_OFFSET, HASH_SETTING);

  prv_putreg(engine, SF32LB52_AES_SETTING_OFFSET, 0);
  prv_putreg(engine, SF32LB52_AES_HASH_DMA_IN_OFFSET, (uint32_t)(uintptr_t)s_buf);
  prv_putreg(engine, SF32LB52_AES_HASH_DMA_DATA_OFFSET, len);
  prv_putreg(engine, SF32LB52_AES_COMMAND_OFFSET, AES_COMMAND_HASH_START);

  ret = prv_wait(engine, AES_STATUS_HASH_BUSY, AES_IRQ_HASH_BUS_ERR | AES_IRQ_HASH_PAD_ERR,
                 AES_COMMAND_HASH_RESET);
  if (ret != 0) {
    return ret;
  }

  for (unsigned int i = 0; i < 8U; i++) {
    state[i] = PBL_BSWAP32(prv_getreg(engine, SF32LB52_AES_HASH_RESULT_OFFSET(i)));
  }

  return 0;
}

static size_t prv_sha256(const struct pbl_crypto_sf32lb *engine, uint32_t state[8],
                         const uint8_t *data, size_t nblocks) {
  size_t done = 0;

  while (done < nblocks) {
    const size_t burst =
        (nblocks - done < SHA256_BURST_BLOCKS) ? (nblocks - done) : SHA256_BURST_BLOCKS;
    int ret;

    pbl_irq_lock();
    ret = pbl_clk_enable(&engine->clk);
    if (ret == 0) {
      ret = prv_sha256_burst(engine, state, &data[done * SHA256_BLOCK_SIZE], burst);
      pbl_clk_disable(&engine->clk);
    }
    pbl_irq_unlock();

    if (ret != 0) {
      break;
    }

    done += burst;
  }

  return done;
}

static int prv_aes_burst(const struct pbl_crypto_sf32lb *engine, uint32_t setting,
                         const uint8_t *key, size_t key_len, uint8_t *out, const uint8_t *in,
                         size_t nblocks) {
  const size_t len = nblocks * AES_BLOCK_SIZE;
  int ret;

  memcpy(s_buf, in, len);
  pbl_dcache_flush_range(s_buf, len);
  pbl_dcache_flush_invalidate_range(&s_buf[AES_OUT_OFFSET], len);

  for (unsigned int i = 0; i < key_len / 4U; i++) {
    uint32_t word;
    memcpy(&word, &key[4U * i], sizeof(word));
    prv_putreg(engine, SF32LB52_AES_EXT_KEY_OFFSET(i), word);
  }
  prv_putreg(engine, SF32LB52_AES_AES_SETTING_OFFSET, setting);

  prv_putreg(engine, SF32LB52_AES_SETTING_OFFSET, 0);
  prv_putreg(engine, SF32LB52_AES_DMA_IN_OFFSET, (uint32_t)(uintptr_t)s_buf);
  prv_putreg(engine, SF32LB52_AES_DMA_OUT_OFFSET, (uint32_t)(uintptr_t)&s_buf[AES_OUT_OFFSET]);
  prv_putreg(engine, SF32LB52_AES_DMA_DATA_OFFSET, nblocks);
  prv_putreg(engine, SF32LB52_AES_COMMAND_OFFSET, AES_COMMAND_START);

  ret =
      prv_wait(engine, AES_STATUS_BUSY, AES_IRQ_BUS_ERR | AES_IRQ_SETUP_ERR, AES_COMMAND_AES_RESET);
  if (ret != 0) {
    return ret;
  }

  pbl_dcache_invalidate_range(&s_buf[AES_OUT_OFFSET], len);
  memcpy(out, &s_buf[AES_OUT_OFFSET], len);

  return 0;
}

static size_t prv_aes(const struct pbl_crypto_sf32lb *engine, bool encrypt, const uint8_t *key,
                      size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  uint32_t length;
  size_t done = 0;

  switch (key_len) {
    case 16:
      length = AES_AES_SETTING_LENGTH_128;
      break;
    case 24:
      length = AES_AES_SETTING_LENGTH_192;
      break;
    case 32:
      length = AES_AES_SETTING_LENGTH_256;
      break;
    default:
      return 0;
  }

  const uint32_t setting = PBL_FIELD_PREP(AES_AES_SETTING_MODE_MASK, AES_AES_SETTING_MODE_ECB) |
                           PBL_FIELD_PREP(AES_AES_SETTING_LENGTH_MASK, length) |
                           (encrypt ? AES_AES_SETTING_ENCRYPT : 0U);

  while (done < nblocks) {
    const size_t burst = (nblocks - done < AES_BURST_BLOCKS) ? (nblocks - done) : AES_BURST_BLOCKS;
    const size_t offset = done * AES_BLOCK_SIZE;
    int ret;

    pbl_irq_lock();
    ret = pbl_clk_enable(&engine->clk);
    if (ret == 0) {
      ret = prv_aes_burst(engine, setting, key, key_len, &out[offset], &in[offset], burst);
      pbl_clk_disable(&engine->clk);
    }
    pbl_irq_unlock();

    if (ret != 0) {
      break;
    }

    done += burst;
  }

  return done;
}

static size_t prv_sha256_blocks(const struct pbl_crypto *crypto, uint32_t state[8],
                                const void *data, size_t nblocks) {
  return prv_sha256(PBL_CONTAINER_OF(crypto, const struct pbl_crypto_sf32lb, crypto), state, data,
                    nblocks);
}

static size_t prv_aes_ecb(const struct pbl_crypto *crypto, bool encrypt, const uint8_t *key,
                          size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  return prv_aes(PBL_CONTAINER_OF(crypto, const struct pbl_crypto_sf32lb, crypto), encrypt, key,
                 key_len, out, in, nblocks);
}

const struct pbl_crypto_ops pbl_crypto_sf32lb_ops = {
  .sha256_blocks = prv_sha256_blocks,
  .aes_ecb = prv_aes_ecb,
};

const struct pbl_crypto_ops pbl_crypto_sf32lb58_ops = {
  .aes_ecb = prv_aes_ecb,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_aes)
#include PBL_DT_INSTANCES(sifli_sf32lb58_aes)
