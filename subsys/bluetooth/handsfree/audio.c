/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "handsfree_priv.h"
#include "msbc_priv.h"

#include <errno.h>
#include <stdatomic.h>
#include <string.h>

#include <pbl/drivers/audio.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/ringbuf.h>
#include <pbl/util/size.h>

#include <host/ble_br_hfp_hf.h>
#include <host/ble_br_sco.h>
#include <sbc.h>

#ifdef CONFIG_BT_HANDSFREE_AEC
#include <pbl/aec/aec.h>
#endif
#ifdef CONFIG_BT_HANDSFREE_PLC
#include <pbl/plc/plc.h>
#endif

PBL_LOG_MODULE_DECLARE(bt_handsfree, CONFIG_BT_HANDSFREE_LOG_LEVEL);

/* Call audio: 16-bit samples, at 8 kHz for narrowband speech and at twice that for wideband */
#define RATE      8000U
#define RATE_WIDE (2U * RATE)
/* In frames at the narrowband rate; wideband speech takes twice as many */
#define PERIOD_FRAMES 80U
#define PERIODS       2U
/* What a ring is kept ahead by, to absorb the jitter of the packets */
#define TARGET_FRAMES 240U
/* A ring that gets over this is late, and is cut back to the target */
#define HIGH_FRAMES (2U * TARGET_FRAMES)
/* Room of a ring, for wideband speech */
#define FIFO_FRAMES 1024U
#define FIFO_BYTES  (FIFO_FRAMES * sizeof(int16_t))
/* Most samples a packet holds */
#define SAMPLES_MAX (BLE_BR_SCO_MAX_DATA_LEN / sizeof(int16_t))
/* Samples the concealment goes on for after a loss, while the wideband decoder recovers */
#define MSBC_PLC_RISE 36U

static_assert(FIFO_FRAMES >= 2U * HIGH_FRAMES, "A ring has to hold its high-water mark");
static_assert(SAMPLES_MAX >= SBC_MSBC_SAMPLES, "A frame has to fit");
static_assert(BLE_BR_SCO_MAX_DATA_LEN >= PBL_BT_HANDSFREE_MSBC_FRAME_LEN, "A frame has to fit");

/* What the audio of a call takes, for as long as it lasts */
struct call {
  bool wideband;
  uint16_t sco_handle;
  /* In frames at the rate of the call */
  size_t period_frames;
  size_t target;
  size_t high;
  /* Samples between the HCI thread and the period callback of a stream */
  struct pbl_ringbuf playback;
  struct pbl_ringbuf capture;
  uint8_t playback_data[FIFO_BYTES];
  uint8_t capture_data[FIFO_BYTES];
  /* Rings of the streams */
  void *playback_buf;
  void *capture_buf;
  /* Whether a ring got to its target since it last ran dry */
  bool playback_primed;
  bool capture_primed;
  /* The peer sent something since the audio connected */
  bool rx_started;
  sbc_t sbc_rx;
  sbc_t sbc_tx;
  struct pbl_bt_handsfree_msbc msbc;
  int16_t samples[SAMPLES_MAX];
  int16_t scratch[SAMPLES_MAX];
  uint8_t tx[BLE_BR_SCO_MAX_DATA_LEN];
#ifdef CONFIG_BT_HANDSFREE_AEC
  /* What the speaker plays, period by period as the microphone captures: the echo to take out */
  struct pbl_ringbuf reference;
  uint8_t reference_data[FIFO_BYTES];
  struct pbl_aec aec;
  /* Samples that found no room, and how many of them were made up for */
  atomic_uint capture_lost;
  atomic_uint reference_lost;
  unsigned int capture_lost_seen;
  unsigned int reference_lost_seen;
  /* Samples the reference has to drop to be in step with the microphone, or the reverse */
  int32_t owed;
#endif
#ifdef CONFIG_BT_HANDSFREE_PLC
  /* Makes up for what is lost on the way from the peer */
  struct pbl_plc plc;
#endif
};

static const struct pbl_bt_handsfree_config *s_config;

/* Held by the HCI thread while it works on a packet, and to take the call away from it */
static PBL_MUTEX_DEFINE(s_lock);
static struct call *s_call;
/* Set once all is ready for the packets of a call, which come on the HCI thread before that */
static atomic_bool s_audio_running;
static bool s_wideband;
static int32_t s_speaker_gain_max_mdb;
/* The gains of the profile the two devices are at during a call */
static uint8_t s_volume = BLE_BR_HFP_HF_VOLUME_MAX;
static uint8_t s_mic_gain = BLE_BR_HFP_HF_VOLUME_MAX;
#ifdef CONFIG_BT_HANDSFREE_AEC
static atomic_bool s_aec_enabled = true;
#endif

static atomic_uint s_rx_packets;
static atomic_uint s_rx_bad;
#ifdef CONFIG_BT_HANDSFREE_PLC
static atomic_uint s_rx_concealed;
#endif
static atomic_uint s_tx_packets;
static atomic_uint s_tx_dropped;
static atomic_uint s_underruns;
static atomic_uint s_overruns;
static atomic_uint s_tx_gaps;
static atomic_uint s_playback_drops;
static atomic_uint s_capture_drops;
static atomic_uint s_xruns;

static uint32_t prv_rate(const struct call *call) {
  return call->wideband ? RATE_WIDE : RATE;
}

static size_t prv_len(const struct pbl_ringbuf *rb) {
  return pbl_ringbuf_len(rb) / sizeof(int16_t);
}

static size_t prv_put(struct pbl_ringbuf *rb, const int16_t *samples, size_t count) {
  return pbl_ringbuf_put(rb, samples, count * sizeof(*samples)) / sizeof(*samples);
}

static size_t prv_get(struct pbl_ringbuf *rb, int16_t *samples, size_t count) {
  return pbl_ringbuf_get(rb, samples, count * sizeof(*samples)) / sizeof(*samples);
}

/* Run in an interrupt, each time the hardware is done with a period. */
static void prv_playback_done(const struct pbl_audio *audio, enum pbl_audio_dir dir, void *period,
                              const struct pbl_audio_pos *pos, void *arg) {
  struct call *call = arg;
  int16_t *samples = period;
  const size_t frames = call->period_frames;
  size_t len = prv_len(&call->playback);
  size_t got = 0U;

  if (pos->xrun) {
    atomic_fetch_add(&s_xruns, 1U);
  }

  if (len > call->high) {
    while (len > call->target) {
      const size_t dropped = prv_get(&call->playback, samples, PBL_MIN(len - call->target, frames));

      if (dropped == 0U) {
        break;
      }
      len -= dropped;
    }
    atomic_fetch_add(&s_playback_drops, 1U);
  }

  if (!call->playback_primed && len >= call->target) {
    call->playback_primed = true;
  }
  if (call->playback_primed) {
    got = prv_get(&call->playback, samples, frames);
    if (got < frames) {
      call->playback_primed = false;
      atomic_fetch_add(&s_underruns, 1U);
    }
  }
  memset(&samples[got], 0, (frames - got) * sizeof(*samples));

#ifdef CONFIG_BT_HANDSFREE_AEC
  got = prv_put(&call->reference, samples, frames);
  if (got < frames) {
    atomic_fetch_add(&call->reference_lost, (unsigned int)(frames - got));
  }
#endif

  (void)pbl_audio_period_ready(audio, dir, period);
}

static void prv_capture_done(const struct pbl_audio *audio, enum pbl_audio_dir dir, void *period,
                             const struct pbl_audio_pos *pos, void *arg) {
  struct call *call = arg;
  const size_t frames = call->period_frames;
  const size_t put = prv_put(&call->capture, period, frames);

  if (pos->xrun) {
    atomic_fetch_add(&s_xruns, 1U);
  }

  if (put < frames) {
    atomic_fetch_add(&s_overruns, 1U);
#ifdef CONFIG_BT_HANDSFREE_AEC
    atomic_fetch_add(&call->capture_lost, (unsigned int)(frames - put));
#endif
  }

  (void)pbl_audio_period_ready(audio, dir, period);
}

/* Both rates are needed: the peer picks the one of each call */
#define RATES (pbl_audio_rate_bit(RATE) | pbl_audio_rate_bit(RATE_WIDE))

static size_t prv_drop(struct call *call, struct pbl_ringbuf *rb, size_t count) {
  size_t dropped = 0U;

  while (dropped < count) {
    const size_t got =
        prv_get(rb, call->scratch, PBL_MIN(count - dropped, PBL_ARRAY_SIZE(call->scratch)));

    if (got == 0U) {
      break;
    }
    dropped += got;
  }

  return dropped;
}

#ifdef CONFIG_BT_HANDSFREE_AEC
/* What either ring lost or dropped the other drops too, so that the two stay in step */
static void prv_align(struct call *call) {
  const unsigned int capture_lost = atomic_load(&call->capture_lost);
  const unsigned int reference_lost = atomic_load(&call->reference_lost);

  call->owed += (int32_t)(capture_lost - call->capture_lost_seen);
  call->owed -= (int32_t)(reference_lost - call->reference_lost_seen);
  call->capture_lost_seen = capture_lost;
  call->reference_lost_seen = reference_lost;

  if (call->owed > 0) {
    call->owed -= (int32_t)prv_drop(call, &call->reference, (size_t)call->owed);
  } else if (call->owed < 0) {
    call->owed += (int32_t)prv_drop(call, &call->capture, (size_t)-call->owed);
  }
}

/* Takes the echo out of samples just read from the microphone */
static void prv_cancel(struct call *call, int16_t *samples, size_t count) {
  if (count == 0U) {
    return;
  }

  /* The reference goes at the pace of the microphone */
  if (call->owed != 0 || prv_len(&call->reference) < count) {
    call->owed += (int32_t)count;
    return;
  }

  (void)prv_get(&call->reference, call->scratch, count);
  if (atomic_load(&s_aec_enabled)) {
    pbl_aec_process(&call->aec, call->scratch, samples, count);
  }
}
#endif

/* Plays the samples of the peer, and replaces them by as many from the microphone. */
static void prv_exchange(struct call *call, int16_t *samples, size_t count) {
  size_t len;
  size_t got = 0U;

#ifdef CONFIG_BT_HANDSFREE_SHELL
  pbl_bt_handsfree__shell_received(samples, count, prv_rate(call));
#endif
  if (prv_put(&call->playback, samples, count) < count) {
    atomic_fetch_add(&s_playback_drops, 1U);
  }

  len = prv_len(&call->capture);
  if (len > call->high) {
    const size_t dropped = prv_drop(call, &call->capture, len - call->target);

    atomic_fetch_add(&s_capture_drops, 1U);
#ifdef CONFIG_BT_HANDSFREE_AEC
    call->owed += (int32_t)dropped;
#else
    (void)dropped;
#endif
  }
#ifdef CONFIG_BT_HANDSFREE_AEC
  prv_align(call);
#endif

  /* The microphone delivers a period at a time: send silence until some is ahead */
  if (!call->capture_primed && prv_len(&call->capture) >= call->target) {
    call->capture_primed = true;
  }
  if (call->capture_primed) {
    got = prv_get(&call->capture, samples, count);
  }
#ifdef CONFIG_BT_HANDSFREE_AEC
  prv_cancel(call, samples, got);
#endif
  if (got < count) {
    memset(&samples[got], 0, (count - got) * sizeof(*samples));
    if (call->capture_primed) {
      call->capture_primed = false;
      atomic_fetch_add(&s_tx_gaps, 1U);
    }
  }
#ifdef CONFIG_BT_HANDSFREE_SHELL
  pbl_bt_handsfree__shell_captured(samples, count, prv_rate(call));
#endif
}

/* What came from the peer, or did not: what was lost is made up, which keeps the time. */
static void prv_received(struct call *call, int16_t *samples, size_t count, bool good) {
  /* A peer may send nothing at first, as while it rings: that is silence, not a loss */
  if (good) {
    call->rx_started = true;
  } else if (!call->rx_started) {
    memset(samples, 0, count * sizeof(*samples));
    return;
  }

  if (!good) {
    atomic_fetch_add(&s_rx_bad, 1U);
  }

#ifdef CONFIG_BT_HANDSFREE_PLC
  if (good) {
    pbl_plc_good(&call->plc, samples, count);
  } else {
    atomic_fetch_add(&s_rx_concealed, 1U);
    pbl_plc_lost(&call->plc, samples, count);
  }
#else
  if (!good) {
    memset(samples, 0, count * sizeof(*samples));
  }
#endif
}

static void prv_send(struct call *call, size_t len) {
  if (ble_br_sco_tx(call->sco_handle, call->tx, (uint16_t)len) == 0) {
    atomic_fetch_add(&s_tx_packets, 1U);
  } else {
    atomic_fetch_add(&s_tx_dropped, 1U);
  }
}

/* A wideband frame: what the peer sent is decoded and played, the microphone coded and sent. */
static bool prv_msbc_frame(const uint8_t *coded, void *arg) {
  struct call *call = arg;
  int16_t *samples = call->samples;
  struct sbc_frame desc;

  if (coded != nullptr) {
    if (sbc_decode(&call->sbc_rx, coded, SBC_MSBC_SIZE, &desc, samples, 1, nullptr, 0) != 0) {
      return false;
    }
    prv_received(call, samples, SBC_MSBC_SAMPLES, true);
  } else {
    /* The decoder is run on nothing, or it would mix the next frame with the one before the
     * loss */
    desc = (struct sbc_frame){.msbc = true};
    (void)sbc_decode(&call->sbc_rx, nullptr, 0U, &desc, samples, 1, nullptr, 0);
    prv_received(call, samples, SBC_MSBC_SAMPLES, false);
  }

  prv_exchange(call, samples, SBC_MSBC_SAMPLES);

  memset(call->tx, 0, PBL_BT_HANDSFREE_MSBC_FRAME_LEN);
  pbl_bt_handsfree__msbc_header(&call->msbc, call->tx);
  desc = (struct sbc_frame){.msbc = true};
  if (sbc_encode(&call->sbc_tx, samples, 1, nullptr, 0, &desc,
                 &call->tx[PBL_BT_HANDSFREE_MSBC_HEADER_LEN], SBC_MSBC_SIZE) != 0) {
    atomic_fetch_add(&s_tx_dropped, 1U);
    return true;
  }
  prv_send(call, PBL_BT_HANDSFREE_MSBC_FRAME_LEN);

  return true;
}

/* What came is played, what was captured goes back. */
static void prv_packet(struct call *call, uint16_t sco_handle, const uint8_t *data, uint16_t len,
                       bool good) {
  int16_t *samples = call->samples;
  const size_t count = len / sizeof(int16_t);

  atomic_fetch_add(&s_rx_packets, 1U);
  call->sco_handle = sco_handle;

  if (call->wideband) {
    pbl_bt_handsfree__msbc_rx(&call->msbc, data, len, good);
    return;
  }

  if (count == 0U) {
    return;
  }

  /* Narrowband speech is coded by the controller: samples, the low byte first */
  if (good) {
    for (size_t i = 0U; i < count; i++) {
      samples[i] = (int16_t)pbl_get_le16(&data[i * sizeof(int16_t)]);
    }
  }
  prv_received(call, samples, count, good);
  prv_exchange(call, samples, count);

  for (size_t i = 0U; i < count; i++) {
    pbl_put_le16((uint16_t)samples[i], &call->tx[i * sizeof(int16_t)]);
  }
  /* As much goes back as came */
  if (len % sizeof(int16_t) != 0U) {
    call->tx[len - 1U] = 0U;
  }
  prv_send(call, len);
}

/* Runs on the HCI thread, once per packet. */
static void prv_sco_rx(uint16_t sco_handle, const uint8_t *data, uint16_t len, uint8_t status,
                       void *arg) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (atomic_load(&s_audio_running)) {
    prv_packet(s_call, sco_handle, data, len, status == BLE_BR_SCO_STATUS_GOOD);
  }
  pbl_mutex_unlock(&s_lock);
}

int pbl_bt_handsfree__audio_init(const struct pbl_bt_handsfree_config *config) {
  struct pbl_audio_caps caps;
  int ret;

  s_config = config;

  ret = pbl_audio_get_caps(config->speaker, PBL_AUDIO_PLAYBACK, &caps);
  if (ret != 0) {
    return ret;
  }
  if ((caps.rates & RATES) != RATES) {
    return -ENOTSUP;
  }

  s_speaker_gain_max_mdb = caps.gain_max_mdb - config->speaker_headroom_mdb;

  ret = pbl_audio_get_caps(config->mic, PBL_AUDIO_CAPTURE, &caps);
  if (ret != 0) {
    return ret;
  }
  if ((caps.rates & RATES) != RATES) {
    return -ENOTSUP;
  }

  ble_br_sco_set_rx_cb(prv_sco_rx, nullptr);

  return 0;
}

static void prv_call_free(struct call *call) {
  pbl_audio_buf_free(call->playback_buf);
  pbl_audio_buf_free(call->capture_buf);
  pbl_free(call);
}

static int prv_call_alloc(bool wideband, struct call **out) {
  const size_t scale = wideband ? 2U : 1U;
  struct pbl_audio_stream stream = {
    .channels = 1U,
    .period_frames = scale * PERIOD_FRAMES,
    .periods = PERIODS,
  };
  struct call *call;
  int ret;

  call = pbl_zalloc(sizeof(*call));
  if (call == nullptr) {
    return -ENOMEM;
  }

  call->wideband = wideband;
  call->period_frames = stream.period_frames;
  call->target = scale * TARGET_FRAMES;
  call->high = scale * HIGH_FRAMES;
  pbl_ringbuf_init(&call->playback, call->playback_data, sizeof(call->playback_data));
  pbl_ringbuf_init(&call->capture, call->capture_data, sizeof(call->capture_data));
  sbc_reset(&call->sbc_rx);
  sbc_reset(&call->sbc_tx);

  /* The rings of the streams must be reachable by DMA: the class allocates them */
  call->playback_buf = pbl_audio_buf_alloc(pbl_audio_ring_bytes(&stream));
  call->capture_buf = pbl_audio_buf_alloc(pbl_audio_ring_bytes(&stream));
  if (call->playback_buf == nullptr || call->capture_buf == nullptr) {
    ret = -ENOMEM;
    goto err;
  }

#ifdef CONFIG_BT_HANDSFREE_AEC
  pbl_ringbuf_init(&call->reference, call->reference_data, sizeof(call->reference_data));
  ret = pbl_aec_init(&call->aec, &(struct pbl_aec_config){
                                   .rate = prv_rate(call),
                                   .delay_ms = s_config->aec_delay_ms,
                                   .span_ms = s_config->aec_span_ms,
                                 });
  if (ret != 0) {
    goto err;
  }
#endif

#ifdef CONFIG_BT_HANDSFREE_PLC
  ret = pbl_plc_init(&call->plc, &(struct pbl_plc_config){
                                   .rate = prv_rate(call),
                                   .rise = wideband ? MSBC_PLC_RISE : 0U,
                                 });
  if (ret != 0) {
    goto err;
  }
#endif

  *out = call;

  return 0;

err:
  prv_call_free(call);

  return ret;
}

static int prv_apply_volume(void) {
  return pbl_audio_set_gain(
      s_config->speaker, PBL_AUDIO_PLAYBACK,
      s_speaker_gain_max_mdb - (BLE_BR_HFP_HF_VOLUME_MAX - s_volume) * s_config->volume_step_mdb);
}

static int prv_apply_mic_gain(void) {
  return pbl_audio_set_gain(
      s_config->mic, PBL_AUDIO_CAPTURE,
      s_config->mic_gain_mdb - (BLE_BR_HFP_HF_VOLUME_MAX - s_mic_gain) * s_config->volume_step_mdb);
}

/* The devices may have served others since the last call, at other gains. */
static int prv_apply_gains(void) {
  int ret;

  ret = prv_apply_volume();
  if (ret != 0) {
    return ret;
  }

  ret = pbl_audio_set_mute(s_config->speaker, PBL_AUDIO_PLAYBACK, false);
  if (ret != 0) {
    return ret;
  }

  return prv_apply_mic_gain();
}

int pbl_bt_handsfree__audio_start(bool wideband) {
  struct pbl_audio_stream stream = {
    .channels = 1U,
    .periods = PERIODS,
  };
  struct call *call;
  int ret;

  if (atomic_load(&s_audio_running)) {
    return 0;
  }

  ret = prv_apply_gains();
  if (ret != 0) {
    return ret;
  }

  ret = prv_call_alloc(wideband, &call);
  if (ret != 0) {
    return ret;
  }
  pbl_bt_handsfree__msbc_init(&call->msbc, prv_msbc_frame, call);

  atomic_store(&s_rx_packets, 0U);
  atomic_store(&s_rx_bad, 0U);
#ifdef CONFIG_BT_HANDSFREE_PLC
  atomic_store(&s_rx_concealed, 0U);
#endif
  atomic_store(&s_tx_packets, 0U);
  atomic_store(&s_tx_dropped, 0U);
  atomic_store(&s_underruns, 0U);
  atomic_store(&s_overruns, 0U);
  atomic_store(&s_tx_gaps, 0U);
  atomic_store(&s_playback_drops, 0U);
  atomic_store(&s_capture_drops, 0U);
  atomic_store(&s_xruns, 0U);
  s_wideband = wideband;

  stream.rate = prv_rate(call);
  stream.period_frames = call->period_frames;
  stream.arg = call;

  stream.buf = call->playback_buf;
  stream.period_done = prv_playback_done;
  ret = pbl_audio_start(s_config->speaker, PBL_AUDIO_PLAYBACK, &stream);
  if (ret != 0) {
    goto err;
  }

  stream.buf = call->capture_buf;
  stream.period_done = prv_capture_done;
  ret = pbl_audio_start(s_config->mic, PBL_AUDIO_CAPTURE, &stream);
  if (ret != 0) {
    (void)pbl_audio_stop(s_config->speaker, PBL_AUDIO_PLAYBACK);
    goto err;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_call = call;
  pbl_mutex_unlock(&s_lock);
  atomic_store(&s_audio_running, true);

  return 0;

err:
  prv_call_free(call);

  return ret;
}

void pbl_bt_handsfree__audio_stop(void) {
  struct call *call;

  if (!atomic_exchange(&s_audio_running, false)) {
    return;
  }

  (void)pbl_audio_stop(s_config->mic, PBL_AUDIO_CAPTURE);
  (void)pbl_audio_stop(s_config->speaker, PBL_AUDIO_PLAYBACK);

  /* The HCI thread may be in the middle of a packet */
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  call = s_call;
  s_call = nullptr;
  pbl_mutex_unlock(&s_lock);

  prv_call_free(call);
}

void pbl_bt_handsfree__audio_set_volume(uint8_t gain) {
  s_volume = gain;
  if (atomic_load(&s_audio_running)) {
    (void)prv_apply_volume();
  }
}

void pbl_bt_handsfree__audio_set_mic_gain(uint8_t gain) {
  s_mic_gain = gain;
  if (atomic_load(&s_audio_running)) {
    (void)prv_apply_mic_gain();
  }
}

#ifdef CONFIG_BT_HANDSFREE_AEC
void pbl_bt_handsfree__audio_set_aec(bool on) {
  atomic_store(&s_aec_enabled, on);
}

bool pbl_bt_handsfree__audio_get_aec(void) {
  return atomic_load(&s_aec_enabled);
}
#endif

void pbl_bt_handsfree__audio_get_status(struct pbl_bt_handsfree_status *status) {
  status->wideband = s_wideband;
  status->stats = (struct pbl_bt_handsfree_audio_stats){
    .rx_packets = atomic_load(&s_rx_packets),
    .rx_bad = atomic_load(&s_rx_bad),
#ifdef CONFIG_BT_HANDSFREE_PLC
    .rx_concealed = atomic_load(&s_rx_concealed),
#endif
    .tx_packets = atomic_load(&s_tx_packets),
    .tx_dropped = atomic_load(&s_tx_dropped),
    .underruns = atomic_load(&s_underruns),
    .overruns = atomic_load(&s_overruns),
    .tx_gaps = atomic_load(&s_tx_gaps),
    .playback_drops = atomic_load(&s_playback_drops),
    .capture_drops = atomic_load(&s_capture_drops),
    .xruns = atomic_load(&s_xruns),
  };
#ifdef CONFIG_BT_HANDSFREE_AEC
  status->aec = atomic_load(&s_aec_enabled);
  status->aec_attenuation_db = 0;
  status->aec_filter_attenuation_db = 0;
  status->aec_delay = 0U;

  /* The HCI thread works on the canceller */
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_call != nullptr) {
    status->aec_attenuation_db = pbl_aec_attenuation_db(&s_call->aec);
    status->aec_filter_attenuation_db = pbl_aec_filter_attenuation_db(&s_call->aec);
    status->aec_delay = (unsigned int)pbl_aec_delay(&s_call->aec);
  }
  pbl_mutex_unlock(&s_lock);
#endif
}
