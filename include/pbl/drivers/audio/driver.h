/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/audio.h>
#include <pbl/kernel/mutex.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_audio_driver Audio drivers
 * @ingroup drivers_audio
 * @brief Interface for audio drivers.
 *
 * A DAI driver embeds a struct pbl_audio_dai in its instance, sets it up with
 * PBL_AUDIO_DAI_STATE_DEFINE() and PBL_AUDIO_DAI_INIT(), implements the struct
 * pbl_audio_dai_ops the class calls and reports each period with
 * pbl_audio_period_elapsed(). Codec and amplifier drivers embed a struct
 * pbl_audio_codec or struct pbl_audio_amp, set up with PBL_AUDIO_CODEC_INIT() or
 * PBL_AUDIO_AMP_INIT(). PBL_AUDIO_CARD_DEFINE() links them into a card.
 * @{
 */

/**
 * @name Link formats
 * Flags of struct pbl_audio_link::fmt.
 * @{
 */
/** I2S framing. */
#define PBL_AUDIO_FMT_I2S PBL_BIT(0)
/** The codec drives the bit and frame clocks. */
#define PBL_AUDIO_FMT_CODEC_MASTER PBL_BIT(1)
/** PDM: the 1-bit stream of digital microphones. */
#define PBL_AUDIO_FMT_PDM PBL_BIT(2)
/** @} */

/**
 * @brief DAI driver operations.
 *
 * Called with the lock of the card held, except the sync and pointer operations, which may be
 * called from the driver's interrupt. Stream operations name their direction; the other one may
 * be streaming, as pbl_audio_is_running() on the card of the DAI tells.
 */
struct pbl_audio_dai_ops {
  /** Optional. Bring the hardware up. Returns 0, @c -ENODEV if absent, or a negative errno. */
  int (*init)(const struct pbl_audio_dai *dai);
  /**
   * Report the capabilities of direction @p dir, leaving @c rates 0 for a direction it does not
   * stream. Gain fields are ignored on a card with a codec.
   */
  void (*get_caps)(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir,
                   struct pbl_audio_caps *caps);
  /**
   * Start streaming the ring of direction @p dir, applying @p gain_mdb and @p mute before any
   * sample reaches the output. Returns 0, @c -EINVAL for a stream the hardware cannot run, or a
   * negative errno.
   */
  int (*start)(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir,
               const struct pbl_audio_stream *stream, int32_t gain_mdb, bool mute);
  /**
   * Stop streaming direction @p dir. pbl_audio_period_elapsed() is not called for it once it
   * returns.
   */
  int (*stop)(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir);
  /** Optional, required with a variable gain. Set the gain of direction @p dir while streaming. */
  int (*set_gain)(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, int32_t gain_mdb);
  /**
   * Optional. Set the mute of direction @p dir while streaming; without it, mute sets the lowest
   * gain.
   */
  int (*set_mute)(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, bool mute);
  /** Optional. Make CPU writes to a playback period visible to the hardware. */
  void (*sync_for_device)(const struct pbl_audio_dai *dai, void *buf, size_t len);
  /** Optional. Make hardware writes to a capture period visible to the CPU. */
  void (*sync_for_cpu)(const struct pbl_audio_dai *dai, void *buf, size_t len);
  /** Optional. Report the frame position of the hardware within the ring of direction @p dir. */
  int (*pointer)(const struct pbl_audio_dai *dai, enum pbl_audio_dir dir, size_t *frames);
};

/** @brief Codec configuration for a stream. */
struct pbl_audio_codec_cfg {
  /** Direction of the stream, one of @ref pbl_audio_dir. */
  enum pbl_audio_dir dir;
  /** Directions already streaming, with their path enabled, as @c PBL_BIT() of each. */
  uint8_t streaming;
  /** Sample rate, in Hz. */
  uint32_t rate;
  /** Channels per frame on the link. */
  uint8_t channels;
  /** Link format, @c PBL_AUDIO_FMT_* flags. */
  uint32_t fmt;
  /** Gain, in mdB. */
  int32_t gain_mdb;
  /** Mute. */
  bool mute;
};

/**
 * @brief Codec driver operations, called with the lock of the card held.
 *
 * Stream operations act on the path of one direction; the class tells which others stream, so
 * the codec powers down only once the last stops. A codec without @c set_gain leaves the gain and
 * mute to the DAI.
 */
struct pbl_audio_codec_ops {
  /** Optional. Power up before the stream of direction @p dir starts, as a microphone needs. */
  int (*prepare)(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir);
  /** Optional, required with @c prepare. Power down after the stream of @p dir stops. */
  int (*unprepare)(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir);
  /**
   * Optional, required with @c set_gain. Report the gain range of direction @p dir in the gain
   * fields of @p caps, and clear its rates if the codec can't run that direction.
   */
  void (*get_caps)(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir,
                   struct pbl_audio_caps *caps);
  /**
   * Optional. Power up the path of @c cfg->dir for a stream whose clocks run, ending with its gain
   * and mute applied. Powers it down again on failure.
   */
  int (*enable)(const struct pbl_audio_codec *codec, const struct pbl_audio_codec_cfg *cfg);
  /**
   * Optional, required with @c enable. Power down the path of direction @p dir, and the codec if
   * @p streaming, the directions left streaming as @c PBL_BIT() of each, is 0.
   */
  int (*disable)(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir, uint8_t streaming);
  /** Optional. Set the gain of direction @p dir while enabled. */
  int (*set_gain)(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir, int32_t gain_mdb);
  /** Optional, required with @c set_gain. Set the mute of direction @p dir while enabled. */
  int (*set_mute)(const struct pbl_audio_codec *codec, enum pbl_audio_dir dir, bool mute);
};

/** @brief A codec: a separate chip converting between the link and the analog side. */
struct pbl_audio_codec {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_audio_codec_ops *ops;
};

/** @brief Amplifier driver operations, called with the lock of the card held. */
struct pbl_audio_amp_ops {
  /** Power up, or power down again on failure. */
  int (*enable)(const struct pbl_audio_amp *amp);
  /** Power down. */
  int (*disable)(const struct pbl_audio_amp *amp);
};

/** @brief An amplifier between the output and the speaker, on while playing. */
struct pbl_audio_amp {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_audio_amp_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_audio_codec_class;
extern const struct pbl_device_class pbl_audio_amp_class;
/** @endcond */

/**
 * @brief Initializer of a struct pbl_audio_codec.
 *
 * @param sym Symbol of the codec.
 * @param _name Name.
 * @param _init Init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_AUDIO_CODEC_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                                   \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_audio_codec_class), \
    .ops = (_ops),                                                                    \
  }

/**
 * @brief Initializer of a struct pbl_audio_amp.
 *
 * @param sym Symbol of the amplifier.
 * @param _name Name.
 * @param _init Init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_AUDIO_AMP_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                                 \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_audio_amp_class), \
    .ops = (_ops),                                                                  \
  }

/** @brief What a device is wired to. */
struct pbl_audio_link {
  /** Codec on the link, or NULL. */
  const struct pbl_audio_codec *codec;
  /** Amplifier, or NULL. */
  const struct pbl_audio_amp *amp;
  /** Link format, @c PBL_AUDIO_FMT_* flags. */
  uint32_t fmt;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_audio_stream_state {
  struct pbl_audio_stream stream;
  size_t period_bytes;
  int32_t gain_mdb;
  int32_t gain_min_mdb;
  bool mute;
  bool running;
  bool xrun;
  uint8_t hw;
  uint32_t owned;
  uint64_t frame;
  uint64_t ts_us;
};

struct pbl_audio_state {
  struct pbl_mutex lock;
  struct pbl_audio_stream_state streams[PBL_AUDIO_DIRS];
};
/** @endcond */

/** @cond INTERNAL_HIDDEN */
struct pbl_audio_dai_state {
  const struct pbl_audio *card;
};
/** @endcond */

/** @brief A digital audio interface of the SoC, streaming one direction or both. */
struct pbl_audio_dai {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_audio_dai_ops *ops;
  /** Runtime state. */
  struct pbl_audio_dai_state *state;
};

/** @brief An audio device: a card, a DAI and what it is wired to, streaming both directions. */
struct pbl_audio {
  /** Device. */
  struct pbl_device dev;
  /** DAI. */
  const struct pbl_audio_dai *dai;
  /** Runtime state. */
  struct pbl_audio_state *state;
  /** What the DAI is wired to. */
  const struct pbl_audio_link *link;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_audio_class;
extern const struct pbl_device_class pbl_audio_dai_class;
int pbl_audio_dev_init(const struct pbl_device *dev);
int pbl_audio_dai_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a DAI.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_AUDIO_DAI_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);         \
  static struct pbl_audio_dai_state sym##_dai_state

/**
 * @brief Initializer for a struct pbl_audio_dai.
 *
 * @param sym Symbol of the instance, as passed to PBL_AUDIO_DAI_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_AUDIO_DAI_INIT(sym, _name, _parent, _ops)                                             \
  {                                                                                               \
    .dev =                                                                                        \
        PBL_DEVICE_INIT_CLASS(sym, _name, pbl_audio_dai_dev_init, _parent, &pbl_audio_dai_class), \
    .ops = (_ops),                                                                                \
    .state = &sym##_dai_state,                                                                    \
  }

/**
 * @brief Define a card.
 *
 * @param sym Symbol of the card, a struct pbl_audio.
 * @param _name Device name.
 * @param _dai DAI.
 * @param _codec Codec on the link, or NULL.
 * @param _amp Amplifier, or NULL.
 * @param _fmt Link framing, @ref PBL_AUDIO_FMT_I2S, @ref PBL_AUDIO_FMT_PDM or 0.
 * @param _clocks Who drives the clocks, @ref PBL_AUDIO_FMT_CODEC_MASTER or 0.
 */
#define PBL_AUDIO_CARD_DEFINE(sym, _name, _dai, _codec, _amp, _fmt, _clocks)                      \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  static struct pbl_audio_state sym##_audio_state;                                                \
  static const struct pbl_audio_link sym##_link = {                                               \
    .codec = (_codec),                                                                            \
    .amp = (_amp),                                                                                \
    .fmt = (_fmt) | (_clocks),                                                                    \
  };                                                                                              \
  const struct pbl_audio sym = {                                                                  \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_audio_dev_init, &(_dai)->dev, &pbl_audio_class), \
    .dai = (_dai),                                                                                \
    .state = &sym##_audio_state,                                                                  \
    .link = &sym##_link,                                                                          \
  };                                                                                              \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

/**
 * @brief Get the card of a DAI, for drivers.
 *
 * @param dai DAI.
 * @return Card, set once it is initialized.
 */
static inline const struct pbl_audio *pbl_audio_dai_card(const struct pbl_audio_dai *dai) {
  return dai->state->card;
}

/**
 * @brief Report the end of the period the hardware was working on.
 *
 * Called by drivers from their interrupt handler, once per period, in ring order.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 */
void pbl_audio_period_elapsed(const struct pbl_audio *audio, enum pbl_audio_dir dir);

/**
 * @brief Report a hardware overrun or underrun, flagged in the next callback.
 *
 * Called by drivers, from any context.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 */
void pbl_audio_report_xrun(const struct pbl_audio *audio, enum pbl_audio_dir dir);

/**
 * @brief Get a period of a running stream, for drivers.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param idx Period index, below the number of periods.
 * @return Period.
 */
void *pbl_audio_period(const struct pbl_audio *audio, enum pbl_audio_dir dir, uint8_t idx);

/**
 * @brief Get a running stream, for drivers.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @return Stream, valid while it runs.
 */
static inline const struct pbl_audio_stream *pbl_audio_stream(const struct pbl_audio *audio,
                                                              enum pbl_audio_dir dir) {
  return &audio->state->streams[dir].stream;
}

/**
 * @brief Convert a gain in mdB to the register steps of a hardware gain stage.
 *
 * @param gain_mdb Gain in mdB.
 * @param min_mdb Gain of step 0, in mdB.
 * @param step_mdb Gain per step, in mdB.
 * @return Step, rounded down.
 */
static inline int32_t pbl_audio_gain_to_step(int32_t gain_mdb, int32_t min_mdb, int32_t step_mdb) {
  return (gain_mdb - min_mdb) / step_mdb;
}

/** @} */
