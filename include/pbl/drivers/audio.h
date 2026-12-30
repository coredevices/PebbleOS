/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_audio Audio
 * @ingroup drivers
 * @brief Audio stream class.
 *
 * An audio device is a struct pbl_audio with a stream per direction it supports, playback and
 * capture, each between a ring of periods in memory and the hardware. The two run independently
 * and calls name the one they act on. The client owns the ring: interleaved signed 16-bit
 * samples, @c periods periods of @c period_frames frames each, aligned and padded to
 * @ref PBL_AUDIO_BUF_ALIGN (pbl_audio_buf_alloc() returns such a buffer). The hardware works
 * through the periods in order and wraps around.
 *
 * Each time the hardware finishes a period, the class calls the client's @c period_done callback
 * from the driver's interrupt with that period and the stream position. The client then owns the
 * period until it gives it back with pbl_audio_period_ready(), from the callback or later:
 *
 * - Playback: the period has been played and is handed out zero-filled; the client refills it.
 *   A period the client has not given back when the hardware reaches it again plays silence and
 *   sets @c xrun in the next callback. The ring is played from its initial contents, so fill it,
 *   with silence if nothing else, before starting.
 * - Capture: the period holds new samples; the client releases it once it has read them. A
 *   period still held when the hardware needs it again is overwritten, and @c xrun is set.
 *
 * @code{.c}
 * static void prv_period_done(const struct pbl_audio *audio, enum pbl_audio_dir dir, void *period,
 *                             const struct pbl_audio_pos *pos, void *arg) {
 *   fill(period);
 *   (void)pbl_audio_period_ready(audio, dir, period);
 * }
 *
 * const struct pbl_audio_stream stream = {
 *   .rate = 16000,
 *   .channels = 1,
 *   .buf = ring,
 *   .period_frames = 512,
 *   .periods = 2,
 *   .period_done = prv_period_done,
 * };
 *
 * ret = pbl_audio_start(SPEAKER, PBL_AUDIO_PLAYBACK, &stream);
 * ...
 * ret = pbl_audio_stop(SPEAKER, PBL_AUDIO_PLAYBACK);
 * @endcode
 *
 * Positions count the frames the hardware has transferred since the stream started, stamped
 * with the uptime at the period boundary, on the same timebase for every device. A playback
 * period handed out at frame @c f starts playing at frame
 * @c f + (periods - 1) * period_frames; a capture period handed out at frame @c f holds frames
 * @c f - period_frames to @c f.
 *
 * Gain is in millibels (mdB) and mute is separate from it, both per direction. They take effect
 * at once while streaming and are kept for the next start otherwise.
 *
 * An audio device is a card, as in Linux: a digital audio interface (DAI) of the SoC, the
 * struct pbl_audio_dai a driver implements, linked to a codec and an amplifier by a struct
 * pbl_audio_link. The link is full duplex: one DAI and one codec serve both directions, under
 * the lock of the card. The class powers them around each stream: the amplifier on before a
 * playback stream and off after it, the codec path of the direction up once its stream runs (it
 * may need its clocks) and down before it stops, and routes gain and mute to the codec.
 *
 * Calls other than pbl_audio_period_ready() must not be made from interrupts. They return 0 or a
 * negative errno, @c -ENODEV if the device is not ready.
 * @{
 */

struct pbl_audio;
struct pbl_audio_dai;
struct pbl_audio_codec;
struct pbl_audio_amp;

/** @brief Alignment, in bytes, of rings and their size: the largest data cache line. */
#define PBL_AUDIO_BUF_ALIGN 32U

/** @brief Most periods in a ring. */
#define PBL_AUDIO_MAX_PERIODS 32U

/** @brief Stream direction. */
enum pbl_audio_dir {
  /** From memory to the hardware. */
  PBL_AUDIO_PLAYBACK,
  /** From the hardware to memory. */
  PBL_AUDIO_CAPTURE,
};

/** @brief Number of directions. */
#define PBL_AUDIO_DIRS 2U

/**
 * @name Sample rates
 * Bits of struct pbl_audio_caps::rates.
 * @{
 */
/** 8 kHz. */
#define PBL_AUDIO_RATE_8000 PBL_BIT(0)
/** 11.025 kHz. */
#define PBL_AUDIO_RATE_11025 PBL_BIT(1)
/** 12 kHz. */
#define PBL_AUDIO_RATE_12000 PBL_BIT(2)
/** 16 kHz. */
#define PBL_AUDIO_RATE_16000 PBL_BIT(3)
/** 22.05 kHz. */
#define PBL_AUDIO_RATE_22050 PBL_BIT(4)
/** 24 kHz. */
#define PBL_AUDIO_RATE_24000 PBL_BIT(5)
/** 32 kHz. */
#define PBL_AUDIO_RATE_32000 PBL_BIT(6)
/** 44.1 kHz. */
#define PBL_AUDIO_RATE_44100 PBL_BIT(7)
/** 48 kHz. */
#define PBL_AUDIO_RATE_48000 PBL_BIT(8)
/** @} */

/** @brief Stream position at a period boundary. */
struct pbl_audio_pos {
  /** Frames the hardware has transferred since the stream started. */
  uint64_t frame;
  /** Uptime when it reached @ref frame, in microseconds. */
  uint64_t ts_us;
  /** A period was missed since the previous callback: played as silence, or overwritten. */
  bool xrun;
};

/**
 * @brief Period callback, called from the driver's interrupt.
 *
 * @param audio Device.
 * @param dir Direction of the stream, one of @ref pbl_audio_dir.
 * @param period Period the client now owns.
 * @param pos Stream position.
 * @param arg Callback argument.
 */
typedef void (*pbl_audio_period_cb)(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                                    void *period, const struct pbl_audio_pos *pos, void *arg);

/** @brief A stream. */
struct pbl_audio_stream {
  /** Sample rate, in Hz. */
  uint32_t rate;
  /** Channels per frame. */
  uint8_t channels;
  /** Ring, @ref periods periods of @ref period_frames frames. */
  void *buf;
  /** Frames per period. */
  size_t period_frames;
  /** Periods in the ring, at least 2. */
  uint8_t periods;
  /** Period callback. */
  pbl_audio_period_cb period_done;
  /** Callback argument. */
  void *arg;
};

/** @brief What a device can do. */
struct pbl_audio_caps {
  /** Supported rates, @c PBL_AUDIO_RATE_* bits. */
  uint32_t rates;
  /** Fewest channels per frame. */
  uint8_t min_channels;
  /** Most channels per frame. */
  uint8_t max_channels;
  /** Most periods in a ring, 0 for @ref PBL_AUDIO_MAX_PERIODS. */
  uint8_t max_periods;
  /** Lowest gain, in mdB. Equal to @ref gain_max_mdb if the gain is fixed. */
  int32_t gain_min_mdb;
  /** Highest gain, in mdB. */
  int32_t gain_max_mdb;
  /** Gain step, in mdB, 0 if the gain is fixed. */
  int32_t gain_step_mdb;
  /** Gain after initialization, in mdB. */
  int32_t gain_default_mdb;
};

/** @brief The board's speaker, a device that plays. */
extern const struct pbl_audio *const SPEAKER;

/** @brief The board's microphone, a device that records; may be the speaker's card. */
extern const struct pbl_audio *const MIC;

/**
 * @brief Get what a device can do in a direction, including its codec.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param[out] caps Capabilities.
 * @return 0, @c -ENOTSUP if the device does not stream @p dir, or another negative errno.
 */
int pbl_audio_get_caps(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                       struct pbl_audio_caps *caps);

/**
 * @brief Start streaming a direction.
 *
 * The other direction keeps streaming, though the hardware of some devices pauses it briefly.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param stream Stream; copied, but the ring must stay valid until pbl_audio_stop() returns.
 * @return 0, @c -EBUSY if streaming, @c -ENOTSUP if the device does not stream @p dir,
 * @c -EINVAL for a stream the device cannot run, or another negative errno.
 */
int pbl_audio_start(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                    const struct pbl_audio_stream *stream);

/**
 * @brief Give a period back to the hardware: refilled for playback, read for capture.
 *
 * May be called from the period callback or any other context.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param period Period from the callback.
 * @return 0, @c -EINVAL if the client does not own @p period, or @c -EAGAIN if not streaming.
 */
int pbl_audio_period_ready(const struct pbl_audio *audio, enum pbl_audio_dir dir, void *period);

/**
 * @brief Stop streaming a direction. No callback of it runs once it returns. A no-op if not
 * streaming.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @return 0 or a negative errno.
 */
int pbl_audio_stop(const struct pbl_audio *audio, enum pbl_audio_dir dir);

/**
 * @brief Set the gain of a direction.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param gain_mdb Gain in mdB, clamped to the range of the device and rounded down to its step.
 * @return 0, @c -ENOTSUP if the device does not stream @p dir, or another negative errno.
 */
int pbl_audio_set_gain(const struct pbl_audio *audio, enum pbl_audio_dir dir, int32_t gain_mdb);

/**
 * @brief Mute or unmute a direction.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param mute True to mute.
 * @return 0, @c -ENOTSUP if the device does not stream @p dir, or another negative errno.
 */
int pbl_audio_set_mute(const struct pbl_audio *audio, enum pbl_audio_dir dir, bool mute);

/**
 * @brief Get the current position of a stream.
 *
 * Exact to the frame for drivers that report their progress within a period, otherwise the
 * position at the last period boundary.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @param[out] pos Position; @c xrun is not reported.
 * @return 0, or @c -EAGAIN if not streaming.
 */
int pbl_audio_get_position(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                           struct pbl_audio_pos *pos);

/**
 * @brief Check whether a direction is streaming.
 *
 * @param audio Device.
 * @param dir Direction, one of @ref pbl_audio_dir.
 * @return True while streaming.
 */
bool pbl_audio_is_running(const struct pbl_audio *audio, enum pbl_audio_dir dir);

/**
 * @brief Get the bytes of a ring.
 *
 * @param stream Stream.
 * @return Size of the ring, rounded up to @ref PBL_AUDIO_BUF_ALIGN.
 */
size_t pbl_audio_ring_bytes(const struct pbl_audio_stream *stream);

/**
 * @brief Allocate a ring: aligned and padded to @ref PBL_AUDIO_BUF_ALIGN, reachable by DMA.
 *
 * @param size Bytes, from pbl_audio_ring_bytes().
 * @return Zeroed ring, or NULL if out of memory.
 */
void *pbl_audio_buf_alloc(size_t size);

/**
 * @brief Free a ring from pbl_audio_buf_alloc().
 *
 * @param buf Ring, or NULL.
 */
void pbl_audio_buf_free(void *buf);

/**
 * @brief Get the bit of a sample rate.
 *
 * @param rate Sample rate, in Hz.
 * @return One of the @c PBL_AUDIO_RATE_* bits, 0 for a rate without one.
 */
uint32_t pbl_audio_rate_bit(uint32_t rate);

/** @} */
