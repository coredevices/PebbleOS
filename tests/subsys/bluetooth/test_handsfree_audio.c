/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

/* As the sources of the test are built: the codec puts alignas where C23 does not take it */
#define alignas(x)

#include "bluetooth/handsfree/handsfree_priv.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/handsfree.h>
#include <pbl/drivers/audio.h>

#include <clar.h>
#include <host/ble_br_sco.h>
#include <sbc.h>

// The fake needs clar.h first
// clang-format off
#include "fake_pbl_malloc.h"
// clang-format on

/*
 * A call, in time counted in samples: the host hands a packet over every 7.5 ms, and the
 * speaker and the microphone are done with a period every 10 ms.
 */

#define HANDLE      0x0042U
#define MAX_SAMPLES (12U * 16000U)
/* A click every so many samples, this long and this loud, tells how late it comes out */
#define CLICK_EVERY 2000U
#define CLICK_LEN   40U
#define CLICK_LEVEL 8000
/* The speaker is heard in the microphone this many samples later, at this share of its level */
#define ECHO_DELAY 16U
#define ECHO_GAIN  0.5

static const struct pbl_audio *const s_speaker = (const struct pbl_audio *)0x10;
static const struct pbl_audio *const s_mic = (const struct pbl_audio *)0x20;

static const struct pbl_bt_handsfree_config s_config = {
  .mic = s_mic,
  .speaker = s_speaker,
  .aec_delay_ms = 0U,
  .aec_span_ms = 16U,
};

/* The streams */
static struct pbl_audio_stream s_stream[2];
static bool s_streaming[2];
static int s_start_ret[2];
static unsigned int s_bufs;
static int s_buf_fail_at;
static bool s_xrun;

/* The host */
static ble_br_sco_rx_fn *s_rx;
static int s_tx_ret;
static uint8_t s_tx[BLE_BR_SCO_MAX_DATA_LEN];
static uint16_t s_tx_len;
static unsigned int s_tx_count;

/* The call: what the peer says, what the speaker plays, what the microphone captures */
static bool s_wideband;
static size_t s_now;
static int16_t s_down[MAX_SAMPLES];
static int16_t s_played[MAX_SAMPLES];
static int16_t s_near[MAX_SAMPLES];
static int16_t s_up[MAX_SAMPLES];
static size_t s_up_len;
/* When each sample sent to the peer was sent */
static uint32_t s_up_at[MAX_SAMPLES];
static bool s_echo;
/* The microphone starts a little after the speaker */
static size_t s_mic_from;
static sbc_t s_sbc_down;
static sbc_t s_sbc_up;
static uint8_t s_count;
static uint32_t s_seed;

int pbl_audio_get_caps(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                       struct pbl_audio_caps *caps) {
  *caps = (struct pbl_audio_caps){
    .rates = pbl_audio_rate_bit(8000U) | pbl_audio_rate_bit(16000U),
    .gain_max_mdb = 6000,
  };

  return 0;
}

uint32_t pbl_audio_rate_bit(uint32_t rate) {
  return 1U << (rate / 8000U);
}

int pbl_audio_set_gain(const struct pbl_audio *audio, enum pbl_audio_dir dir, int32_t gain_mdb) {
  return 0;
}

int pbl_audio_set_mute(const struct pbl_audio *audio, enum pbl_audio_dir dir, bool mute) {
  return 0;
}

size_t pbl_audio_ring_bytes(const struct pbl_audio_stream *stream) {
  return stream->periods * stream->period_frames * stream->channels * sizeof(int16_t);
}

void *pbl_audio_buf_alloc(size_t size) {
  if (s_buf_fail_at >= 0 && s_buf_fail_at-- == 0) {
    return nullptr;
  }

  s_bufs++;

  return calloc(1U, size);
}

void pbl_audio_buf_free(void *buf) {
  if (buf != nullptr) {
    cl_assert(s_bufs > 0U);
    s_bufs--;
    free(buf);
  }
}

int pbl_audio_start(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                    const struct pbl_audio_stream *stream) {
  cl_assert(audio == (dir == PBL_AUDIO_PLAYBACK ? s_speaker : s_mic));
  cl_assert(!s_streaming[dir]);
  if (s_start_ret[dir] != 0) {
    return s_start_ret[dir];
  }

  cl_assert(stream->buf != nullptr);
  s_stream[dir] = *stream;
  s_streaming[dir] = true;

  return 0;
}

int pbl_audio_stop(const struct pbl_audio *audio, enum pbl_audio_dir dir) {
  s_streaming[dir] = false;

  return 0;
}

int pbl_audio_period_ready(const struct pbl_audio *audio, enum pbl_audio_dir dir, void *period) {
  return 0;
}

void ble_br_sco_set_rx_cb(ble_br_sco_rx_fn *cb, void *cb_arg) {
  s_rx = cb;
}

static int16_t prv_get_le16(const uint8_t *data) {
  return (int16_t)(uint16_t)(data[0] | (data[1] << 8));
}

int ble_br_sco_tx(uint16_t sco_handle, const uint8_t *data, uint16_t len) {
  cl_assert_equal_i(sco_handle, HANDLE);
  cl_assert(len <= sizeof(s_tx));
  if (s_tx_ret != 0) {
    return s_tx_ret;
  }

  memcpy(s_tx, data, len);
  s_tx_len = len;
  s_tx_count++;

  if (s_wideband) {
    struct sbc_frame desc;

    cl_assert_equal_i(len, 60);
    cl_assert_equal_i(data[0], 0x01);
    cl_assert(s_up_len + SBC_MSBC_SAMPLES <= MAX_SAMPLES);
    cl_assert_equal_i(
        sbc_decode(&s_sbc_up, &data[2], SBC_MSBC_SIZE, &desc, &s_up[s_up_len], 1, nullptr, 0), 0);
    for (size_t i = 0U; i < SBC_MSBC_SAMPLES; i++) {
      s_up_at[s_up_len + i] = (uint32_t)s_now;
    }
    s_up_len += SBC_MSBC_SAMPLES;
  } else {
    cl_assert(s_up_len + len / 2U <= MAX_SAMPLES);
    for (size_t i = 0U; i < len / 2U; i++) {
      s_up[s_up_len] = prv_get_le16(&data[2U * i]);
      s_up_at[s_up_len++] = (uint32_t)s_now;
    }
  }

  return 0;
}

static size_t prv_scale(void) {
  return s_wideband ? 2U : 1U;
}

static size_t prv_period(void) {
  return 80U * prv_scale();
}

/* A packet holds as much time at either rate */
static size_t prv_packet(void) {
  return 60U * prv_scale();
}

static int16_t prv_noise(void) {
  s_seed = s_seed * 1664525U + 1013904223U;

  return (int16_t)((int32_t)((s_seed >> 8) % 16001U) - 8000);
}

static void prv_periods(void) {
  const size_t frames = prv_period();
  const struct pbl_audio_pos pos = {.frame = s_now, .xrun = s_xrun};
  int16_t *period = s_stream[PBL_AUDIO_PLAYBACK].buf;

  cl_assert_equal_i(s_stream[PBL_AUDIO_PLAYBACK].period_frames, frames);
  cl_assert_equal_i(s_stream[PBL_AUDIO_CAPTURE].period_frames, frames);

  /* What the speaker is given now is what it plays next */
  s_stream[PBL_AUDIO_PLAYBACK].period_done(s_speaker, PBL_AUDIO_PLAYBACK, period, &pos,
                                           s_stream[PBL_AUDIO_PLAYBACK].arg);
  memcpy(&s_played[s_now], period, frames * sizeof(int16_t));

  if (s_now < s_mic_from) {
    return;
  }

  /* What the microphone captured until now */
  period = s_stream[PBL_AUDIO_CAPTURE].buf;
  for (size_t i = 0U; i < frames; i++) {
    const size_t at = s_now - frames + i;
    int32_t sample = s_near[at];

    if (s_echo && at >= ECHO_DELAY) {
      sample += (int32_t)(ECHO_GAIN * s_played[at - ECHO_DELAY]);
    }
    period[i] = (int16_t)sample;
  }
  s_stream[PBL_AUDIO_CAPTURE].period_done(s_mic, PBL_AUDIO_CAPTURE, period, &pos,
                                          s_stream[PBL_AUDIO_CAPTURE].arg);
}

/* The packet with what the peer said until now, as it is on its way to the host */
static void prv_deliver(uint8_t status) {
  const size_t count = prv_packet();
  const int16_t *samples = &s_down[s_now - count];
  uint8_t data[BLE_BR_SCO_MAX_DATA_LEN];
  uint16_t len;

  if (s_wideband) {
    static const uint8_t counts[] = {0x08U, 0x38U, 0xc8U, 0xf8U};
    const struct sbc_frame desc = {.msbc = true};

    memset(data, 0, 60U);
    data[0] = 0x01U;
    data[1] = counts[s_count++ % 4U];
    cl_assert_equal_i(
        sbc_encode(&s_sbc_down, samples, 1, nullptr, 0, &desc, &data[2], SBC_MSBC_SIZE), 0);
    len = 60U;
  } else {
    for (size_t i = 0U; i < count; i++) {
      data[2U * i] = (uint8_t)samples[i];
      data[2U * i + 1U] = (uint8_t)((uint16_t)samples[i] >> 8);
    }
    len = (uint16_t)(2U * count);
  }

  s_rx(HANDLE, data, len, status, nullptr);
}

enum link {
  /* Packets come as they should */
  LINK_GOOD,
  /* The host does not get to them */
  LINK_STALLED,
  /* They come with nothing in them */
  LINK_LOST,
};

/* Lets time go by */
static void prv_run(size_t until, enum link link) {
  cl_assert(until <= MAX_SAMPLES - prv_period());

  for (; s_now < until; s_now++) {
    if (s_now == 0U) {
      continue;
    }
    if (s_now % prv_period() == 0U) {
      prv_periods();
    }
    if (s_now % prv_packet() == 0U && link != LINK_STALLED) {
      prv_deliver(link == LINK_GOOD ? BLE_BR_SCO_STATUS_GOOD : BLE_BR_SCO_STATUS_NONE);
    }
  }
}

/* The packets the controller kept while the host did not get to them, all at once */
static void prv_burst(unsigned int packets) {
  for (unsigned int i = 0U; i < packets; i++) {
    prv_deliver(BLE_BR_SCO_STATUS_GOOD);
  }
}

static struct pbl_bt_handsfree_audio_stats prv_stats(void) {
  struct pbl_bt_handsfree_status status = {};

  pbl_bt_handsfree__audio_get_status(&status);

  return status.stats;
}

static void prv_start(bool wideband) {
  s_wideband = wideband;
  cl_assert_equal_i(pbl_bt_handsfree__audio_start(wideband), 0);
  cl_assert(s_streaming[PBL_AUDIO_PLAYBACK]);
  cl_assert(s_streaming[PBL_AUDIO_CAPTURE]);
  cl_assert_equal_i(s_stream[PBL_AUDIO_PLAYBACK].rate, wideband ? 16000 : 8000);
  cl_assert_equal_i(s_stream[PBL_AUDIO_CAPTURE].rate, wideband ? 16000 : 8000);
}

static void prv_clicks(int16_t *samples) {
  for (size_t n = 0U; n < MAX_SAMPLES; n++) {
    samples[n] = (n % CLICK_EVERY < CLICK_LEN) ? CLICK_LEVEL : 0;
  }
}

/*
 * How late the clicks made over a while come out, in samples, at most. Samples come out at the
 * time their index is, or at the times given.
 */
static size_t prv_latency(const int16_t *out, const uint32_t *out_at, size_t len, size_t from,
                          size_t to) {
  size_t latency = 0U;
  unsigned int found = 0U;

  for (size_t click = from - from % CLICK_EVERY + CLICK_EVERY; click < to; click += CLICK_EVERY) {
    for (size_t n = 0U; n < len; n++) {
      const size_t at = out_at != nullptr ? out_at[n] : n;

      if (at < click || abs(out[n]) < CLICK_LEVEL / 4) {
        continue;
      }
      if (at < click + CLICK_EVERY) {
        latency = at - click > latency ? at - click : latency;
        found++;
      }
      break;
    }
  }
  cl_assert(found > 0U);

  return latency;
}

static size_t prv_playback_latency(size_t from, size_t to) {
  return prv_latency(s_played, nullptr, to, from, to);
}

static size_t prv_uplink_latency(size_t from, size_t to) {
  return prv_latency(s_up, s_up_at, s_up_len, from, to);
}

void test_handsfree_audio__initialize(void) {
  memset(s_stream, 0, sizeof(s_stream));
  memset(s_streaming, 0, sizeof(s_streaming));
  memset(s_start_ret, 0, sizeof(s_start_ret));
  memset(s_down, 0, sizeof(s_down));
  memset(s_played, 0, sizeof(s_played));
  memset(s_near, 0, sizeof(s_near));
  memset(s_up, 0, sizeof(s_up));
  s_buf_fail_at = -1;
  s_xrun = false;
  s_wideband = false;
  s_tx_ret = 0;
  s_tx_len = 0U;
  s_tx_count = 0U;
  s_now = 0U;
  s_up_len = 0U;
  s_echo = false;
  s_mic_from = 0U;
  s_count = 0U;
  s_seed = 1U;
  sbc_reset(&s_sbc_down);
  sbc_reset(&s_sbc_up);

  cl_assert_equal_i(pbl_bt_handsfree__audio_init(&s_config), 0);
  cl_assert(s_rx != nullptr);
  pbl_bt_handsfree__audio_set_aec(true);
}

void test_handsfree_audio__cleanup(void) {
  pbl_bt_handsfree__audio_stop();
  cl_assert(!s_streaming[PBL_AUDIO_PLAYBACK]);
  cl_assert(!s_streaming[PBL_AUDIO_CAPTURE]);
  cl_assert_equal_i(s_bufs, 0);
  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
}

void test_handsfree_audio__takes_memory_for_a_call_only(void) {
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), 0);
  cl_assert_equal_i(s_bufs, 0);

  prv_start(true);
  cl_assert(fake_pbl_malloc_num_net_allocs() > 0);
  cl_assert_equal_i(s_bufs, 2);
  /* Starting what runs changes nothing */
  cl_assert_equal_i(pbl_bt_handsfree__audio_start(true), 0);
  cl_assert_equal_i(s_bufs, 2);

  pbl_bt_handsfree__audio_stop();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), 0);
  cl_assert_equal_i(s_bufs, 0);
  pbl_bt_handsfree__audio_stop();
}

void test_handsfree_audio__a_start_that_fails_leaves_nothing(void) {
  fake_malloc_set_largest_free_block(1024U);
  cl_assert_equal_i(pbl_bt_handsfree__audio_start(false), -ENOMEM);
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), 0);
  fake_malloc_set_largest_free_block(~(size_t)0);

  for (int at = 0; at < 2; at++) {
    s_buf_fail_at = at;
    cl_assert_equal_i(pbl_bt_handsfree__audio_start(false), -ENOMEM);
    cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), 0);
    cl_assert_equal_i(s_bufs, 0);
  }
  s_buf_fail_at = -1;

  s_start_ret[PBL_AUDIO_PLAYBACK] = -EIO;
  cl_assert_equal_i(pbl_bt_handsfree__audio_start(false), -EIO);
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), 0);
  cl_assert_equal_i(s_bufs, 0);
  s_start_ret[PBL_AUDIO_PLAYBACK] = 0;

  s_start_ret[PBL_AUDIO_CAPTURE] = -EBUSY;
  cl_assert_equal_i(pbl_bt_handsfree__audio_start(false), -EBUSY);
  cl_assert(!s_streaming[PBL_AUDIO_PLAYBACK]);
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), 0);
  cl_assert_equal_i(s_bufs, 0);
  s_start_ret[PBL_AUDIO_CAPTURE] = 0;

  /* Packets that come all the same go nowhere */
  s_now = 60U;
  prv_deliver(BLE_BR_SCO_STATUS_GOOD);
  cl_assert_equal_i(s_tx_count, 0);

  prv_start(false);
}

void test_handsfree_audio__packets_after_the_call_go_nowhere(void) {
  struct pbl_bt_handsfree_status status = {};

  prv_start(false);
  prv_run(8000U, LINK_GOOD);
  pbl_bt_handsfree__audio_stop();

  s_tx_count = 0U;
  prv_deliver(BLE_BR_SCO_STATUS_GOOD);
  cl_assert_equal_i(s_tx_count, 0);

  /* The counters of the call stay; the canceller is gone */
  pbl_bt_handsfree__audio_get_status(&status);
  cl_assert(status.stats.rx_packets > 100U);
  cl_assert_equal_i(status.aec_attenuation_db, 0);
  cl_assert_equal_i(status.aec_delay, 0);
}

static void prv_plays_and_sends(bool wideband) {
  struct pbl_bt_handsfree_audio_stats stats;
  const size_t rate = wideband ? 16000U : 8000U;
  size_t target, slack;

  s_wideband = wideband;
  target = 240U * prv_scale();
  slack = prv_period() + 2U * prv_packet();

  pbl_bt_handsfree__audio_set_aec(false);
  prv_clicks(s_down);
  prv_clicks(s_near);
  prv_start(wideband);
  prv_run(4U * rate, LINK_GOOD);

  stats = prv_stats();
  cl_assert_equal_i(stats.rx_packets, (4U * rate - 1U) / prv_packet());
  cl_assert_equal_i(stats.tx_packets, stats.rx_packets);
  cl_assert_equal_i(stats.tx_dropped, 0);
  cl_assert_equal_i(stats.rx_bad, 0);
  cl_assert_equal_i(stats.underruns, 0);
  cl_assert_equal_i(stats.overruns, 0);
  cl_assert_equal_i(stats.tx_gaps, 0);
  cl_assert_equal_i(stats.playback_drops, 0);
  cl_assert_equal_i(stats.capture_drops, 0);
  cl_assert_equal_i(stats.xruns, 0);
  cl_assert_equal_i(s_tx_count, stats.tx_packets);

  /* Each way is late by what a ring is kept ahead by, 30 ms, and little more */
  cl_assert(prv_playback_latency(rate, 4U * rate) >= target - prv_period());
  cl_assert(prv_playback_latency(rate, 4U * rate) <= target + slack);
  cl_assert(prv_uplink_latency(rate, 4U * rate) >= target - prv_period());
  cl_assert(prv_uplink_latency(rate, 4U * rate) <= target + slack);
}

void test_handsfree_audio__narrowband_plays_and_sends(void) {
  prv_plays_and_sends(false);
}

void test_handsfree_audio__wideband_plays_and_sends(void) {
  prv_plays_and_sends(true);
}

void test_handsfree_audio__narrowband_samples_have_the_low_byte_first(void) {
  for (size_t n = 0U; n < MAX_SAMPLES; n++) {
    s_down[n] = 0x1234;
    s_near[n] = 0x0102;
  }

  pbl_bt_handsfree__audio_set_aec(false);
  prv_start(false);
  prv_run(8000U, LINK_GOOD);

  cl_assert_equal_i(s_played[7000], 0x1234);
  cl_assert_equal_i(s_tx[0], 0x02);
  cl_assert_equal_i(s_tx[1], 0x01);
}

void test_handsfree_audio__silence_before_the_peer_sends_keeps_the_time(void) {
  struct pbl_bt_handsfree_audio_stats stats;
  uint8_t zeros[60] = {0};

  prv_clicks(s_near);
  prv_start(true);

  /* Zeros that came well, then nothing at all: neither is a loss, and the microphone is sent */
  for (unsigned int i = 0U; i < 400U; i++) {
    s_now += 120U;
    if (s_now % 160U < 120U) {
      prv_periods();
    }
    s_rx(HANDLE, zeros, sizeof(zeros), i < 200U ? BLE_BR_SCO_STATUS_GOOD : BLE_BR_SCO_STATUS_NONE,
         nullptr);
  }

  stats = prv_stats();
  cl_assert_equal_i(stats.rx_packets, 400);
  cl_assert_equal_i(stats.tx_packets, 400);
  cl_assert_equal_i(stats.rx_bad, 0);
  cl_assert_equal_i(stats.rx_concealed, 0);
  cl_assert_equal_i(stats.overruns, 0);
  cl_assert_equal_i(stats.capture_drops, 0);
}

void test_handsfree_audio__lost_packets_are_made_up(void) {
  struct pbl_bt_handsfree_audio_stats stats;

  for (size_t n = 0U; n < MAX_SAMPLES; n++) {
    s_down[n] = (int16_t)(4000 * ((n / 40U) % 2U == 0U ? 1 : -1));
  }

  prv_start(true);
  prv_run(16000U, LINK_GOOD);
  prv_run(16000U + 2U * 120U, LINK_LOST);
  prv_run(32000U, LINK_GOOD);

  stats = prv_stats();
  cl_assert_equal_i(stats.rx_bad, 2);
  cl_assert_equal_i(stats.rx_concealed, 2);
  cl_assert_equal_i(stats.tx_packets, stats.rx_packets);
  cl_assert_equal_i(stats.underruns, 0);
}

void test_handsfree_audio__a_packet_of_any_length_gets_as_much_back(void) {
  uint8_t data[121];

  for (size_t i = 0U; i < sizeof(data); i++) {
    data[i] = (uint8_t)i;
  }

  prv_start(false);
  s_rx(HANDLE, data, sizeof(data), BLE_BR_SCO_STATUS_GOOD, nullptr);
  cl_assert_equal_i(s_tx_count, 1);
  cl_assert_equal_i(s_tx_len, 121);
  cl_assert_equal_i(s_tx[120], 0);

  s_rx(HANDLE, data, 1U, BLE_BR_SCO_STATUS_GOOD, nullptr);
  s_rx(HANDLE, data, 0U, BLE_BR_SCO_STATUS_GOOD, nullptr);
  cl_assert_equal_i(s_tx_count, 1);
  cl_assert_equal_i(prv_stats().rx_packets, 3);
}

void test_handsfree_audio__counts_what_is_not_sent(void) {
  struct pbl_bt_handsfree_audio_stats stats;

  prv_start(false);
  prv_run(4000U, LINK_GOOD);
  stats = prv_stats();
  cl_assert_equal_i(stats.tx_dropped, 0);

  s_tx_ret = 7;
  prv_run(4000U + 10U * 60U, LINK_GOOD);
  s_tx_ret = 0;
  prv_run(8000U, LINK_GOOD);

  cl_assert_equal_i(prv_stats().tx_dropped, 10);
  cl_assert_equal_i(prv_stats().tx_packets + 10U, prv_stats().rx_packets);
}

void test_handsfree_audio__counts_missed_periods(void) {
  prv_start(false);
  prv_run(4000U, LINK_GOOD);
  cl_assert_equal_i(prv_stats().xruns, 0);

  s_xrun = true;
  prv_run(4000U + 2U * 80U, LINK_GOOD);
  s_xrun = false;
  prv_run(8000U, LINK_GOOD);

  /* Both streams, twice */
  cl_assert_equal_i(prv_stats().xruns, 4);
}

static void prv_stall(bool wideband, unsigned int burst) {
  struct pbl_bt_handsfree_audio_stats stats;
  const size_t rate = wideband ? 16000U : 8000U;
  size_t target, slack;

  s_wideband = wideband;
  target = 240U * prv_scale();
  slack = prv_period() + 2U * prv_packet();

  pbl_bt_handsfree__audio_set_aec(false);
  prv_clicks(s_down);
  prv_clicks(s_near);
  prv_start(wideband);
  prv_run(2U * rate, LINK_GOOD);

  /* The host is held back for 300 ms, then gets what the controller kept */
  prv_run(2U * rate + 3U * rate / 10U, LINK_STALLED);
  prv_burst(burst);
  prv_run(5U * rate, LINK_GOOD);

  stats = prv_stats();
  cl_assert(stats.underruns >= 1U);
  cl_assert(stats.overruns >= 1U);
  cl_assert(stats.capture_drops >= 1U);

  /* The speaker is no later than its ring is let to be, the microphone as it was before */
  cl_assert(prv_playback_latency(3U * rate, 5U * rate) <= 2U * target + slack);
  cl_assert(prv_uplink_latency(3U * rate, 5U * rate) <= target + slack);
}

void test_handsfree_audio__a_stall_does_not_stay_narrowband(void) {
  /* All a controller keeps: a few packets */
  prv_stall(false, 3U);
}

void test_handsfree_audio__a_stall_does_not_stay_wideband(void) {
  prv_stall(true, 7U);
}

void test_handsfree_audio__a_burst_too_long_is_cut_back(void) {
  struct pbl_bt_handsfree_audio_stats stats;

  pbl_bt_handsfree__audio_set_aec(false);
  prv_clicks(s_down);
  prv_start(false);
  prv_run(16000U, LINK_GOOD);
  cl_assert_equal_i(prv_stats().playback_drops, 0);

  /* More than the speaker should be late by: back to what the ring is kept ahead by */
  prv_burst(6U);
  prv_run(24000U, LINK_GOOD);
  stats = prv_stats();
  cl_assert(stats.playback_drops >= 1U);
  cl_assert(prv_playback_latency(18000U, 24000U) <= 240U + 80U + 2U * 60U);

  /* More than the ring holds */
  prv_burst(20U);
  prv_run(32000U, LINK_GOOD);
  cl_assert(prv_stats().playback_drops > stats.playback_drops);
  cl_assert(prv_playback_latency(26000U, 32000U) <= 240U + 80U + 2U * 60U);
}

void test_handsfree_audio__the_speaker_fills_again_after_running_dry(void) {
  prv_clicks(s_down);
  prv_start(false);
  prv_run(8000U, LINK_GOOD);
  cl_assert_equal_i(prv_stats().underruns, 0);

  /* 100 ms with no packets, and none kept by the controller */
  prv_run(8800U, LINK_STALLED);
  prv_run(16000U, LINK_GOOD);

  /* Dry once, not at every period from then on, and as far ahead as at first */
  cl_assert_equal_i(prv_stats().underruns, 1);
  cl_assert(prv_playback_latency(10000U, 16000U) >= 240U - 80U);
  cl_assert(prv_playback_latency(10000U, 16000U) <= 240U + 80U + 2U * 60U);
}

static struct pbl_bt_handsfree_status prv_status(void) {
  struct pbl_bt_handsfree_status status = {};

  pbl_bt_handsfree__audio_get_status(&status);

  return status;
}

void test_handsfree_audio__the_echo_stays_where_it_is_after_a_stall(void) {
  unsigned int delay;

  /* The peer is noise, heard in the microphone a little later */
  for (size_t n = 0U; n < MAX_SAMPLES; n++) {
    s_down[n] = prv_noise();
  }
  s_echo = true;
  s_mic_from = 2U * 80U;

  prv_start(false);
  prv_run(3U * 8000U, LINK_GOOD);
  delay = prv_status().aec_delay;
  cl_assert_equal_i(delay, ECHO_DELAY);
  cl_assert(prv_status().aec_attenuation_db > 20);

  /* Stalls of every length, each with what a controller keeps */
  for (unsigned int i = 0U; i < 8U; i++) {
    const size_t at = (3U + i) * 8000U;

    prv_run(at + 800U + i * 130U, LINK_STALLED);
    prv_burst(3U);
    prv_run(at + 8000U, LINK_GOOD);
    /* The echo is where it was, and is still taken out */
    cl_assert_equal_i(prv_status().aec_delay, delay);
    cl_assert(prv_status().aec_attenuation_db > 20);
  }
  cl_assert(prv_stats().overruns >= 8U);
  cl_assert(prv_stats().capture_drops >= 8U);
}
