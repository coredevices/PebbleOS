/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "handsfree_priv.h"

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/handsfree.h>
#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/logging/logging.h>

#include <host/ble_br_gap.h>
#include <host/ble_br_hfp_hf.h>
#include <host/ble_hs.h>
#include <syscfg/syscfg.h>

PBL_LOG_MODULE_DEFINE(bt_handsfree, CONFIG_BT_HANDSFREE_LOG_LEVEL);

static_assert(PBL_BT_HANDSFREE_NUMBER_MAX == BLE_BR_HFP_HF_NUMBER_MAX_LEN, "number length");
static_assert(PBL_BT_HANDSFREE_VOLUME_MAX == BLE_BR_HFP_HF_VOLUME_MAX, "volume range");
static_assert((int)PBL_BT_HANDSFREE_INDICATOR_COUNT == BLE_BR_HFP_HF_IND_COUNT, "indicators");

static const struct pbl_bt_handsfree_config *s_config;
static pbl_bt_handsfree_event_fn *s_fn;
static void *s_arg;

#define PEERS MYNEWT_VAL(BLE_BREDR_HFP_HF_MAX_CONNECTIONS)
/* Most commands of a peer whose results are told apart */
#define COMMANDS_MAX 8U

/* A peer with a link, and what its hands-free service told */
struct peer {
  /* BLE_HS_CONN_HANDLE_NONE if the entry is free */
  uint16_t link_handle;
  uint8_t addr[PBL_BT_LINK_ADDR_LEN];
  bool service;
  bool inband_ring;
  /* What the peer said of its calls, and what that makes of the call */
  uint8_t ind_call;
  uint8_t ind_callsetup;
  enum pbl_bt_handsfree_call call;
  /*
   * Commands the peer has yet to answer, and which of them the subsystem sent by itself: a bit
   * each, the oldest the lowest
   */
  uint8_t commands;
  uint8_t commands_own;
  /* The number of the call that rings, and its name, looked up once */
  char caller[PBL_BT_HANDSFREE_NUMBER_MAX + 1U];
#ifdef CONFIG_BT_PHONEBOOK
  char caller_name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];
#endif
};

static struct pbl_bt_link_listener s_link_listener;
static struct peer s_peers[PEERS];
/* The peer the commands go to, and the one whose call has its audio here */
static struct peer *s_active;
static struct peer *s_audio;
/* The link is kept active, and the phone book held back, for the audio */
static bool s_audio_held;
/* The peer whose audio the application is being told of, and whether it gave it back at once */
static const struct peer *s_audio_telling;
static bool s_audio_refused;
/* What the peers are told of the speaker and of the microphone */
static uint8_t s_volume = PBL_BT_HANDSFREE_VOLUME_MAX;
static uint8_t s_mic_gain = PBL_BT_HANDSFREE_VOLUME_MAX;
#ifdef CONFIG_BT_PHONEBOOK
static struct pbl_bt_phonebook_listener s_phonebook_listener;
#endif

static struct peer *prv_find(uint16_t link_handle) {
  for (size_t i = 0U; i < PEERS; i++) {
    if (s_peers[i].link_handle == link_handle) {
      return &s_peers[i];
    }
  }

  return nullptr;
}

static struct peer *prv_find_addr(const uint8_t *addr) {
  for (size_t i = 0U; i < PEERS; i++) {
    if (s_peers[i].link_handle != BLE_HS_CONN_HANDLE_NONE &&
        memcmp(s_peers[i].addr, addr, sizeof(s_peers[i].addr)) == 0) {
      return &s_peers[i];
    }
  }

  return nullptr;
}

/* What a function tells of a code of the host */
static int prv_errno(int rc) {
  switch (rc) {
    case 0:
      return 0;
    case BLE_HS_ENOTCONN:
      return -ENOTCONN;
    case BLE_HS_EINVAL:
      return -EINVAL;
    case BLE_HS_EBUSY:
      return -EBUSY;
    case BLE_HS_EALREADY:
      return -EALREADY;
    default:
      return -EIO;
  }
}

/* The peer was sent a command it answers: its results come in the order of the commands. */
static void prv_command_sent(struct peer *peer, bool own) {
  if (peer->commands == COMMANDS_MAX) {
    return;
  }

  if (own) {
    peer->commands_own |= (uint8_t)(1U << peer->commands);
  }
  peer->commands++;
}

static void prv_emit(const struct peer *peer, struct pbl_bt_handsfree_event *event) {
  event->addr = peer->addr;
  s_fn(event, s_arg);
}

static void prv_emit_type(const struct peer *peer, enum pbl_bt_handsfree_event_type type) {
  struct pbl_bt_handsfree_event event = {.type = type};

  prv_emit(peer, &event);
}

static void prv_emit_status(const struct peer *peer, enum pbl_bt_handsfree_event_type type,
                            int status) {
  struct pbl_bt_handsfree_event event = {.type = type, .status = status};

  prv_emit(peer, &event);
}

/*
 * The commands go to the peer that has the audio, else to the one they went to while it has a
 * call, else to the first that has one, else to one whose service is connected.
 */
static void prv_update_active(void) {
  struct peer *with_call = nullptr;
  struct peer *with_service = nullptr;

  if (s_audio != nullptr) {
    s_active = s_audio;
    return;
  }

  if (s_active != nullptr && !s_active->service) {
    s_active = nullptr;
  }
  if (s_active != nullptr && s_active->call != PBL_BT_HANDSFREE_CALL_IDLE) {
    return;
  }

  for (size_t i = 0U; i < PEERS; i++) {
    struct peer *peer = &s_peers[i];

    if (!peer->service) {
      continue;
    }
    if (with_service == nullptr) {
      with_service = peer;
    }
    if (with_call == nullptr && peer->call != PBL_BT_HANDSFREE_CALL_IDLE) {
      with_call = peer;
    }
  }

  if (with_call != nullptr) {
    s_active = with_call;
  } else if (s_active == nullptr) {
    s_active = with_service;
  }
}

/* The audio is gone, or is of no use: what was held for it is let go. */
static void prv_audio_release(const struct peer *peer) {
  if (!s_audio_held) {
    return;
  }

  s_audio_held = false;
  pbl_bt_link_set_busy(peer->addr, false);
#ifdef CONFIG_BT_PHONEBOOK
  /* A sync may have waited for the call to end */
  pbl_bt_phonebook_pause(false);
#endif
}

static void prv_audio_disconnected(struct peer *peer) {
  s_audio = nullptr;
  prv_update_active();
  pbl_bt_handsfree__audio_stop();
  prv_audio_release(peer);
  PBL_LOG_DBG("Audio disconnected");
  prv_emit_type(peer, PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
}

/* Runs on the host thread. */
static void prv_link_event(const struct pbl_bt_link_event *event, void *arg) {
  struct peer *peer = prv_find(event->conn_handle);
  int rc;

  switch (event->type) {
    case PBL_BT_LINK_EVENT_UP:
      if (peer != nullptr) {
        break;
      }
      peer = prv_find(BLE_HS_CONN_HANDLE_NONE);
      if (peer == nullptr) {
        break;
      }
      *peer = (struct peer){.link_handle = event->conn_handle};
      memcpy(peer->addr, event->addr, sizeof(peer->addr));
      /* The host tells the peer the gains each time its service connects */
      (void)ble_br_hfp_hf_set_volume(event->conn_handle, s_volume);
      (void)ble_br_hfp_hf_set_mic_gain(event->conn_handle, s_mic_gain);
      break;
    case PBL_BT_LINK_EVENT_SERVICES:
      if (peer == nullptr) {
        /* More links than hands-free services the host has: this one goes without */
        pbl_bt_link_client_failed(event->addr);
        break;
      }
      if (peer->service) {
        break;
      }
      rc = ble_br_hfp_hf_connect(event->conn_handle);
      if (rc != 0) {
        prv_emit_status(peer, PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED, rc);
        pbl_bt_link_client_failed(event->addr);
      }
      break;
    case PBL_BT_LINK_EVENT_DOWN:
      /* The host ended the hands-free service with the link */
      if (peer != nullptr) {
        if (s_audio == peer) {
          prv_audio_disconnected(peer);
        }
        peer->link_handle = BLE_HS_CONN_HANDLE_NONE;
        peer->service = false;
        prv_update_active();
      }
      break;
    default:
      break;
  }
}

static void prv_emit_call(const struct peer *peer) {
  struct pbl_bt_handsfree_event event = {
    .type = PBL_BT_HANDSFREE_EVENT_CALL,
    .call = {.state = peer->call, .number = peer->caller},
  };

  prv_emit(peer, &event);
}

static void prv_forget_caller(struct peer *peer) {
  peer->caller[0] = '\0';
#ifdef CONFIG_BT_PHONEBOOK
  peer->caller_name[0] = '\0';
#endif
}

/* What the indicators of the peer make of the call */
static void prv_update_call(struct peer *peer) {
  enum pbl_bt_handsfree_call call = PBL_BT_HANDSFREE_CALL_IDLE;

  if (peer->ind_call != 0U) {
    call = PBL_BT_HANDSFREE_CALL_ACTIVE;
  } else if (peer->ind_callsetup == 1U) {
    call = PBL_BT_HANDSFREE_CALL_INCOMING;
  } else if (peer->ind_callsetup != 0U) {
    call = PBL_BT_HANDSFREE_CALL_OUTGOING;
  }
  if (call == peer->call) {
    return;
  }

  peer->call = call;
  prv_update_active();
  prv_emit_call(peer);
  if (call == PBL_BT_HANDSFREE_CALL_IDLE) {
    prv_forget_caller(peer);
  }
}

static void prv_caller(struct peer *peer, const char *number, uint8_t type) {
  struct pbl_bt_handsfree_event event = {
    .type = PBL_BT_HANDSFREE_EVENT_CALLER,
    .caller = {.number = peer->caller, .type = type, .repeated = strcmp(number, peer->caller) == 0},
  };

  /* The number comes with every ring: one lookup is enough */
  if (!event.caller.repeated) {
    prv_forget_caller(peer);
    strncpy(peer->caller, number, sizeof(peer->caller) - 1U);
#ifdef CONFIG_BT_PHONEBOOK
    /* Among the contacts of this peer. If the copy does not have it, its answer comes later */
    if (pbl_bt_phonebook_lookup(peer->addr, peer->caller, peer->caller_name,
                                sizeof(peer->caller_name), true) != 0) {
      peer->caller_name[0] = '\0';
    }
#endif
  }

#ifdef CONFIG_BT_PHONEBOOK
  if (peer->caller_name[0] != '\0') {
    event.caller.name = peer->caller_name;
  }
#endif
  prv_emit(peer, &event);
}

#ifdef CONFIG_BT_PHONEBOOK
/* Runs on the host thread. */
static void prv_phonebook_event(const struct pbl_bt_phonebook_event *event, void *arg) {
  if (event->type != PBL_BT_PHONEBOOK_EVENT_LOOKUP || event->lookup.name == nullptr) {
    return;
  }

  for (size_t i = 0U; i < PEERS; i++) {
    struct peer *peer = &s_peers[i];
    struct pbl_bt_handsfree_event out = {
      .type = PBL_BT_HANDSFREE_EVENT_CALLER_NAME,
      .caller = {.number = peer->caller, .name = peer->caller_name},
    };

    if (!peer->service || peer->caller[0] == '\0' ||
        strcmp(event->lookup.number, peer->caller) != 0 ||
        (event->lookup.addr != nullptr &&
         memcmp(event->lookup.addr, peer->addr, sizeof(peer->addr)) != 0)) {
      continue;
    }

    strncpy(peer->caller_name, event->lookup.name, sizeof(peer->caller_name) - 1U);
    peer->caller_name[sizeof(peer->caller_name) - 1U] = '\0';
    prv_emit(peer, &out);
  }
}
#endif

static void prv_audio_connected(struct peer *peer, const struct ble_br_hfp_hf_event *event) {
  struct pbl_bt_handsfree_event out = {.type = PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED};
  bool wideband;
  int ret;

  /* Given back while it was set up: what was asked for */
  if (event->audio_connect.status == BLE_HS_EDONE) {
    return;
  }

  if (event->audio_connect.status != 0) {
    out.audio_failed.status = event->audio_connect.status;
    prv_emit(peer, &out);
    return;
  }

  /* Audio in a form, or in packets, the device cannot carry: the peer takes it back */
  wideband = event->audio_connect.codec == BLE_BR_HFP_HF_CODEC_MSBC;
  if (event->audio_connect.air_mode !=
          (wideband ? BLE_BR_HFP_HF_AIR_MODE_TRANSPARENT : BLE_BR_HFP_HF_AIR_MODE_CVSD) ||
      event->audio_connect.rx_pkt_len != event->audio_connect.tx_pkt_len) {
    PBL_LOG_ERR("Audio not supported: air mode %u, packets of %u and %u",
                event->audio_connect.air_mode, event->audio_connect.rx_pkt_len,
                event->audio_connect.tx_pkt_len);
    out.audio_failed.status = -ENOTSUP;
    prv_emit(peer, &out);
    (void)ble_br_hfp_hf_audio_disconnect(peer->link_handle);
    return;
  }

  s_audio = peer;
  prv_update_active();
  s_audio_held = true;
  pbl_bt_link_set_busy(peer->addr, true);
#ifdef CONFIG_BT_PHONEBOOK
  /* A sync writes to the flash, which the audio does not stand */
  pbl_bt_phonebook_pause(true);
#endif

  out.type = PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED;
  out.audio.wideband = wideband;
  PBL_LOG_DBG("Audio connected, %s", out.audio.wideband ? "wideband" : "narrowband");
  s_audio_refused = false;
  s_audio_telling = peer;
  prv_emit(peer, &out);
  s_audio_telling = nullptr;
  if (s_audio_refused) {
    /* Nothing is to be heard or said here */
    prv_audio_release(peer);
    return;
  }

  ret = pbl_bt_handsfree__audio_start(out.audio.wideband);
  if (ret != 0) {
    PBL_LOG_ERR("Starting the audio failed (%d)", ret);
    out.type = PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED;
    out.audio_failed.status = ret;
    out.audio_failed.streams = true;
    prv_emit(peer, &out);
    /* Nothing would be heard or said here: the peer takes the audio back */
    prv_audio_release(peer);
    ret = ble_br_hfp_hf_audio_disconnect(peer->link_handle);
    if (ret != 0) {
      PBL_LOG_WRN("Could not give the audio back (%d)", ret);
    }
  }
}

static void prv_command(struct peer *peer, const struct ble_br_hfp_hf_event *event) {
  struct pbl_bt_handsfree_event out = {
    .type = PBL_BT_HANDSFREE_EVENT_COMMAND,
    .command = {
      .dial = event->cmd_complete.cmd == BLE_BR_HFP_HF_CMD_DIAL,
      .result = PBL_BT_HANDSFREE_RESULT_FAILED,
      .status = event->cmd_complete.status
    },
  };

  if (peer->commands > 0U) {
    const bool own = (peer->commands_own & 1U) != 0U;

    peer->commands--;
    peer->commands_own >>= 1;
    /* Not one the application sent */
    if (own) {
      PBL_LOG_DBG("Own command done (%d)", event->cmd_complete.status);
      return;
    }
  }

  if (event->cmd_complete.status == 0) {
    out.command.result = PBL_BT_HANDSFREE_RESULT_ACCEPTED;
  } else if (event->cmd_complete.status == BLE_HS_EREJECT) {
    out.command.result = PBL_BT_HANDSFREE_RESULT_REJECTED;
    out.command.has_reason = event->cmd_complete.has_cme_error;
    out.command.reason = event->cmd_complete.cme_error;
  } else if (event->cmd_complete.status == BLE_HS_ETIMEOUT) {
    out.command.result = PBL_BT_HANDSFREE_RESULT_TIMED_OUT;
  }

  prv_emit(peer, &out);
}

/* Runs on the host thread. */
static void prv_hfp_event(const struct ble_br_hfp_hf_event *event, void *arg) {
  struct peer *peer = prv_find(event->conn_handle);
  struct pbl_bt_handsfree_event out = {0};

  if (peer == nullptr) {
    return;
  }

  switch (event->type) {
    case BLE_BR_HFP_HF_EVENT_CONNECT:
      if (event->connect.status != 0) {
        prv_emit_status(peer, PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED, event->connect.status);
        pbl_bt_link_client_failed(peer->addr);
        break;
      }
      peer->service = true;
      peer->commands = 0U;
      peer->commands_own = 0U;
      prv_update_active();
      pbl_bt_link_client_ready(peer->addr);
      PBL_LOG_DBG("Service connected");
      prv_emit_type(peer, PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
#ifdef CONFIG_BT_HANDSFREE_AEC
      /* The echo is cancelled here: the peer need not do it as well */
      if (pbl_bt_handsfree__audio_get_aec() &&
          ble_br_hfp_hf_nrec_disable(event->conn_handle) == 0) {
        prv_command_sent(peer, true);
      }
#endif
      break;
    case BLE_BR_HFP_HF_EVENT_DISCONNECT:
      peer->service = false;
      peer->commands = 0U;
      peer->commands_own = 0U;
      peer->ind_call = 0U;
      peer->ind_callsetup = 0U;
      peer->inband_ring = false;
      prv_update_active();
      PBL_LOG_DBG("Service disconnected");
      prv_emit_type(peer, PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED);
      prv_update_call(peer);
      prv_forget_caller(peer);
      break;
    case BLE_BR_HFP_HF_EVENT_INDICATOR:
      out.type = PBL_BT_HANDSFREE_EVENT_INDICATOR;
      out.indicator.id = (enum pbl_bt_handsfree_indicator)event->indicator.id;
      out.indicator.value = event->indicator.value;
      prv_emit(peer, &out);
      if (event->indicator.id == BLE_BR_HFP_HF_IND_CALL) {
        peer->ind_call = event->indicator.value;
      } else if (event->indicator.id == BLE_BR_HFP_HF_IND_CALLSETUP) {
        peer->ind_callsetup = event->indicator.value;
      }
      prv_update_call(peer);
      break;
    case BLE_BR_HFP_HF_EVENT_RING:
      prv_emit_type(peer, PBL_BT_HANDSFREE_EVENT_RING);
      break;
    case BLE_BR_HFP_HF_EVENT_CLIP:
      prv_caller(peer, event->clip.number, event->clip.type);
      break;
    case BLE_BR_HFP_HF_EVENT_AUDIO_CONNECT:
      prv_audio_connected(peer, event);
      break;
    case BLE_BR_HFP_HF_EVENT_AUDIO_DISCONNECT:
      if (s_audio == peer) {
        prv_audio_disconnected(peer);
      }
      break;
    case BLE_BR_HFP_HF_EVENT_VOLUME:
      s_volume = event->volume.gain;
      out.type = PBL_BT_HANDSFREE_EVENT_VOLUME;
      out.volume.gain = event->volume.gain;
      prv_emit(peer, &out);
      pbl_bt_handsfree__audio_set_volume(event->volume.gain);
      break;
    case BLE_BR_HFP_HF_EVENT_MIC_GAIN:
      s_mic_gain = event->mic_gain.gain;
      out.type = PBL_BT_HANDSFREE_EVENT_MIC_GAIN;
      out.mic_gain.gain = event->mic_gain.gain;
      prv_emit(peer, &out);
      pbl_bt_handsfree__audio_set_mic_gain(event->mic_gain.gain);
      break;
    case BLE_BR_HFP_HF_EVENT_INBAND_RING:
      peer->inband_ring = event->inband_ring.enabled;
      out.type = PBL_BT_HANDSFREE_EVENT_INBAND_RING;
      out.inband_ring.on = event->inband_ring.enabled;
      prv_emit(peer, &out);
      break;
    case BLE_BR_HFP_HF_EVENT_CMD_COMPLETE:
      prv_command(peer, event);
      break;
    default:
      break;
  }
}

int pbl_bt_handsfree_init(const struct pbl_bt_handsfree_config *config,
                          pbl_bt_handsfree_event_fn *fn, void *arg) {
  int ret;

  s_config = config;
  s_fn = fn;
  s_arg = arg;

  for (size_t i = 0U; i < PEERS; i++) {
    s_peers[i] = (struct peer){.link_handle = BLE_HS_CONN_HANDLE_NONE};
  }
  s_active = nullptr;
  s_audio = nullptr;
  s_audio_held = false;
  s_audio_telling = nullptr;

  ret = pbl_bt_handsfree__audio_init(config);
  if (ret != 0) {
    return ret;
  }

  if (ble_br_hfp_hf_init(prv_hfp_event, nullptr) != 0) {
    return -EIO;
  }

  /* Getting back to a peer is over once its hands-free service is connected */
  s_link_listener.fn = prv_link_event;
  s_link_listener.gates = true;
  pbl_bt_link_listener_register(&s_link_listener);

#ifdef CONFIG_BT_PHONEBOOK
  s_phonebook_listener.fn = prv_phonebook_event;
  pbl_bt_phonebook_listener_register(&s_phonebook_listener);
#endif

  return 0;
}

/*
 * The state of the peers belongs to the host thread, where the events come: the functions run
 * there.
 */

struct command_args {
  const uint8_t *addr;
  const char *number;
  bool on;
  struct pbl_bt_handsfree_status *status;
};

/* The peer a command is for: the one named, or else the one the commands go to */
static struct peer *prv_target(const uint8_t *addr) {
  return addr != nullptr ? prv_find_addr(addr) : s_active;
}

/* The peer with a call to answer, the one the commands go to first */
static struct peer *prv_ringing(void) {
  if (s_active != nullptr && s_active->call == PBL_BT_HANDSFREE_CALL_INCOMING) {
    return s_active;
  }

  for (size_t i = 0U; i < PEERS; i++) {
    if (s_peers[i].service && s_peers[i].call == PBL_BT_HANDSFREE_CALL_INCOMING) {
      return &s_peers[i];
    }
  }

  return s_active;
}

/* Tells what became of a command sent to a peer, which answers it if it was. */
static int prv_sent(struct peer *peer, int rc) {
  if (rc == 0) {
    prv_command_sent(peer, false);
  }

  return prv_errno(rc);
}

static int prv_answer_call(void *arg) {
  const struct command_args *args = arg;
  struct peer *peer = args->addr != nullptr ? prv_find_addr(args->addr) : prv_ringing();

  if (peer == nullptr) {
    return -ENOTCONN;
  }

  return prv_sent(peer, ble_br_hfp_hf_answer(peer->link_handle));
}

int pbl_bt_handsfree_answer(const uint8_t *addr) {
  struct command_args args = {.addr = addr};

  return ble_br_gap_call(prv_answer_call, &args);
}

static int prv_hangup_call(void *arg) {
  const struct command_args *args = arg;
  struct peer *peer = prv_target(args->addr);

  if (peer == nullptr) {
    return -ENOTCONN;
  }

  return prv_sent(peer, ble_br_hfp_hf_hangup(peer->link_handle));
}

int pbl_bt_handsfree_hangup(const uint8_t *addr) {
  struct command_args args = {.addr = addr};

  return ble_br_gap_call(prv_hangup_call, &args);
}

static bool prv_can_dial(const struct peer *peer) {
  return peer->service && peer->call == PBL_BT_HANDSFREE_CALL_IDLE && peer->commands == 0;
}

static int prv_dial_call(void *arg) {
  const struct command_args *args = arg;
  struct peer *peer = prv_target(args->addr);

  if (peer == nullptr) {
    return -ENOTCONN;
  }

  // Recheck on the host. Never queue a dial behind another application command.
  if (!peer->service) {
    return -ENOTCONN;
  }
  if (!prv_can_dial(peer)) {
    return -EBUSY;
  }

  return prv_sent(peer, ble_br_hfp_hf_dial(peer->link_handle, args->number));
}

int pbl_bt_handsfree_dial(const uint8_t *addr, const char *number) {
  struct command_args args = {.addr = addr, .number = number};

  return ble_br_gap_call(prv_dial_call, &args);
}

/* Tells a gain to the peer the commands go to. Without one the host keeps it for the next. */
static int prv_set_gain(uint8_t gain, bool mic) {
  struct peer *peer = s_active;
  const uint16_t handle = peer != nullptr ? peer->link_handle : BLE_HS_CONN_HANDLE_NONE;
  const int rc =
      mic ? ble_br_hfp_hf_set_mic_gain(handle, gain) : ble_br_hfp_hf_set_volume(handle, gain);

  if (rc != 0) {
    return prv_errno(rc);
  }
  if (peer != nullptr && peer->service) {
    prv_command_sent(peer, false);
  }

  return 0;
}

static int prv_set_volume_call(void *arg) {
  const uint8_t gain = *(const uint8_t *)arg;
  const int ret = prv_set_gain(gain, false);

  if (ret != 0) {
    return ret;
  }

  s_volume = gain;
  pbl_bt_handsfree__audio_set_volume(gain);

  return 0;
}

int pbl_bt_handsfree_set_volume(uint8_t gain) {
  if (gain > PBL_BT_HANDSFREE_VOLUME_MAX) {
    return -EINVAL;
  }

  return ble_br_gap_call(prv_set_volume_call, &gain);
}

static int prv_set_mic_gain_call(void *arg) {
  const uint8_t gain = *(const uint8_t *)arg;
  const int ret = prv_set_gain(gain, true);

  if (ret != 0) {
    return ret;
  }

  s_mic_gain = gain;
  pbl_bt_handsfree__audio_set_mic_gain(gain);

  return 0;
}

int pbl_bt_handsfree_set_mic_gain(uint8_t gain) {
  if (gain > PBL_BT_HANDSFREE_VOLUME_MAX) {
    return -EINVAL;
  }

  return ble_br_gap_call(prv_set_mic_gain_call, &gain);
}

static int prv_set_audio_call(void *arg) {
  const struct command_args *args = arg;
  const struct peer *peer = prv_target(args->addr);
  int rc;

  if (peer == nullptr) {
    return -ENOTCONN;
  }

  if (args->on) {
    return prv_errno(ble_br_hfp_hf_audio_connect(peer->link_handle));
  }

  rc = ble_br_hfp_hf_audio_disconnect(peer->link_handle);
  if (rc == 0 && peer == s_audio_telling) {
    s_audio_refused = true;
  }

  return prv_errno(rc);
}

int pbl_bt_handsfree_set_audio(const uint8_t *addr, bool on) {
  struct command_args args = {.addr = addr, .on = on};

  return ble_br_gap_call(prv_set_audio_call, &args);
}

#ifdef CONFIG_BT_HANDSFREE_AEC
void pbl_bt_handsfree_set_aec(bool on) {
  pbl_bt_handsfree__audio_set_aec(on);
}
#endif

static int prv_get_status_call(void *arg) {
  const struct command_args *args = arg;
  struct pbl_bt_handsfree_status *status = args->status;
  const struct peer *peer = prv_target(args->addr);

  *status = (struct pbl_bt_handsfree_status){
    .volume = s_volume,
    .mic_gain = s_mic_gain,
  };

  if (args->addr != nullptr && peer == nullptr) {
    return -ENOENT;
  }

  /* Without a peer the commands go to, one with a link */
  for (size_t i = 0U; peer == nullptr && i < PEERS; i++) {
    if (s_peers[i].link_handle != BLE_HS_CONN_HANDLE_NONE) {
      peer = &s_peers[i];
    }
  }

  if (peer != nullptr) {
    status->link = true;
    status->service = peer->service;
    status->can_dial = prv_can_dial(peer);
    status->audio = s_audio == peer;
    status->call = peer->call;
    status->inband_ring = peer->inband_ring;
    memcpy(status->addr, peer->addr, sizeof(status->addr));
  }

  return 0;
}

int pbl_bt_handsfree_get_status(const uint8_t *addr, struct pbl_bt_handsfree_status *status) {
  struct command_args args = {.addr = addr, .status = status};
  const int ret = ble_br_gap_call(prv_get_status_call, &args);

  pbl_bt_handsfree__audio_get_status(status);

  return ret;
}

#ifdef CONFIG_BT_HANDSFREE_SHELL
const struct pbl_bt_handsfree_config *pbl_bt_handsfree__config(void) {
  return s_config;
}
#endif
