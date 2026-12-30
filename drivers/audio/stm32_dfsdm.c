/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/audio/stm32_dfsdm.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <hardware/stm32_dfsdm.h>

static_assert(PBL_DCACHE_LINE_SIZE <= PBL_AUDIO_BUF_ALIGN,
              "ring buffers must own their cache lines");

#define CKOUTDIV_MIN 2U
#define CKOUTDIV_MAX 256U
#define FOSR_MAX     1024U
#define DATA_BITS    24U
#define FILTER_BITS  31U

// The serial clock divided by the rate within 0.1% of it
#define RATE_TOLERANCE 1000U

// Serial clock selections dividing CKOUT by 2
#define CLK_SRC_CKOUT_HALF 2U

// Conversions the DMA controller hands over at a time
#define HALF_MS 2U

// Time microphones take to settle once clocked, silenced
#define SETTLE_MS 100U

// Gain, in 1 dB steps, as a multiplier with GAIN_FRAC fractional bits
#define GAIN_FRAC        12U
#define GAIN_MAX_MDB     42000
#define GAIN_DEFAULT_MDB 24000
#define GAIN_STEP_MDB    1000

// Time constant of the offset removal, in samples, as a power of 2, shorter while settling
#define DC_SHIFT        7U
#define DC_SHIFT_SETTLE 5U
#define DC_FRAC         16U

static const uint32_t s_rates[] = {8000U, 16000U, 32000U, 48000U};
static const int32_t s_gain_db[] = {4096, 4596, 5157, 5786, 6492, 7284};

static const struct pbl_audio_stm32_dfsdm *prv_dev(const struct pbl_audio_dai *dai) {
  return PBL_CONTAINER_OF(dai, const struct pbl_audio_stm32_dfsdm, dai);
}

static uintptr_t prv_ch(const struct pbl_audio_stm32_dfsdm *dfsdm, uint8_t ch) {
  return dfsdm->base + STM32_DFSDM_CH_OFFSET(ch);
}

static uintptr_t prv_flt(const struct pbl_audio_stm32_dfsdm *dfsdm) {
  return dfsdm->base + STM32_DFSDM_FLT_OFFSET(dfsdm->filter);
}

static int32_t prv_gain(int32_t gain_mdb) {
  int32_t db = (PBL_CLAMP(gain_mdb, 0, GAIN_MAX_MDB) + 500) / 1000;

  return s_gain_db[db % 6] << (db / 6);
}

// Bits of the magnitude of the filter output, FOSR to the power of the order
static uint32_t prv_output_bits(uint32_t fosr, uint8_t order) {
  uint64_t full = 1U;
  uint32_t bits = 0U;

  for (uint8_t i = 0U; i < order; i++) {
    full *= fosr;
  }

  while ((1ULL << bits) < full) {
    bits++;
  }

  return bits;
}

// The divider of the audio clock to the serial clock, and the oversampling of the filter for a
// rate, which the filter must hold in its 32 bits, sign included
static int prv_clocks(const struct pbl_audio_stm32_dfsdm *dfsdm, uint32_t rate, uint32_t *div,
                      uint32_t *fosr) {
  uint64_t audio_mhz;
  uint64_t bit_mhz;
  uint64_t target_mhz = (uint64_t)dfsdm->ckout_hz * PBL_MILLIHZ_PER_HZ;
  uint64_t rate_mhz = (uint64_t)rate * PBL_MILLIHZ_PER_HZ;
  uint64_t err;
  int ret;

  ret = pbl_clk_get_rate(&dfsdm->audio_clk, &audio_mhz);
  if (ret != 0) {
    return ret;
  }

  if (target_mhz == 0U) {
    return -EINVAL;
  }

  *div = (uint32_t)((audio_mhz + target_mhz / 2U) / target_mhz);
  if (*div < CKOUTDIV_MIN || *div > CKOUTDIV_MAX) {
    return -EINVAL;
  }

  bit_mhz = audio_mhz / *div;
  if (dfsdm->clk_src >= CLK_SRC_CKOUT_HALF) {
    bit_mhz /= 2U;
  }

  *fosr = (uint32_t)((bit_mhz + rate_mhz / 2U) / rate_mhz);
  if (*fosr == 0U || *fosr > FOSR_MAX || prv_output_bits(*fosr, dfsdm->order) > FILTER_BITS) {
    return -EINVAL;
  }

  err = (bit_mhz > *fosr * rate_mhz) ? bit_mhz - *fosr * rate_mhz : *fosr * rate_mhz - bit_mhz;
  if (err * RATE_TOLERANCE > bit_mhz) {
    return -EINVAL;
  }

  return 0;
}

static void prv_done(void *arg, int status) {
  const struct pbl_audio_stm32_dfsdm *dfsdm = arg;
  const struct pbl_audio *card = pbl_audio_dai_card(&dfsdm->dai);
  struct pbl_audio_stm32_dfsdm_state *st = dfsdm->state;
  const struct pbl_audio_stream *stream = &st->stream;
  const uint32_t *in;

  if (status != 0) {
    pbl_audio_report_xrun(card, PBL_AUDIO_CAPTURE);
    return;
  }

  in = st->ring + st->half * st->half_words;
  st->half ^= 1U;
  pbl_dcache_invalidate_range((void *)in, st->half_words * sizeof(uint32_t));

  for (size_t i = 0U; i < st->half_words; i++) {
    int16_t *out = (int16_t *)stream->buf +
                   ((size_t)st->period * stream->period_frames + st->frame) * stream->channels;
    int32_t x = (int32_t)in[i] >> DFSDM_FLTRDATAR_RDATA_SHIFT;
    int64_t y;

    st->dc += (((int64_t)x << DC_FRAC) - st->dc) >> (st->settle > 0U ? DC_SHIFT_SETTLE : DC_SHIFT);

    y = ((((int64_t)x << DC_FRAC) - st->dc) * st->gain) >> (DC_FRAC + GAIN_FRAC + st->shift);
    if (st->mute || st->settle > 0U) {
      y = 0;
    }
    if (st->settle > 0U) {
      st->settle--;
    }

    for (uint8_t ch = 0U; ch < stream->channels; ch++) {
      out[ch] = (int16_t)PBL_CLAMP(y, -INT16_MAX, INT16_MAX);
    }

    st->frame++;
    if (st->frame == stream->period_frames) {
      st->frame = 0U;
      st->period = (st->period + 1U) % stream->periods;
      pbl_audio_period_elapsed(card, PBL_AUDIO_CAPTURE);
    }
  }
}

static int prv_init(const struct pbl_audio_dai *dai) {
  const struct pbl_audio_stm32_dfsdm *dfsdm = prv_dev(dai);

  if ((pbl_audio_dai_card(dai)->link->fmt & PBL_AUDIO_FMT_PDM) == 0U || dfsdm->order == 0U ||
      dfsdm->order > 5U) {
    return -ENOTSUP;
  }

  return pbl_pinctrl_select_state(dfsdm->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

static void prv_get_caps(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir,
                         struct pbl_audio_caps *caps) {
  const struct pbl_audio_stm32_dfsdm *dfsdm = prv_dev(dai);
  uint32_t div;
  uint32_t fosr;

  if (dir != PBL_AUDIO_CAPTURE) {
    return;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_rates); i++) {
    if (prv_clocks(dfsdm, s_rates[i], &div, &fosr) == 0) {
      caps->rates |= pbl_audio_rate_bit(s_rates[i]);
    }
  }
  caps->min_channels = 1U;
  caps->max_channels = 2U;
  caps->gain_min_mdb = 0;
  caps->gain_max_mdb = GAIN_MAX_MDB;
  caps->gain_step_mdb = GAIN_STEP_MDB;
  caps->gain_default_mdb = GAIN_DEFAULT_MDB;
}

static void prv_disable(const struct pbl_audio_stm32_dfsdm *dfsdm) {
  pbl_writel(0U, prv_flt(dfsdm) + STM32_DFSDM_FLTCR1_OFFSET);
  pbl_writel(DFSDM_FLTICR_ALL, prv_flt(dfsdm) + STM32_DFSDM_FLTICR_OFFSET);
  pbl_modifyl(DFSDM_CHCFGR1_CHEN, 0U, prv_ch(dfsdm, dfsdm->channel) + STM32_DFSDM_CHCFGR1_OFFSET);
  pbl_modifyl(DFSDM_CHCFGR1_DFSDMEN, 0U, prv_ch(dfsdm, 0U) + STM32_DFSDM_CHCFGR1_OFFSET);
}

static void prv_free(const struct pbl_audio_stm32_dfsdm *dfsdm) {
  pbl_audio_buf_free(dfsdm->state->ring);
  dfsdm->state->ring = nullptr;
}

static int prv_configure(const struct pbl_audio_stm32_dfsdm *dfsdm,
                         const struct pbl_audio_stream *stream, int32_t gain_mdb, bool mute) {
  struct pbl_audio_stm32_dfsdm_state *st = dfsdm->state;
  const struct pbl_dma_slave_config cfg = {
    .src_addr = prv_flt(dfsdm) + STM32_DFSDM_FLTRDATAR_OFFSET,
    .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_4_BYTES,
  };
  uint32_t div;
  uint32_t fosr;
  uint32_t bits;
  uint32_t rbs;
  int ret;

  ret = prv_clocks(dfsdm, stream->rate, &div, &fosr);
  if (ret != 0) {
    return ret;
  }

  // The output, signed, keeps to the data width, then scales to 16 bits
  bits = prv_output_bits(fosr, dfsdm->order);
  rbs = (bits + 1U > DATA_BITS) ? bits + 1U - DATA_BITS : 0U;
  if (bits - rbs < 15U) {
    return -EINVAL;
  }

  st->stream = *stream;
  st->half_words = stream->rate * HALF_MS / 1000U;
  st->half = 0U;
  st->period = 0U;
  st->frame = 0U;
  st->dc = 0;
  st->shift = (uint8_t)(bits - rbs - 15U);
  st->gain = prv_gain(gain_mdb);
  st->settle = stream->rate * SETTLE_MS / 1000U;
  st->mute = mute;

  st->ring = pbl_audio_buf_alloc(2U * st->half_words * sizeof(uint32_t));
  if (st->ring == nullptr) {
    return -ENOMEM;
  }

  prv_disable(dfsdm);

  pbl_modifyl(DFSDM_CHCFGR1_CKOUTSRC | DFSDM_CHCFGR1_CKOUTDIV_MASK,
              DFSDM_CHCFGR1_CKOUTSRC | PBL_FIELD_PREP(DFSDM_CHCFGR1_CKOUTDIV_MASK, div - 1U),
              prv_ch(dfsdm, 0U) + STM32_DFSDM_CHCFGR1_OFFSET);
  pbl_modifyl(DFSDM_CHCFGR1_CHINSEL | DFSDM_CHCFGR1_SPICKSEL_MASK | DFSDM_CHCFGR1_SITP_MASK,
              PBL_FIELD_PREP(DFSDM_CHCFGR1_SPICKSEL_MASK, dfsdm->clk_src) |
                  PBL_FIELD_PREP(DFSDM_CHCFGR1_SITP_MASK, dfsdm->type),
              prv_ch(dfsdm, dfsdm->channel) + STM32_DFSDM_CHCFGR1_OFFSET);
  pbl_writel(PBL_FIELD_PREP(DFSDM_CHCFGR2_DTRBS_MASK, rbs),
             prv_ch(dfsdm, dfsdm->channel) + STM32_DFSDM_CHCFGR2_OFFSET);
  pbl_writel(PBL_FIELD_PREP(DFSDM_FLTFCR_FORD_MASK, dfsdm->order) |
                 PBL_FIELD_PREP(DFSDM_FLTFCR_FOSR_MASK, fosr - 1U),
             prv_flt(dfsdm) + STM32_DFSDM_FLTFCR_OFFSET);
  pbl_writel(PBL_FIELD_PREP(DFSDM_FLTCR1_RCH_MASK, dfsdm->channel) | DFSDM_FLTCR1_FAST |
                 DFSDM_FLTCR1_RCONT | DFSDM_FLTCR1_RDMAEN,
             prv_flt(dfsdm) + STM32_DFSDM_FLTCR1_OFFSET);

  ret = pbl_dma_slave_config(dfsdm->dma, &cfg);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_dma_prep_dma_cyclic(dfsdm->dma, st->ring, 2U * st->half_words * sizeof(uint32_t),
                                st->half_words * sizeof(uint32_t), PBL_DMA_DEV_TO_MEM, prv_done,
                                (void *)dfsdm);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(0U, DFSDM_CHCFGR1_DFSDMEN, prv_ch(dfsdm, 0U) + STM32_DFSDM_CHCFGR1_OFFSET);
  pbl_modifyl(0U, DFSDM_CHCFGR1_CHEN, prv_ch(dfsdm, dfsdm->channel) + STM32_DFSDM_CHCFGR1_OFFSET);
  pbl_modifyl(0U, DFSDM_FLTCR1_DFEN, prv_flt(dfsdm) + STM32_DFSDM_FLTCR1_OFFSET);
  pbl_modifyl(0U, DFSDM_FLTCR1_RSWSTART, prv_flt(dfsdm) + STM32_DFSDM_FLTCR1_OFFSET);

  return 0;
}

// The audio clock stops in Stop
static int prv_start(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir,
                     const struct pbl_audio_stream *stream, int32_t gain_mdb, bool mute) {
  const struct pbl_audio_stm32_dfsdm *dfsdm = prv_dev(dai);
  int ret;

  ret = pbl_clk_enable(&dfsdm->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&dfsdm->audio_clk);
  if (ret != 0) {
    (void)pbl_clk_disable(&dfsdm->clk);
    return ret;
  }

  pbl_idle_state_block(SOC_STM32_IDLE_STOP);

  ret = prv_configure(dfsdm, stream, gain_mdb, mute);
  if (ret != 0) {
    prv_disable(dfsdm);
    (void)pbl_dma_terminate(dfsdm->dma);
    prv_free(dfsdm);
    pbl_idle_state_release(SOC_STM32_IDLE_STOP);
    (void)pbl_clk_disable(&dfsdm->audio_clk);
    (void)pbl_clk_disable(&dfsdm->clk);
  }

  return ret;
}

static int prv_stop(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir) {
  const struct pbl_audio_stm32_dfsdm *dfsdm = prv_dev(dai);
  int ret;

  prv_disable(dfsdm);
  (void)pbl_dma_terminate(dfsdm->dma);
  prv_free(dfsdm);
  pbl_idle_state_release(SOC_STM32_IDLE_STOP);

  ret = pbl_clk_disable(&dfsdm->audio_clk);
  if (ret != 0) {
    return ret;
  }

  return pbl_clk_disable(&dfsdm->clk);
}

static int prv_set_gain(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, int32_t gain_mdb) {
  prv_dev(dai)->state->gain = prv_gain(gain_mdb);

  return 0;
}

static int prv_set_mute(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, bool mute) {
  prv_dev(dai)->state->mute = mute;

  return 0;
}

const struct pbl_audio_dai_ops pbl_audio_stm32_dfsdm_ops = {
  .init = prv_init,
  .get_caps = prv_get_caps,
  .start = prv_start,
  .stop = prv_stop,
  .set_gain = prv_set_gain,
  .set_mute = prv_set_mute,
};

#include PBL_DT_INSTANCES(st_stm32_dfsdm_dmic)
