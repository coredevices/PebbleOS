/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/audio/stm32f4_i2s.h>
#include <pbl/drivers/spi/stm32f4_regs.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

// PDM clock rate, in multiples of the rate, and the lowest the microphones run at
#define PDM_DECIMATION    64U
#define PDM_CK_MIN_HZ     1000000U
#define PDM_GAIN_STEP_MDB 1000

// Raw samples the DMA controller hands over at a time
#define PDM_HALF_MS 2U

// Time microphones take to settle once clocked, silenced
#define PDM_SETTLE_MS 100U

#define I2SDIV_MIN 2U
#define I2SDIV_MAX 255U

static const uint32_t s_rates[] = {8000U, 16000U};

static const struct pbl_audio_stm32f4_i2s *prv_dev(const struct pbl_audio_dai *dai) {
  return PBL_CONTAINER_OF(dai, const struct pbl_audio_stm32f4_i2s, dai);
}

static inline void prv_putreg(const struct pbl_audio_stm32f4_i2s *i2s, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, i2s->base + offset);
}

// The words of a half of the ring go through the filter into the periods of the stream. Their
// first bit is their most significant, so their bytes are taken in big-endian order.
static void prv_dma_done(void *arg, int status) {
  const struct pbl_audio_stm32f4_i2s *i2s = arg;
  const struct pbl_audio *card = pbl_audio_dai_card(&i2s->dai);
  struct pbl_audio_stm32f4_i2s_state *st = i2s->state;
  const struct pbl_audio_stream *stream = &st->stream;
  const size_t bytes = st->decimation / 8U;
  uint8_t *in;
  size_t frames;

  if (status != 0) {
    pbl_audio_report_xrun(card, PBL_AUDIO_CAPTURE);
    return;
  }

  in = st->ring + st->half * st->half_bytes;
  st->half ^= 1U;

  for (size_t i = 0U; i < st->half_bytes; i += 2U) {
    uint16_t w;

    memcpy(&w, &in[i], sizeof(w));
    w = pbl_cpu_to_be16(w);
    memcpy(&in[i], &w, sizeof(w));
  }

  frames = st->half_bytes / bytes;
  while (frames > 0U) {
    size_t n = PBL_MIN(frames, stream->period_frames - st->frame);
    int16_t *out = (int16_t *)stream->buf + (size_t)st->period * stream->period_frames + st->frame;

    (void)pbl_pdm_filter_run(&st->filter, in, n * bytes, 1U, out, 1U);
    if (st->mute) {
      memset(out, 0, n * sizeof(int16_t));
    }

    in += n * bytes;
    frames -= n;
    st->frame += n;
    if (st->frame == stream->period_frames) {
      st->frame = 0U;
      st->period = (st->period + 1U) % stream->periods;
      pbl_audio_period_elapsed(card, PBL_AUDIO_CAPTURE);
    }
  }
}

static int prv_init(const struct pbl_audio_dai *dai) {
  const struct pbl_audio_stm32f4_i2s *i2s = prv_dev(dai);
  int ret;

  if ((pbl_audio_dai_card(dai)->link->fmt & PBL_AUDIO_FMT_PDM) == 0U) {
    return -ENOTSUP;
  }

  ret = pbl_clk_init(&i2s->pclk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_init(&i2s->i2sclk);
  if (ret != 0) {
    return ret;
  }

  return pbl_pinctrl_select_state(&i2s->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

static void prv_get_caps(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir,
                         struct pbl_audio_caps *caps) {
  if (dir != PBL_AUDIO_CAPTURE) {
    return;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_rates); i++) {
    caps->rates |= pbl_audio_rate_bit(s_rates[i]);
  }

  caps->min_channels = 1U;
  caps->max_channels = 1U;
  caps->gain_min_mdb = 0;
  caps->gain_max_mdb = PBL_PDM_GAIN_MAX_MDB;
  caps->gain_step_mdb = PDM_GAIN_STEP_MDB;
  caps->gain_default_mdb = CONFIG_AUDIO_STM32F4_I2S_GAIN_DEFAULT_MDB;
}

// Without a master clock output, the bit clock is the kernel clock divided by 2 * I2SDIV + ODD
static int prv_prescaler(const struct pbl_audio_stm32f4_i2s *i2s, uint64_t ck_hz, uint32_t *i2spr) {
  uint64_t rate_mhz;
  uint64_t div;
  int ret;

  ret = pbl_clk_get_rate(&i2s->i2sclk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  div = PBL_DIV_ROUND_CLOSEST(rate_mhz, ck_hz * PBL_MILLIHZ_PER_HZ);
  if (div / 2U < I2SDIV_MIN || div / 2U > I2SDIV_MAX) {
    return -EINVAL;
  }

  *i2spr = PBL_FIELD_PREP(SPI_I2SPR_I2SDIV_MASK, (uint32_t)(div / 2U)) |
           ((div % 2U) != 0U ? SPI_I2SPR_ODD : 0U);

  return 0;
}

static void prv_disable(const struct pbl_audio_stm32f4_i2s *i2s) {
  prv_putreg(i2s, STM32F4_SPI_I2SCFGR_OFFSET, 0U);
  prv_putreg(i2s, STM32F4_SPI_CR2_OFFSET, 0U);
  (void)pbl_readl(i2s->base + STM32F4_SPI_DR_OFFSET);
  (void)pbl_readl(i2s->base + STM32F4_SPI_SR_OFFSET);
}

static void prv_free(const struct pbl_audio_stm32f4_i2s *i2s) {
  struct pbl_audio_stm32f4_i2s_state *st = i2s->state;

  pbl_audio_buf_free(st->ring);
  st->ring = nullptr;
}

static int prv_capture_start(const struct pbl_audio_stm32f4_i2s *i2s,
                             const struct pbl_audio_stream *stream, int32_t gain_mdb, bool mute) {
  struct pbl_audio_stm32f4_i2s_state *st = i2s->state;
  const struct pbl_dma_slave_config cfg = {
    .src_addr = i2s->base + STM32F4_SPI_DR_OFFSET,
    .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_2_BYTES,
  };
  uint32_t i2spr;
  int ret;

  st->decimation = PDM_DECIMATION;
  while (stream->rate * st->decimation < PDM_CK_MIN_HZ) {
    st->decimation *= 2U;
  }

  ret = prv_prescaler(i2s, (uint64_t)stream->rate * st->decimation, &i2spr);
  if (ret != 0) {
    return ret;
  }

  st->stream = *stream;
  st->half_bytes = stream->rate * PDM_HALF_MS / 1000U * (st->decimation / 8U);
  st->half = 0U;
  st->period = 0U;
  st->frame = 0U;
  st->mute = mute;

  ret = pbl_pdm_filter_init(&st->filter, st->decimation, stream->rate * PDM_SETTLE_MS / 1000U);
  if (ret != 0) {
    return ret;
  }
  pbl_pdm_filter_set_gain(&st->filter, gain_mdb);

  st->ring = pbl_audio_buf_alloc(2U * st->half_bytes);
  if (st->ring == nullptr) {
    return -ENOMEM;
  }

  prv_disable(i2s);
  prv_putreg(i2s, STM32F4_SPI_I2SPR_OFFSET, i2spr);
  // The microphone changes its data on the rising edge, sampled on the falling one
  prv_putreg(
      i2s, STM32F4_SPI_I2SCFGR_OFFSET,
      SPI_I2SCFGR_I2SMOD | PBL_FIELD_PREP(SPI_I2SCFGR_I2SCFG_MASK, SPI_I2SCFGR_I2SCFG_MASTER_RX) |
          PBL_FIELD_PREP(SPI_I2SCFGR_I2SSTD_MASK, SPI_I2SCFGR_I2SSTD_MSB) | SPI_I2SCFGR_CKPOL);

  ret = pbl_dma_slave_config(i2s->dma, &cfg);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_dma_prep_dma_cyclic(i2s->dma, st->ring, 2U * st->half_bytes, st->half_bytes,
                                PBL_DMA_DEV_TO_MEM, prv_dma_done, (void *)i2s);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(i2s, STM32F4_SPI_CR2_OFFSET, SPI_CR2_RXDMAEN);
  pbl_modifyl(0U, SPI_I2SCFGR_I2SE, i2s->base + STM32F4_SPI_I2SCFGR_OFFSET);

  return 0;
}

static void prv_clocks_off(const struct pbl_audio_stm32f4_i2s *i2s) {
  (void)pbl_clk_disable(&i2s->i2sclk);
  (void)pbl_clk_disable(&i2s->pclk);
}

// The kernel clock stops in Stop
static int prv_start(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir,
                     const struct pbl_audio_stream *stream, int32_t gain_mdb, bool mute) {
  const struct pbl_audio_stm32f4_i2s *i2s = prv_dev(dai);
  int ret;

  if (dir != PBL_AUDIO_CAPTURE) {
    return -ENOTSUP;
  }

  ret = pbl_clk_enable(&i2s->pclk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&i2s->i2sclk);
  if (ret != 0) {
    (void)pbl_clk_disable(&i2s->pclk);
    return ret;
  }

  pbl_idle_state_block(SOC_STM32_IDLE_STOP);

  ret = prv_capture_start(i2s, stream, gain_mdb, mute);
  if (ret != 0) {
    prv_disable(i2s);
    (void)pbl_dma_terminate(i2s->dma);
    prv_free(i2s);
    pbl_idle_state_release(SOC_STM32_IDLE_STOP);
    prv_clocks_off(i2s);
  }

  return ret;
}

static int prv_stop(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir) {
  const struct pbl_audio_stm32f4_i2s *i2s = prv_dev(dai);

  prv_disable(i2s);
  (void)pbl_dma_terminate(i2s->dma);
  prv_free(i2s);
  pbl_idle_state_release(SOC_STM32_IDLE_STOP);
  prv_clocks_off(i2s);

  return 0;
}

static int prv_set_gain(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, int32_t gain_mdb) {
  pbl_irq_lock();
  pbl_pdm_filter_set_gain(&prv_dev(dai)->state->filter, gain_mdb);
  pbl_irq_unlock();

  return 0;
}

static int prv_set_mute(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, bool mute) {
  prv_dev(dai)->state->mute = mute;

  return 0;
}

const struct pbl_audio_dai_ops pbl_audio_stm32f4_i2s_ops = {
  .init = prv_init,
  .get_caps = prv_get_caps,
  .start = prv_start,
  .stop = prv_stop,
  .set_gain = prv_set_gain,
  .set_mute = prv_set_mute,
};

#include PBL_DT_INSTANCES(st_stm32f4_i2s)
