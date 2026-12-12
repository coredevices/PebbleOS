/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

/* As the sources of the test are built: the codec puts alignas where C23 does not take it */
#define alignas(x)

#include "bluetooth/handsfree/handsfree_priv.h"
#include "fake_pbl_malloc.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/handsfree.h>
#include <pbl/drivers/audio.h>

#include <host/ble_br_sco.h>
#include <pbl_test.h>
#include <sbc.h>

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
    pbl_test_assert(s_bufs > 0U);
    s_bufs--;
    free(buf);
  }
}

int pbl_audio_start(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                    const struct pbl_audio_stream *stream) {
  pbl_test_assert(audio == (dir == PBL_AUDIO_PLAYBACK ? s_speaker : s_mic));
  pbl_test_assert(!s_streaming[dir]);
  if (s_start_ret[dir] != 0) {
    return s_start_ret[dir];
  }

  pbl_test_assert(stream->buf != nullptr);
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
  pbl_test_assert_eq(sco_handle, HANDLE);
  pbl_test_assert(len <= sizeof(s_tx));
  if (s_tx_ret != 0) {
    return s_tx_ret;
  }

  memcpy(s_tx, data, len);
  s_tx_len = len;
  s_tx_count++;

  if (s_wideband) {
    struct sbc_frame desc;

    pbl_test_assert_eq(len, 60);
    pbl_test_assert_eq(data[0], 0x01);
    pbl_test_assert(s_up_len + SBC_MSBC_SAMPLES <= MAX_SAMPLES);
    pbl_test_assert_eq(
        sbc_decode(&s_sbc_up, &data[2], SBC_MSBC_SIZE, &desc, &s_up[s_up_len], 1, nullptr, 0), 0);
    for (size_t i = 0U; i < SBC_MSBC_SAMPLES; i++) {
      s_up_at[s_up_len + i] = (uint32_t)s_now;
    }
    s_up_len += SBC_MSBC_SAMPLES;
  } else {
    pbl_test_assert(s_up_len + len / 2U <= MAX_SAMPLES);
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

  pbl_test_assert_eq(s_stream[PBL_AUDIO_PLAYBACK].period_frames, frames);
  pbl_test_assert_eq(s_stream[PBL_AUDIO_CAPTURE].period_frames, frames);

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
    pbl_test_assert_eq(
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
  pbl_test_assert(until <= MAX_SAMPLES - prv_period());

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
  pbl_test_assert_eq(pbl_bt_handsfree__audio_start(wideband), 0);
  pbl_test_assert(s_streaming[PBL_AUDIO_PLAYBACK]);
  pbl_test_assert(s_streaming[PBL_AUDIO_CAPTURE]);
  pbl_test_assert_eq(s_stream[PBL_AUDIO_PLAYBACK].rate, wideband ? 16000 : 8000);
  pbl_test_assert_eq(s_stream[PBL_AUDIO_CAPTURE].rate, wideband ? 16000 : 8000);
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
  pbl_test_assert(found > 0U);

  return latency;
}

static size_t prv_playback_latency(size_t from, size_t to) {
  return prv_latency(s_played, nullptr, to, from, to);
}

static size_t prv_uplink_latency(size_t from, size_t to) {
  return prv_latency(s_up, s_up_at, s_up_len, from, to);
}

PBL_TEST_SETUP(handsfree_audio) {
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

  pbl_test_assert_eq(pbl_bt_handsfree__audio_init(&s_config), 0);
  pbl_test_assert(s_rx != nullptr);
  pbl_bt_handsfree__audio_set_aec(true);
}

PBL_TEST_TEARDOWN(handsfree_audio) {
  pbl_bt_handsfree__audio_stop();
  pbl_test_assert(!s_streaming[PBL_AUDIO_PLAYBACK]);
  pbl_test_assert(!s_streaming[PBL_AUDIO_CAPTURE]);
  pbl_test_assert_eq(s_bufs, 0);
  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
}

PBL_TEST(handsfree_audio, takes_memory_for_a_call_only) {
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  pbl_test_assert_eq(s_bufs, 0);

  prv_start(true);
  pbl_test_assert(fake_pbl_malloc_num_net_allocs() > 0);
  pbl_test_assert_eq(s_bufs, 2);
  /* Starting what runs changes nothing */
  pbl_test_assert_eq(pbl_bt_handsfree__audio_start(true), 0);
  pbl_test_assert_eq(s_bufs, 2);

  pbl_bt_handsfree__audio_stop();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  pbl_test_assert_eq(s_bufs, 0);
  pbl_bt_handsfree__audio_stop();
}

PBL_TEST(handsfree_audio, a_start_that_fails_leaves_nothing) {
  fake_malloc_set_largest_free_block(1024U);
  pbl_test_assert_eq(pbl_bt_handsfree__audio_start(false), -ENOMEM);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  fake_malloc_set_largest_free_block(~(size_t)0);

  for (int at = 0; at < 2; at++) {
    s_buf_fail_at = at;
    pbl_test_assert_eq(pbl_bt_handsfree__audio_start(false), -ENOMEM);
    pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
    pbl_test_assert_eq(s_bufs, 0);
  }
  s_buf_fail_at = -1;

  s_start_ret[PBL_AUDIO_PLAYBACK] = -EIO;
  pbl_test_assert_eq(pbl_bt_handsfree__audio_start(false), -EIO);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  pbl_test_assert_eq(s_bufs, 0);
  s_start_ret[PBL_AUDIO_PLAYBACK] = 0;

  s_start_ret[PBL_AUDIO_CAPTURE] = -EBUSY;
  pbl_test_assert_eq(pbl_bt_handsfree__audio_start(false), -EBUSY);
  pbl_test_assert(!s_streaming[PBL_AUDIO_PLAYBACK]);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  pbl_test_assert_eq(s_bufs, 0);
  s_start_ret[PBL_AUDIO_CAPTURE] = 0;

  /* Packets that come all the same go nowhere */
  s_now = 60U;
  prv_deliver(BLE_BR_SCO_STATUS_GOOD);
  pbl_test_assert_eq(s_tx_count, 0);

  prv_start(false);
}

PBL_TEST(handsfree_audio, packets_after_the_call_go_nowhere) {
  struct pbl_bt_handsfree_status status = {};

  prv_start(false);
  prv_run(8000U, LINK_GOOD);
  pbl_bt_handsfree__audio_stop();

  s_tx_count = 0U;
  prv_deliver(BLE_BR_SCO_STATUS_GOOD);
  pbl_test_assert_eq(s_tx_count, 0);

  /* The counters of the call stay; the canceller is gone */
  pbl_bt_handsfree__audio_get_status(&status);
  pbl_test_assert(status.stats.rx_packets > 100U);
  pbl_test_assert_eq(status.aec_attenuation_db, 0);
  pbl_test_assert_eq(status.aec_delay, 0);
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
  pbl_test_assert_eq(stats.rx_packets, (4U * rate - 1U) / prv_packet());
  pbl_test_assert_eq(stats.tx_packets, stats.rx_packets);
  pbl_test_assert_eq(stats.tx_dropped, 0);
  pbl_test_assert_eq(stats.rx_bad, 0);
  pbl_test_assert_eq(stats.underruns, 0);
  pbl_test_assert_eq(stats.overruns, 0);
  pbl_test_assert_eq(stats.tx_gaps, 0);
  pbl_test_assert_eq(stats.playback_drops, 0);
  pbl_test_assert_eq(stats.capture_drops, 0);
  pbl_test_assert_eq(stats.xruns, 0);
  pbl_test_assert_eq(s_tx_count, stats.tx_packets);

  /* Each way is late by what a ring is kept ahead by, 30 ms, and little more */
  pbl_test_assert(prv_playback_latency(rate, 4U * rate) >= target - prv_period());
  pbl_test_assert(prv_playback_latency(rate, 4U * rate) <= target + slack);
  pbl_test_assert(prv_uplink_latency(rate, 4U * rate) >= target - prv_period());
  pbl_test_assert(prv_uplink_latency(rate, 4U * rate) <= target + slack);
}

PBL_TEST(handsfree_audio, narrowband_plays_and_sends) {
  prv_plays_and_sends(false);
}

PBL_TEST(handsfree_audio, wideband_plays_and_sends) {
  prv_plays_and_sends(true);
}

PBL_TEST(handsfree_audio, narrowband_samples_have_the_low_byte_first) {
  for (size_t n = 0U; n < MAX_SAMPLES; n++) {
    s_down[n] = 0x1234;
    s_near[n] = 0x0102;
  }

  pbl_bt_handsfree__audio_set_aec(false);
  prv_start(false);
  prv_run(8000U, LINK_GOOD);

  pbl_test_assert_eq(s_played[7000], 0x1234);
  pbl_test_assert_eq(s_tx[0], 0x02);
  pbl_test_assert_eq(s_tx[1], 0x01);
}

PBL_TEST(handsfree_audio, silence_before_the_peer_sends_keeps_the_time) {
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
  pbl_test_assert_eq(stats.rx_packets, 400);
  pbl_test_assert_eq(stats.tx_packets, 400);
  pbl_test_assert_eq(stats.rx_bad, 0);
  pbl_test_assert_eq(stats.rx_concealed, 0);
  pbl_test_assert_eq(stats.overruns, 0);
  pbl_test_assert_eq(stats.capture_drops, 0);
}

PBL_TEST(handsfree_audio, lost_packets_are_made_up) {
  struct pbl_bt_handsfree_audio_stats stats;

  for (size_t n = 0U; n < MAX_SAMPLES; n++) {
    s_down[n] = (int16_t)(4000 * ((n / 40U) % 2U == 0U ? 1 : -1));
  }

  prv_start(true);
  prv_run(16000U, LINK_GOOD);
  prv_run(16000U + 2U * 120U, LINK_LOST);
  prv_run(32000U, LINK_GOOD);

  stats = prv_stats();
  pbl_test_assert_eq(stats.rx_bad, 2);
  pbl_test_assert_eq(stats.rx_concealed, 2);
  pbl_test_assert_eq(stats.tx_packets, stats.rx_packets);
  pbl_test_assert_eq(stats.underruns, 0);
}

PBL_TEST(handsfree_audio, a_packet_of_any_length_gets_as_much_back) {
  uint8_t data[121];

  for (size_t i = 0U; i < sizeof(data); i++) {
    data[i] = (uint8_t)i;
  }

  prv_start(false);
  s_rx(HANDLE, data, sizeof(data), BLE_BR_SCO_STATUS_GOOD, nullptr);
  pbl_test_assert_eq(s_tx_count, 1);
  pbl_test_assert_eq(s_tx_len, 121);
  pbl_test_assert_eq(s_tx[120], 0);

  s_rx(HANDLE, data, 1U, BLE_BR_SCO_STATUS_GOOD, nullptr);
  s_rx(HANDLE, data, 0U, BLE_BR_SCO_STATUS_GOOD, nullptr);
  pbl_test_assert_eq(s_tx_count, 1);
  pbl_test_assert_eq(prv_stats().rx_packets, 3);
}

PBL_TEST(handsfree_audio, counts_what_is_not_sent) {
  struct pbl_bt_handsfree_audio_stats stats;

  prv_start(false);
  prv_run(4000U, LINK_GOOD);
  stats = prv_stats();
  pbl_test_assert_eq(stats.tx_dropped, 0);

  s_tx_ret = 7;
  prv_run(4000U + 10U * 60U, LINK_GOOD);
  s_tx_ret = 0;
  prv_run(8000U, LINK_GOOD);

  pbl_test_assert_eq(prv_stats().tx_dropped, 10);
  pbl_test_assert_eq(prv_stats().tx_packets + 10U, prv_stats().rx_packets);
}

PBL_TEST(handsfree_audio, counts_missed_periods) {
  prv_start(false);
  prv_run(4000U, LINK_GOOD);
  pbl_test_assert_eq(prv_stats().xruns, 0);

  s_xrun = true;
  prv_run(4000U + 2U * 80U, LINK_GOOD);
  s_xrun = false;
  prv_run(8000U, LINK_GOOD);

  /* Both streams, twice */
  pbl_test_assert_eq(prv_stats().xruns, 4);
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
  pbl_test_assert(stats.underruns >= 1U);
  pbl_test_assert(stats.overruns >= 1U);
  pbl_test_assert(stats.capture_drops >= 1U);

  /* The speaker is no later than its ring is let to be, the microphone as it was before */
  pbl_test_assert(prv_playback_latency(3U * rate, 5U * rate) <= 2U * target + slack);
  pbl_test_assert(prv_uplink_latency(3U * rate, 5U * rate) <= target + slack);
}

PBL_TEST(handsfree_audio, a_stall_does_not_stay_narrowband) {
  /* All a controller keeps: a few packets */
  prv_stall(false, 3U);
}

PBL_TEST(handsfree_audio, a_stall_does_not_stay_wideband) {
  prv_stall(true, 7U);
}

PBL_TEST(handsfree_audio, a_burst_too_long_is_cut_back) {
  struct pbl_bt_handsfree_audio_stats stats;

  pbl_bt_handsfree__audio_set_aec(false);
  prv_clicks(s_down);
  prv_start(false);
  prv_run(16000U, LINK_GOOD);
  pbl_test_assert_eq(prv_stats().playback_drops, 0);

  /* More than the speaker should be late by: back to what the ring is kept ahead by */
  prv_burst(6U);
  prv_run(24000U, LINK_GOOD);
  stats = prv_stats();
  pbl_test_assert(stats.playback_drops >= 1U);
  pbl_test_assert(prv_playback_latency(18000U, 24000U) <= 240U + 80U + 2U * 60U);

  /* More than the ring holds */
  prv_burst(20U);
  prv_run(32000U, LINK_GOOD);
  pbl_test_assert(prv_stats().playback_drops > stats.playback_drops);
  pbl_test_assert(prv_playback_latency(26000U, 32000U) <= 240U + 80U + 2U * 60U);
}

PBL_TEST(handsfree_audio, the_speaker_fills_again_after_running_dry) {
  prv_clicks(s_down);
  prv_start(false);
  prv_run(8000U, LINK_GOOD);
  pbl_test_assert_eq(prv_stats().underruns, 0);

  /* 100 ms with no packets, and none kept by the controller */
  prv_run(8800U, LINK_STALLED);
  prv_run(16000U, LINK_GOOD);

  /* Dry once, not at every period from then on, and as far ahead as at first */
  pbl_test_assert_eq(prv_stats().underruns, 1);
  pbl_test_assert(prv_playback_latency(10000U, 16000U) >= 240U - 80U);
  pbl_test_assert(prv_playback_latency(10000U, 16000U) <= 240U + 80U + 2U * 60U);
}

static struct pbl_bt_handsfree_status prv_status(void) {
  struct pbl_bt_handsfree_status status = {};

  pbl_bt_handsfree__audio_get_status(&status);

  return status;
}

PBL_TEST(handsfree_audio, the_echo_stays_where_it_is_after_a_stall) {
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
  pbl_test_assert_eq(delay, ECHO_DELAY);
  pbl_test_assert(prv_status().aec_attenuation_db > 20);

  /* Stalls of every length, each with what a controller keeps */
  for (unsigned int i = 0U; i < 8U; i++) {
    const size_t at = (3U + i) * 8000U;

    prv_run(at + 800U + i * 130U, LINK_STALLED);
    prv_burst(3U);
    prv_run(at + 8000U, LINK_GOOD);
    /* The echo is where it was, and is still taken out */
    pbl_test_assert_eq(prv_status().aec_delay, delay);
    pbl_test_assert(prv_status().aec_attenuation_db > 20);
  }
  pbl_test_assert(prv_stats().overruns >= 8U);
  pbl_test_assert(prv_stats().capture_drops >= 8U);
}
