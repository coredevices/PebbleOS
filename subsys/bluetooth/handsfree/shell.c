/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "handsfree_priv.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/handsfree.h>
#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/drivers/audio.h>
#include <pbl/shell/shell.h>
#include <pbl/util/math.h>
#include <pbl/util/trig.h>

/* A tone sent in place of the microphone, and a stretch of audio kept, to check the call audio */
#define TONE_AMPLITUDE 4000
#define TONE_HZ_MAX    4000U
#define DUMP_FRAMES    4000U
#define DUMP_LINE      16U

enum dump_source {
  DUMP_NONE,
  DUMP_RECEIVED,
  DUMP_MIC,
};

static atomic_uint s_tone_hz;
static uint32_t s_tone_phase;
static atomic_uint s_beep_hz;
static uint32_t s_beep_phase;
static int16_t s_dump[DUMP_FRAMES];
static atomic_uint s_dump_len;
static atomic_uint s_dump_source;

static void prv_dump(enum dump_source source, const int16_t *samples, size_t count) {
  unsigned int len;

  if (atomic_load(&s_dump_source) != source) {
    return;
  }

  len = atomic_load(&s_dump_len);
  count = PBL_MIN(count, DUMP_FRAMES - len);
  memcpy(&s_dump[len], samples, count * sizeof(*samples));
  atomic_store(&s_dump_len, len + count);
  if (len + count == DUMP_FRAMES) {
    atomic_store(&s_dump_source, DUMP_NONE);
  }
}

static void prv_tone(int16_t *samples, size_t count, unsigned int hz, uint32_t rate,
                     uint32_t *phase) {
  /* Phase in 1/65536 turns, scaled by 2^16 to keep the fraction. */
  const uint32_t step = (uint32_t)(((uint64_t)hz * TRIG_MAX_ANGLE << 16) / rate);

  for (size_t i = 0U; i < count; i++) {
    *phase += step;
    samples[i] = (int16_t)(sin_lookup((int32_t)(*phase >> 16)) * TONE_AMPLITUDE / TRIG_MAX_RATIO);
  }
}

/* Run on the HCI thread, with what the peer sent before it is played. */
void pbl_bt_handsfree__shell_received(int16_t *samples, size_t count, uint32_t rate) {
  const unsigned int beep_hz = atomic_load(&s_beep_hz);

  prv_dump(DUMP_RECEIVED, samples, count);
  if (beep_hz != 0U) {
    prv_tone(samples, count, beep_hz, rate, &s_beep_phase);
  }
}

/* Run on the HCI thread, with what the microphone captured before it is sent. */
void pbl_bt_handsfree__shell_captured(int16_t *samples, size_t count, uint32_t rate) {
  const unsigned int tone_hz = atomic_load(&s_tone_hz);

  prv_dump(DUMP_MIC, samples, count);
  if (tone_hz != 0U) {
    prv_tone(samples, count, tone_hz, rate, &s_tone_phase);
  }
}

/*
 * Gives the peer a command names in its argument at index, as its address is printed, the most
 * significant byte first: no peer if there is no such argument.
 */
static int prv_peer(const struct pbl_shell *sh, size_t argc, char **argv, size_t index,
                    uint8_t *bytes, const uint8_t **addr) {
  const char *text;

  *addr = nullptr;
  if (argc <= index) {
    return 0;
  }

  text = argv[index];
  for (size_t i = 0U; i < PBL_BT_LINK_ADDR_LEN; i++) {
    const char after = i + 1U < PBL_BT_LINK_ADDR_LEN ? ':' : '\0';
    char *end;
    const unsigned long byte = strtoul(text, &end, 16);

    if (end == text || end - text > 2 || byte > UINT8_MAX || *end != after) {
      pbl_shell_error(sh, "not an address: %s", argv[index]);
      return -EINVAL;
    }
    bytes[PBL_BT_LINK_ADDR_LEN - 1U - i] = (uint8_t)byte;
    text = end + 1;
  }
  *addr = bytes;

  return 0;
}

/* Tells why a command for a peer did not go. */
static int prv_told(const struct pbl_shell *sh, int ret) {
  if (ret == -ENOTCONN) {
    pbl_shell_error(sh, "hands-free not connected");
  }

  return ret;
}

static int prv_cmd_answer(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t bytes[PBL_BT_LINK_ADDR_LEN];
  const uint8_t *addr;
  const int ret = prv_peer(sh, argc, argv, 1U, bytes, &addr);

  if (ret != 0) {
    return ret;
  }

  return prv_told(sh, pbl_bt_handsfree_answer(addr));
}

static int prv_cmd_hangup(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t bytes[PBL_BT_LINK_ADDR_LEN];
  const uint8_t *addr;
  const int ret = prv_peer(sh, argc, argv, 1U, bytes, &addr);

  if (ret != 0) {
    return ret;
  }

  return prv_told(sh, pbl_bt_handsfree_hangup(addr));
}

static int prv_cmd_dial(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t bytes[PBL_BT_LINK_ADDR_LEN];
  const uint8_t *addr;
  const int ret = prv_peer(sh, argc, argv, 2U, bytes, &addr);

  if (ret != 0) {
    return ret;
  }

  return prv_told(sh, pbl_bt_handsfree_dial(addr, argv[1]));
}

static int prv_cmd_volume(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long gain;

  if (pbl_shell_strtoul(argv[1], &gain) < 0 || gain > PBL_BT_HANDSFREE_VOLUME_MAX) {
    pbl_shell_error(sh, "not a gain: %s", argv[1]);
    return -EINVAL;
  }

  return pbl_bt_handsfree_set_volume((uint8_t)gain);
}

static int prv_cmd_mic(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long gain;

  if (pbl_shell_strtoul(argv[1], &gain) < 0 || gain > PBL_BT_HANDSFREE_VOLUME_MAX) {
    pbl_shell_error(sh, "not a gain: %s", argv[1]);
    return -EINVAL;
  }

  return pbl_bt_handsfree_set_mic_gain((uint8_t)gain);
}

static int prv_cmd_audio(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t bytes[PBL_BT_LINK_ADDR_LEN];
  const uint8_t *addr;
  const int ret = prv_peer(sh, argc, argv, 1U, bytes, &addr);

  if (ret != 0) {
    return ret;
  }

  return prv_told(sh, pbl_bt_handsfree_set_audio(addr, strcmp(argv[0], "on") == 0));
}

static int prv_cmd_tone(const struct pbl_shell *sh, size_t argc, char **argv) {
  const bool beep = strcmp(argv[0], "beep") == 0;
  unsigned long hz;

  if (pbl_shell_strtoul(argv[1], &hz) < 0 || hz >= TONE_HZ_MAX) {
    pbl_shell_error(sh, "not a tone: %s", argv[1]);
    return -EINVAL;
  }

  atomic_store(beep ? &s_beep_hz : &s_tone_hz, (unsigned int)hz);

  return 0;
}

static int prv_cmd_gain(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_bt_handsfree_config *config = pbl_bt_handsfree__config();
  const bool mic = strcmp(argv[0], "mic") == 0;
  long db;
  int ret;

  if (pbl_shell_strtol(argv[1], &db) < 0) {
    pbl_shell_error(sh, "not a gain: %s", argv[1]);
    return -EINVAL;
  }
  if (config == nullptr) {
    return -ENODEV;
  }

  ret = pbl_audio_set_gain(mic ? config->mic : config->speaker,
                           mic ? PBL_AUDIO_CAPTURE : PBL_AUDIO_PLAYBACK, (int32_t)db * 1000);
  if (ret != 0) {
    pbl_shell_error(sh, "setting the gain failed (%d)", ret);
  }

  return ret;
}

static const struct pbl_shell_cmd s_gain_cmds[] = {
  PBL_SHELL_CMD_ARG(mic, nullptr, "Microphone gain: mic <dB>", prv_cmd_gain, 2, 0),
  PBL_SHELL_CMD_ARG(speaker, nullptr, "Speaker gain: speaker <dB>", prv_cmd_gain, 2, 0),
  PBL_SHELL_SUBCMD_SET_END,
};

static int prv_cmd_keep(const struct pbl_shell *sh, size_t argc, char **argv) {
  atomic_store(&s_dump_source, DUMP_NONE);
  atomic_store(&s_dump_len, 0U);
  atomic_store(&s_dump_source, strcmp(argv[0], "mic") == 0 ? DUMP_MIC : DUMP_RECEIVED);

  return 0;
}

static int prv_cmd_dump(const struct pbl_shell *sh, size_t argc, char **argv) {
  char line[DUMP_LINE * 4U + 1U];

  if (atomic_load(&s_dump_source) != DUMP_NONE || atomic_load(&s_dump_len) != DUMP_FRAMES) {
    pbl_shell_error(sh, "nothing kept");
    return -ENOENT;
  }

  for (size_t i = 0U; i < DUMP_FRAMES; i += DUMP_LINE) {
    for (size_t j = 0U; j < DUMP_LINE; j++) {
      snprintf(&line[j * 4U], 5U, "%04x", (uint16_t)s_dump[i + j]);
    }
    pbl_shell_print(sh, "pcm %s", line);
  }

  return 0;
}

static const struct pbl_shell_cmd s_keep_cmds[] = {
  PBL_SHELL_CMD(mic, nullptr, "Keep what the microphone captures", prv_cmd_keep),
  PBL_SHELL_CMD(received, nullptr, "Keep what the peer sends", prv_cmd_keep),
  PBL_SHELL_SUBCMD_SET_END,
};

#ifdef CONFIG_BT_HANDSFREE_AEC
static int prv_cmd_echo(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_bt_handsfree_set_aec(strcmp(argv[0], "on") == 0);

  return 0;
}

static const struct pbl_shell_cmd s_echo_cmds[] = {
  PBL_SHELL_CMD(off, nullptr, "Send the microphone as it is", prv_cmd_echo),
  PBL_SHELL_CMD(on, nullptr, "Take the speaker out of the microphone", prv_cmd_echo),
  PBL_SHELL_SUBCMD_SET_END,
};
#endif

static const struct pbl_shell_cmd s_audio_cmds[] = {
  PBL_SHELL_CMD_ARG(off, nullptr, "Give the audio back to the peer: off [address]", prv_cmd_audio,
                    1, 1),
  PBL_SHELL_CMD_ARG(on, nullptr, "Take the audio of the call: on [address]", prv_cmd_audio, 1, 1),
  PBL_SHELL_SUBCMD_SET_END,
};

static int prv_cmd_status(const struct pbl_shell *sh, size_t argc, char **argv) {
  static const char *const calls[] = {
    [PBL_BT_HANDSFREE_CALL_IDLE] = "no call",
    [PBL_BT_HANDSFREE_CALL_INCOMING] = "incoming call",
    [PBL_BT_HANDSFREE_CALL_OUTGOING] = "outgoing call",
    [PBL_BT_HANDSFREE_CALL_ACTIVE] = "call in course",
  };
  struct pbl_bt_handsfree_status status;
  uint8_t bytes[PBL_BT_LINK_ADDR_LEN];
  const uint8_t *addr;
  int ret = prv_peer(sh, argc, argv, 1U, bytes, &addr);

  if (ret != 0) {
    return ret;
  }

  ret = pbl_bt_handsfree_get_status(addr, &status);
  if (ret != 0) {
    pbl_shell_error(sh, "no such peer");
    return ret;
  }

  if (status.link) {
    pbl_shell_print(sh, "peer %02x:%02x:%02x:%02x:%02x:%02x", status.addr[5], status.addr[4],
                    status.addr[3], status.addr[2], status.addr[1], status.addr[0]);
  }
  pbl_shell_print(sh, "classic %s, hands-free %s, audio %s, %s",
                  status.link ? "connected" : "disconnected",
                  status.service ? "connected" : "disconnected",
                  status.audio ? "connected" : "disconnected", calls[status.call]);
#ifdef CONFIG_BT_HANDSFREE_PLC
  pbl_shell_print(sh,
                  "audio: %u packets received (%u bad, %u concealed), %u sent, %u underruns, "
                  "%u overruns, %u gaps",
                  status.stats.rx_packets, status.stats.rx_bad, status.stats.rx_concealed,
                  status.stats.tx_packets, status.stats.underruns, status.stats.overruns,
                  status.stats.tx_gaps);
#else
  pbl_shell_print(sh,
                  "audio: %u packets received (%u bad), %u sent, %u underruns, %u overruns, "
                  "%u gaps",
                  status.stats.rx_packets, status.stats.rx_bad, status.stats.tx_packets,
                  status.stats.underruns, status.stats.overruns, status.stats.tx_gaps);
#endif
#ifdef CONFIG_BT_HANDSFREE_AEC
  pbl_shell_print(sh, "echo: canceller %s, %d dB taken out (%d dB by the filter), %u samples late",
                  status.aec ? "on" : "off", status.aec_attenuation_db,
                  status.aec_filter_attenuation_db, status.aec_delay);
#endif
  pbl_shell_print(sh, "gains: speaker %u, microphone %u; in-band ring %s", status.volume,
                  status.mic_gain, status.inband_ring ? "on" : "off");
#ifdef CONFIG_BT_PHONEBOOK
  struct pbl_bt_phonebook_status phonebook;

  pbl_bt_phonebook_get_status(&phonebook);
  pbl_shell_print(sh, "contacts: phone book %s, %u numbers kept",
                  phonebook.connected ? "connected" : "disconnected", phonebook.numbers);
#endif

  return 0;
}

static const struct pbl_shell_cmd s_hfp_cmds[] = {
  PBL_SHELL_CMD_ARG(answer, nullptr, "Answer the incoming call: answer [address]", prv_cmd_answer,
                    1, 1),
  PBL_SHELL_CMD(audio, s_audio_cmds, "Move the audio of the call", nullptr),
  PBL_SHELL_CMD_ARG(beep, nullptr, "Play a tone on the speaker: beep <Hz>, 0 to stop", prv_cmd_tone,
                    2, 0),
  PBL_SHELL_CMD_ARG(dial, nullptr, "Place a call: dial <number> [address]", prv_cmd_dial, 2, 1),
  PBL_SHELL_CMD(dump, nullptr, "Print the half second of call audio kept", prv_cmd_dump),
#ifdef CONFIG_BT_HANDSFREE_AEC
  PBL_SHELL_CMD(echo, s_echo_cmds, "Turn the echo canceller on or off", nullptr),
#endif
  PBL_SHELL_CMD(gain, s_gain_cmds, "Set a gain", nullptr),
  PBL_SHELL_CMD_ARG(hangup, nullptr, "Reject or end the call: hangup [address]", prv_cmd_hangup, 1,
                    1),
  PBL_SHELL_CMD(keep, s_keep_cmds, "Keep half a second of call audio", nullptr),
  PBL_SHELL_CMD_ARG(mic, nullptr, "Set the microphone gain: mic <0-15>", prv_cmd_mic, 2, 0),
  PBL_SHELL_CMD_ARG(status, nullptr,
                    "Show the connections and the audio counters: status [address]", prv_cmd_status,
                    1, 1),
  PBL_SHELL_CMD_ARG(tone, nullptr, "Send a tone for the microphone: tone <Hz>, 0 to stop",
                    prv_cmd_tone, 2, 0),
  PBL_SHELL_CMD_ARG(volume, nullptr, "Set the speaker gain: volume <0-15>", prv_cmd_volume, 2, 0),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_ADD(sub_bt, hfp, s_hfp_cmds, "Hands-free calls", nullptr, 0, 0);
