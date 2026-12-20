/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/audio/cs42l51.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#define REG_CHIP_ID      0x01U
#define REG_PWR_CTRL1    0x02U
#define REG_MIC_PWR      0x03U
#define REG_INTF_CTRL    0x04U
#define REG_DAC_OUT_CTRL 0x08U
#define REG_DAC_CTRL     0x09U
#define REG_PCMA_MIX_VOL 0x10U
#define REG_PCMB_MIX_VOL 0x11U
#define REG_AOUTA_VOL    0x16U
#define REG_AOUTB_VOL    0x17U
#define REG_PCM_MIXER    0x18U

#define CHIP_ID_MASK PBL_GENMASK(7, 3)
#define CHIP_ID      0xd8U

// Everything powered down, and the chip in standby
#define PWR_CTRL1_PDN      PBL_BIT(0)
#define PWR_CTRL1_PDN_DACA PBL_BIT(5)
#define PWR_CTRL1_PDN_DACB PBL_BIT(6)
#define PWR_CTRL1_ALL      PBL_GENMASK(6, 0)

// Speed detected from the master clock, the microphones and their bias powered down
#define MIC_PWR_AUTO_DOWN 0xaeU

// Slave, I2S on both data lines
#define INTF_CTRL_I2S 0x0cU

// Headphone gain 1, each channel muted on its own bit
#define DAC_OUT_CTRL_HP_GAIN PBL_GENMASK(7, 6)
#define DAC_OUT_CTRL_MUTE    PBL_GENMASK(1, 0)

// The PCM data to the DACs, with soft ramp
#define DAC_CTRL_PCM 0x42U

// Headphone volume, two's complement half decibels, from -102 dB to +12 dB
#define HP_VOL_MIN_MDB     (-102000)
#define HP_VOL_MAX_MDB     12000
#define HP_VOL_STEP_MDB    500
#define HP_VOL_DEFAULT_MDB (-20000)

// Reset pulse, and the wait before the control port answers
#define RESET_US 1000U
struct prv_write {
  uint8_t reg;
  uint8_t val;
};

static const struct prv_write s_playback[] = {
  {REG_PWR_CTRL1, PWR_CTRL1_ALL},
  {REG_MIC_PWR, MIC_PWR_AUTO_DOWN},
  {REG_INTF_CTRL, INTF_CTRL_I2S},
  {REG_DAC_OUT_CTRL, DAC_OUT_CTRL_HP_GAIN | DAC_OUT_CTRL_MUTE},
  {REG_DAC_CTRL, DAC_CTRL_PCM},
  {REG_PCMA_MIX_VOL, 0x00U},
  {REG_PCMB_MIX_VOL, 0x00U},
  {REG_PCM_MIXER, 0x00U},
  {REG_PWR_CTRL1, PWR_CTRL1_ALL & ~(PWR_CTRL1_PDN_DACA | PWR_CTRL1_PDN_DACB)},
  {REG_PWR_CTRL1, PWR_CTRL1_ALL & ~(PWR_CTRL1_PDN | PWR_CTRL1_PDN_DACA | PWR_CTRL1_PDN_DACB)},
};

static const struct pbl_audio_cs42l51 *prv_dev(const struct pbl_audio_codec *codec) {
  return PBL_CONTAINER_OF(codec, const struct pbl_audio_cs42l51, codec);
}

static int prv_write(const struct pbl_audio_cs42l51 *cs, uint8_t reg, uint8_t val) {
  const uint8_t buf[2] = {reg, val};

  return pbl_i2c_write(&cs->i2c, buf, sizeof(buf));
}

static int prv_read(const struct pbl_audio_cs42l51 *cs, uint8_t reg, uint8_t *val) {
  return pbl_i2c_write_read(&cs->i2c, &reg, 1U, val, 1U);
}

static int prv_set_gain_reg(const struct pbl_audio_cs42l51 *cs, int32_t gain_mdb) {
  const int32_t steps = PBL_CLAMP(gain_mdb, HP_VOL_MIN_MDB, HP_VOL_MAX_MDB) / HP_VOL_STEP_MDB;
  const uint8_t vol = (uint8_t)(steps & 0xff);
  int ret;

  ret = prv_write(cs, REG_AOUTA_VOL, vol);
  if (ret != 0) {
    return ret;
  }

  return prv_write(cs, REG_AOUTB_VOL, vol);
}

static int prv_set_mute_reg(const struct pbl_audio_cs42l51 *cs, bool mute) {
  return prv_write(cs, REG_DAC_OUT_CTRL, DAC_OUT_CTRL_HP_GAIN | (mute ? DAC_OUT_CTRL_MUTE : 0U));
}

// Out of reset only with the master clock running, or the control port loses its first transfer
static int prv_reset_release(const struct pbl_audio_cs42l51 *cs) {
  int ret;

  if (!pbl_gpio_is_connected(&cs->reset)) {
    return 0;
  }

  ret = pbl_gpio_set(&cs->reset, false);
  if (ret != 0) {
    return ret;
  }
  pbl_busy_wait_us(RESET_US);

  return 0;
}

static int prv_power_down(const struct pbl_audio_cs42l51 *cs) {
  if (pbl_gpio_is_connected(&cs->reset)) {
    return pbl_gpio_set(&cs->reset, true);
  }

  return prv_write(cs, REG_PWR_CTRL1, PWR_CTRL1_ALL | PWR_CTRL1_PDN);
}

static void prv_get_caps(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir,
                         struct pbl_audio_caps *caps) {
  if (dir != PBL_AUDIO_PLAYBACK) {
    caps->rates = 0U;
    return;
  }

  caps->gain_min_mdb = HP_VOL_MIN_MDB;
  caps->gain_max_mdb = HP_VOL_MAX_MDB;
  caps->gain_step_mdb = HP_VOL_STEP_MDB;
  caps->gain_default_mdb = HP_VOL_DEFAULT_MDB;
}

static int prv_enable_seq(const struct pbl_audio_cs42l51 *cs,
                          const struct pbl_audio_codec_cfg *cfg) {
  int ret;

  ret = prv_reset_release(cs);
  if (ret != 0) {
    return ret;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_playback); i++) {
    ret = prv_write(cs, s_playback[i].reg, s_playback[i].val);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_set_gain_reg(cs, cfg->gain_mdb);
  if (ret != 0) {
    return ret;
  }

  return prv_set_mute_reg(cs, cfg->mute);
}

// With the master clock running, from which the chip takes the rate
static int prv_enable(const struct pbl_audio_codec *codec, const struct pbl_audio_codec_cfg *cfg) {
  const struct pbl_audio_cs42l51 *cs = prv_dev(codec);
  int ret;

  if (cfg->dir != PBL_AUDIO_PLAYBACK) {
    return -ENOTSUP;
  }

  if ((cfg->fmt & PBL_AUDIO_FMT_I2S) == 0U || (cfg->fmt & PBL_AUDIO_FMT_CODEC_MASTER) != 0U) {
    return -EINVAL;
  }

  ret = prv_enable_seq(cs, cfg);
  if (ret != 0) {
    (void)prv_power_down(cs);
  }

  return ret;
}

static int prv_disable(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir,
                       uint8_t streaming) {
  const struct pbl_audio_cs42l51 *cs = prv_dev(codec);
  int ret;

  ret = prv_set_mute_reg(cs, true);
  if (ret != 0) {
    (void)prv_power_down(cs);
    return ret;
  }

  return prv_power_down(cs);
}

static int prv_set_gain(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir,
                        int32_t gain_mdb) {
  return prv_set_gain_reg(prv_dev(codec), gain_mdb);
}

static int prv_set_mute(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir, bool mute) {
  return prv_set_mute_reg(prv_dev(codec), mute);
}

int pbl_audio_cs42l51_init(const struct pbl_device *dev) {
  const struct pbl_audio_cs42l51 *cs =
      PBL_CONTAINER_OF(dev, const struct pbl_audio_cs42l51, codec.dev);
  uint8_t id;
  int ret;

  if (pbl_gpio_is_connected(&cs->reset)) {
    ret = pbl_gpio_configure(&cs->reset, PBL_GPIO_OUTPUT_ACTIVE);
    if (ret != 0) {
      return ret;
    }
    pbl_busy_wait_us(RESET_US);
    ret = pbl_gpio_set(&cs->reset, false);
    if (ret != 0) {
      return ret;
    }
    pbl_busy_wait_us(RESET_US);
  }

  ret = prv_read(cs, REG_CHIP_ID, &id);
  if (ret != 0) {
    return ret;
  }

  if ((id & CHIP_ID_MASK) != CHIP_ID) {
    return -ENODEV;
  }

  return prv_power_down(cs);
}

const struct pbl_audio_codec_ops pbl_audio_cs42l51_ops = {
  .get_caps = prv_get_caps,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_gain = prv_set_gain,
  .set_mute = prv_set_mute,
};

#include PBL_DT_INSTANCES(cirrus_cs42l51)
