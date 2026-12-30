/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/handsfree/handsfree_priv.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/handsfree.h>
#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>

#include <host/ble_br_gap.h>
#include <host/ble_br_hfp_hf.h>
#include <host/ble_hs.h>
#include <pbl_test.h>
#include <syscfg/syscfg.h>

/* The host has two hands-free services here */
static_assert(MYNEWT_VAL(BLE_BREDR_HFP_HF_MAX_CONNECTIONS) == 2, "services");

#define HANDLE_A 0x0010
#define HANDLE_B 0x0011
#define HANDLE_C 0x0012

static const uint8_t s_a[PBL_BT_LINK_ADDR_LEN] = {1, 1, 1, 1, 1, 1};
static const uint8_t s_b[PBL_BT_LINK_ADDR_LEN] = {2, 2, 2, 2, 2, 2};
static const uint8_t s_c[PBL_BT_LINK_ADDR_LEN] = {3, 3, 3, 3, 3, 3};

/* The host: it tells which link each call was for */

static ble_br_hfp_hf_event_fn *s_hfp_fn;
static int s_connect_rc;
static uint16_t s_connected[4];
static unsigned int s_connects;
static uint16_t s_commanded;
static const char *s_command;
static int s_command_rc;
static uint16_t s_gain_handle;
static uint8_t s_host_volume;
static uint8_t s_host_mic_gain;
static int s_nrec_rc;
static unsigned int s_nrecs;

/* The host runs what it is asked to in place: the tests are its thread */
int ble_br_gap_call(ble_br_gap_call_fn *fn, void *arg) {
  return fn(arg);
}

int ble_br_hfp_hf_init(ble_br_hfp_hf_event_fn *cb, void *cb_arg) {
  s_hfp_fn = cb;
  return 0;
}

int ble_br_hfp_hf_connect(uint16_t conn_handle) {
  pbl_test_assert(s_connects < 4U);
  s_connected[s_connects++] = conn_handle;
  return s_connect_rc;
}

static int prv_command(uint16_t conn_handle, const char *command) {
  pbl_test_assert(conn_handle != BLE_HS_CONN_HANDLE_NONE);
  s_commanded = conn_handle;
  s_command = command;
  return s_command_rc;
}

int ble_br_hfp_hf_answer(uint16_t conn_handle) {
  return prv_command(conn_handle, "answer");
}

int ble_br_hfp_hf_hangup(uint16_t conn_handle) {
  return prv_command(conn_handle, "hangup");
}

int ble_br_hfp_hf_dial(uint16_t conn_handle, const char *number) {
  return prv_command(conn_handle, "dial");
}

int ble_br_hfp_hf_set_volume(uint16_t conn_handle, uint8_t gain) {
  s_gain_handle = conn_handle;
  s_host_volume = gain;
  return s_command_rc;
}

int ble_br_hfp_hf_set_mic_gain(uint16_t conn_handle, uint8_t gain) {
  s_gain_handle = conn_handle;
  s_host_mic_gain = gain;
  return s_command_rc;
}

int ble_br_hfp_hf_nrec_disable(uint16_t conn_handle) {
  s_nrecs++;
  return s_nrec_rc;
}

int ble_br_hfp_hf_audio_connect(uint16_t conn_handle) {
  return prv_command(conn_handle, "audio on");
}

int ble_br_hfp_hf_audio_disconnect(uint16_t conn_handle) {
  return prv_command(conn_handle, "audio off");
}

/* The link */

static struct pbl_bt_link_listener *s_listener;
static const uint8_t *s_ready;
static const uint8_t *s_failed;
static const uint8_t *s_busy;
static int s_busy_count;

void pbl_bt_link_listener_register(struct pbl_bt_link_listener *listener) {
  s_listener = listener;
}

void pbl_bt_link_client_ready(const uint8_t *addr) {
  s_ready = addr;
}

void pbl_bt_link_client_failed(const uint8_t *addr) {
  s_failed = addr;
}

void pbl_bt_link_set_busy(const uint8_t *addr, bool busy) {
  s_busy = busy ? addr : nullptr;
  s_busy_count += busy ? 1 : -1;
}

/* The phone book */

static struct pbl_bt_phonebook_listener *s_phonebook_listener;
static int s_pauses;
static int s_lookup_ret;
static const char *s_lookup_name;
static unsigned int s_lookups;
static uint8_t s_lookup_addr[PBL_BT_LINK_ADDR_LEN];
static char s_lookup_number[PBL_BT_HANDSFREE_NUMBER_MAX + 1U];

void pbl_bt_phonebook_listener_register(struct pbl_bt_phonebook_listener *listener) {
  s_phonebook_listener = listener;
}

void pbl_bt_phonebook_pause(bool pause) {
  s_pauses += pause ? 1 : -1;
}

int pbl_bt_phonebook_lookup(const uint8_t *addr, const char *number, char *name, size_t len,
                            bool search) {
  pbl_test_assert(addr != nullptr);
  pbl_test_assert(search);
  pbl_test_assert_eq(len, PBL_BT_PHONEBOOK_NAME_MAX + 1U);
  memcpy(s_lookup_addr, addr, sizeof(s_lookup_addr));
  snprintf(s_lookup_number, sizeof(s_lookup_number), "%s", number);
  s_lookups++;
  if (s_lookup_ret == 0) {
    snprintf(name, len, "%s", s_lookup_name);
  }

  return s_lookup_ret;
}

static void prv_looked_up(const uint8_t *addr, const char *number, const char *name) {
  const struct pbl_bt_phonebook_event event = {
    .type = PBL_BT_PHONEBOOK_EVENT_LOOKUP,
    .lookup = {.addr = addr, .number = number, .name = name},
  };

  s_phonebook_listener->fn(&event, s_phonebook_listener->arg);
}

/* The audio */

static bool s_streams;
static int s_start_ret;
static bool s_aec;
static uint8_t s_volume;
static uint8_t s_mic_gain;

int pbl_bt_handsfree__audio_init(const struct pbl_bt_handsfree_config *config) {
  return 0;
}

int pbl_bt_handsfree__audio_start(bool wideband) {
  s_streams = s_start_ret == 0;
  return s_start_ret;
}

void pbl_bt_handsfree__audio_stop(void) {
  s_streams = false;
}

void pbl_bt_handsfree__audio_set_volume(uint8_t gain) {
  s_volume = gain;
}

void pbl_bt_handsfree__audio_set_mic_gain(uint8_t gain) {
  s_mic_gain = gain;
}

void pbl_bt_handsfree__audio_set_aec(bool on) {
  s_aec = on;
}

bool pbl_bt_handsfree__audio_get_aec(void) {
  return s_aec;
}

void pbl_bt_handsfree__audio_get_status(struct pbl_bt_handsfree_status *status) {
}

/* The application: it keeps the last event, the peer of each, and how many of each kind came */

static struct pbl_bt_handsfree_event s_event;
static uint8_t s_event_addr[PBL_BT_LINK_ADDR_LEN];
static char s_event_name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];
static unsigned int s_events;
static unsigned int s_events_of[PBL_BT_HANDSFREE_EVENT_COMMAND + 1];
/* Whether it gives back the audio it is told of */
static bool s_refuse;

static void prv_event(const struct pbl_bt_handsfree_event *event, void *arg) {
  const bool caller = event->type == PBL_BT_HANDSFREE_EVENT_CALLER ||
                      event->type == PBL_BT_HANDSFREE_EVENT_CALLER_NAME;

  s_event = *event;
  memcpy(s_event_addr, event->addr, sizeof(s_event_addr));
  snprintf(s_event_name, sizeof(s_event_name), "%s",
           caller && event->caller.name != nullptr ? event->caller.name : "");
  s_events++;
  s_events_of[event->type]++;

  if (s_refuse && event->type == PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED) {
    pbl_test_assert_eq(pbl_bt_handsfree_set_audio(event->addr, false), 0);
  }
}

static void prv_link(enum pbl_bt_link_event_type type, uint16_t handle, const uint8_t *addr) {
  const struct pbl_bt_link_event event = {.type = type, .addr = addr, .conn_handle = handle};

  s_listener->fn(&event, s_listener->arg);
}

static void prv_hfp(uint8_t type, uint16_t handle) {
  const struct ble_br_hfp_hf_event event = {.type = type, .conn_handle = handle};

  s_hfp_fn(&event, nullptr);
}

static void prv_indicator(uint16_t handle, uint8_t id, uint8_t value) {
  const struct ble_br_hfp_hf_event event = {
    .type = BLE_BR_HFP_HF_EVENT_INDICATOR,
    .conn_handle = handle,
    .indicator = {.id = id, .value = value},
  };

  s_hfp_fn(&event, nullptr);
}

static void prv_clip(uint16_t handle, const char *number, uint8_t type) {
  struct ble_br_hfp_hf_event event = {
    .type = BLE_BR_HFP_HF_EVENT_CLIP,
    .conn_handle = handle,
    .clip = {.type = type},
  };

  snprintf(event.clip.number, sizeof(event.clip.number), "%s", number);
  s_hfp_fn(&event, nullptr);
}

static void prv_command_done(uint16_t handle, int status, bool has_reason, uint16_t reason) {
  const struct ble_br_hfp_hf_event event = {
    .type = BLE_BR_HFP_HF_EVENT_CMD_COMPLETE,
    .conn_handle = handle,
    .cmd_complete = {.status = status, .has_cme_error = has_reason, .cme_error = reason},
  };

  s_hfp_fn(&event, nullptr);
}

static void prv_audio(uint16_t handle, bool on) {
  const struct ble_br_hfp_hf_event event = {
    .type = on ? BLE_BR_HFP_HF_EVENT_AUDIO_CONNECT : BLE_BR_HFP_HF_EVENT_AUDIO_DISCONNECT,
    .conn_handle = handle,
    .audio_connect = {
      .sco_handle = 0x0101,
      .codec = BLE_BR_HFP_HF_CODEC_CVSD,
      .air_mode = BLE_BR_HFP_HF_AIR_MODE_CVSD,
      .rx_pkt_len = 60,
      .tx_pkt_len = 60
    },
  };

  s_hfp_fn(&event, nullptr);
}

/* A peer connects, and so does its hands-free service */
static void prv_serve(uint16_t handle, const uint8_t *addr) {
  prv_link(PBL_BT_LINK_EVENT_UP, handle, addr);
  prv_link(PBL_BT_LINK_EVENT_SERVICES, handle, addr);
  prv_hfp(BLE_BR_HFP_HF_EVENT_CONNECT, handle);
}

static void prv_leave(uint16_t handle, const uint8_t *addr) {
  prv_hfp(BLE_BR_HFP_HF_EVENT_DISCONNECT, handle);
  prv_link(PBL_BT_LINK_EVENT_DOWN, handle, addr);
}

static uint16_t prv_commanded(void) {
  pbl_test_assert_eq(pbl_bt_handsfree_hangup(nullptr), 0);
  return s_commanded;
}

PBL_TEST_SETUP(handsfree) {
  static const struct pbl_bt_handsfree_config config = {0};

  s_connect_rc = 0;
  s_connects = 0U;
  s_commanded = BLE_HS_CONN_HANDLE_NONE;
  s_command = "";
  s_command_rc = 0;
  s_gain_handle = BLE_HS_CONN_HANDLE_NONE;
  s_nrec_rc = 0;
  s_nrecs = 0U;
  s_ready = nullptr;
  s_failed = nullptr;
  s_busy = nullptr;
  s_busy_count = 0;
  s_pauses = 0;
  s_lookup_ret = -ENOENT;
  s_lookup_name = "";
  s_lookups = 0U;
  s_streams = false;
  s_start_ret = 0;
  s_aec = false;
  s_events = 0U;
  memset(s_events_of, 0, sizeof(s_events_of));
  s_refuse = false;

  pbl_test_assert_eq(pbl_bt_handsfree_init(&config, prv_event, nullptr), 0);
  pbl_test_assert_eq(pbl_bt_handsfree_set_volume(PBL_BT_HANDSFREE_VOLUME_MAX), 0);
  pbl_test_assert_eq(pbl_bt_handsfree_set_mic_gain(PBL_BT_HANDSFREE_VOLUME_MAX), 0);
}

PBL_TEST_TEARDOWN(handsfree) {
}

PBL_TEST(handsfree, service_of_a_peer) {
  struct pbl_bt_handsfree_status status;

  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), -ENOTCONN);

  prv_link(PBL_BT_LINK_EVENT_UP, HANDLE_A, s_a);
  prv_link(PBL_BT_LINK_EVENT_SERVICES, HANDLE_A, s_a);
  pbl_test_assert_eq(s_connects, 1);
  pbl_test_assert_eq(s_connected[0], HANDLE_A);

  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(status.link);
  pbl_test_assert(!status.service);
  pbl_test_assert_mem_eq(status.addr, s_a, sizeof(s_a));

  prv_hfp(BLE_BR_HFP_HF_EVENT_CONNECT, HANDLE_A);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
  pbl_test_assert_mem_eq(s_event_addr, s_a, sizeof(s_a));
  pbl_test_assert(s_ready == s_event.addr);

  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(status.service);

  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_A);

  /* Asked again, the service that is connected stays */
  prv_link(PBL_BT_LINK_EVENT_SERVICES, HANDLE_A, s_a);
  pbl_test_assert_eq(s_connects, 1);

  prv_leave(HANDLE_A, s_a);
  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.link);
  pbl_test_assert(!status.service);
}

PBL_TEST(handsfree, service_that_fails) {
  prv_link(PBL_BT_LINK_EVENT_UP, HANDLE_A, s_a);

  s_connect_rc = BLE_HS_ENOMEM;
  prv_link(PBL_BT_LINK_EVENT_SERVICES, HANDLE_A, s_a);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED);
  pbl_test_assert_eq(s_event.status, BLE_HS_ENOMEM);
  pbl_test_assert_mem_eq(s_failed, s_a, sizeof(s_a));

  s_connect_rc = 0;
  s_failed = nullptr;
  prv_link(PBL_BT_LINK_EVENT_SERVICES, HANDLE_A, s_a);
  pbl_test_assert_eq(s_connects, 2);

  const struct ble_br_hfp_hf_event event = {
    .type = BLE_BR_HFP_HF_EVENT_CONNECT,
    .conn_handle = HANDLE_A,
    .connect = {.status = BLE_HS_ETIMEOUT},
  };
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED);
  pbl_test_assert_eq(s_event.status, BLE_HS_ETIMEOUT);
  pbl_test_assert_mem_eq(s_failed, s_a, sizeof(s_a));
}

PBL_TEST(handsfree, events_tell_their_peer) {
  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);
  pbl_test_assert_eq(s_connects, 2);
  pbl_test_assert_mem_eq(s_event_addr, s_b, sizeof(s_b));

  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_SIGNAL, 3);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_INDICATOR);
  pbl_test_assert_mem_eq(s_event_addr, s_a, sizeof(s_a));

  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 1);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_CALL);
  pbl_test_assert_eq(s_event.call.state, PBL_BT_HANDSFREE_CALL_INCOMING);
  pbl_test_assert_mem_eq(s_event_addr, s_b, sizeof(s_b));

  prv_hfp(BLE_BR_HFP_HF_EVENT_RING, HANDLE_B);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_RING);
  pbl_test_assert_mem_eq(s_event_addr, s_b, sizeof(s_b));
}

PBL_TEST(handsfree, commands_follow_the_call) {
  struct pbl_bt_handsfree_status status;

  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);

  /* Without a call, the first whose service connected */
  pbl_test_assert_eq(prv_commanded(), HANDLE_A);

  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 1);
  pbl_test_assert_eq(prv_commanded(), HANDLE_B);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert_eq(status.call, PBL_BT_HANDSFREE_CALL_INCOMING);
  pbl_test_assert_mem_eq(status.addr, s_b, sizeof(s_b));

  /* A call of the other peer waits for this one to end */
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALLSETUP, 1);
  pbl_test_assert_eq(prv_commanded(), HANDLE_B);

  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALL, 1);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 0);
  pbl_test_assert_eq(prv_commanded(), HANDLE_B);

  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALL, 0);
  pbl_test_assert_eq(prv_commanded(), HANDLE_A);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert_eq(status.call, PBL_BT_HANDSFREE_CALL_INCOMING);

  /* They stay with the peer they went to once its call is over */
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALLSETUP, 0);
  pbl_test_assert_eq(prv_commanded(), HANDLE_A);
}

PBL_TEST(handsfree, commands_follow_the_audio) {
  struct pbl_bt_handsfree_status status;

  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);

  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALL, 1);
  pbl_test_assert_eq(prv_commanded(), HANDLE_A);

  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALL, 1);
  prv_audio(HANDLE_B, true);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED);
  pbl_test_assert_mem_eq(s_event_addr, s_b, sizeof(s_b));
  pbl_test_assert(s_streams);
  pbl_test_assert_mem_eq(s_busy, s_b, sizeof(s_b));
  pbl_test_assert_eq(prv_commanded(), HANDLE_B);

  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(status.audio);
  pbl_test_assert_mem_eq(status.addr, s_b, sizeof(s_b));

  pbl_test_assert_eq(pbl_bt_handsfree_set_audio(nullptr, false), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_B);

  prv_audio(HANDLE_B, false);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert(!s_streams);
  pbl_test_assert(s_busy == nullptr);
  pbl_test_assert_eq(prv_commanded(), HANDLE_B);

  /* The peer that leaves gives them back to the one with a call */
  prv_leave(HANDLE_B, s_b);
  pbl_test_assert_eq(prv_commanded(), HANDLE_A);
}

PBL_TEST(handsfree, peer_beyond_the_services) {
  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);

  prv_link(PBL_BT_LINK_EVENT_UP, HANDLE_C, s_c);
  prv_link(PBL_BT_LINK_EVENT_SERVICES, HANDLE_C, s_c);
  pbl_test_assert_eq(s_connects, 2);
  pbl_test_assert_mem_eq(s_failed, s_c, sizeof(s_c));

  /* What the host tells of it is left out */
  s_events = 0U;
  prv_hfp(BLE_BR_HFP_HF_EVENT_RING, HANDLE_C);
  pbl_test_assert_eq(s_events, 0);
  prv_link(PBL_BT_LINK_EVENT_DOWN, HANDLE_C, s_c);

  /* A peer that leaves makes room */
  prv_leave(HANDLE_A, s_a);
  prv_serve(HANDLE_C, s_c);
  pbl_test_assert_eq(s_connects, 3);
  pbl_test_assert_eq(s_connected[2], HANDLE_C);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
  pbl_test_assert_mem_eq(s_event_addr, s_c, sizeof(s_c));
}

PBL_TEST(handsfree, commands_for_a_peer) {
  struct pbl_bt_handsfree_status status;

  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);

  /* A call that is taken on the first peer itself, while the second one rings */
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALL, 1);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 1);

  /* Without a peer: the call that rings is the one to answer, the rest goes as before */
  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_B);
  pbl_test_assert_str_eq(s_command, "answer");
  pbl_test_assert_eq(pbl_bt_handsfree_hangup(nullptr), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_A);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert_mem_eq(status.addr, s_a, sizeof(s_a));
  pbl_test_assert_eq(status.call, PBL_BT_HANDSFREE_CALL_ACTIVE);

  /* With one */
  pbl_test_assert_eq(pbl_bt_handsfree_hangup(s_b), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_B);
  pbl_test_assert_str_eq(s_command, "hangup");
  pbl_test_assert_eq(pbl_bt_handsfree_answer(s_a), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_A);
  pbl_test_assert_eq(pbl_bt_handsfree_dial(s_b, "5550100"), -EBUSY);
  pbl_test_assert_eq(pbl_bt_handsfree_set_audio(s_b, true), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_B);
  pbl_test_assert_str_eq(s_command, "audio on");
  pbl_test_assert_eq(pbl_bt_handsfree_set_audio(s_a, false), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_A);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(s_b, &status), 0);
  pbl_test_assert_mem_eq(status.addr, s_b, sizeof(s_b));
  pbl_test_assert_eq(status.call, PBL_BT_HANDSFREE_CALL_INCOMING);
  pbl_test_assert(!status.audio);

  /* The audio is that of one of them */
  prv_audio(HANDLE_B, true);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(s_b, &status), 0);
  pbl_test_assert(status.audio);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(s_a, &status), 0);
  pbl_test_assert(!status.audio);
  pbl_test_assert(status.service);

  /* A peer there is none of */
  s_commanded = BLE_HS_CONN_HANDLE_NONE;
  pbl_test_assert_eq(pbl_bt_handsfree_answer(s_c), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_handsfree_hangup(s_c), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_handsfree_dial(s_c, "112"), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_handsfree_set_audio(s_c, true), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(s_c, &status), -ENOENT);
  pbl_test_assert_eq(s_commanded, BLE_HS_CONN_HANDLE_NONE);
}

PBL_TEST(handsfree, what_the_host_refuses) {
  static const struct {
    int rc;
    int ret;
  } codes[] = {
    {BLE_HS_ENOTCONN, -ENOTCONN}, {BLE_HS_EINVAL, -EINVAL}, {BLE_HS_EBUSY, -EBUSY},
    {BLE_HS_EALREADY, -EALREADY}, {BLE_HS_ENOMEM, -EIO},    {BLE_HS_EUNKNOWN, -EIO},
  };

  prv_serve(HANDLE_A, s_a);

  for (size_t i = 0U; i < sizeof(codes) / sizeof(codes[0]); i++) {
    s_command_rc = codes[i].rc;
    pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), codes[i].ret);
    pbl_test_assert_eq(pbl_bt_handsfree_hangup(nullptr), codes[i].ret);
    pbl_test_assert_eq(pbl_bt_handsfree_dial(nullptr, "112"), codes[i].ret);
    pbl_test_assert_eq(pbl_bt_handsfree_set_audio(nullptr, true), codes[i].ret);
    pbl_test_assert_eq(pbl_bt_handsfree_set_audio(nullptr, false), codes[i].ret);
    pbl_test_assert_eq(pbl_bt_handsfree_set_volume(3U), codes[i].ret);
    pbl_test_assert_eq(pbl_bt_handsfree_set_mic_gain(3U), codes[i].ret);
  }

  /* None of them is one the peer answers */
  s_command_rc = 0;
  s_events = 0U;
  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), 0);
  prv_command_done(HANDLE_A, 0, false, 0U);
  pbl_test_assert_eq(s_events, 1);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_COMMAND);
}

PBL_TEST(handsfree, what_became_of_a_command) {
  prv_serve(HANDLE_A, s_a);

  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), 0);
  prv_command_done(HANDLE_A, 0, false, 0U);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_COMMAND);
  pbl_test_assert_mem_eq(s_event_addr, s_a, sizeof(s_a));
  pbl_test_assert_eq(s_event.command.result, PBL_BT_HANDSFREE_RESULT_ACCEPTED);
  pbl_test_assert_eq(s_event.command.status, 0);

  pbl_test_assert_eq(pbl_bt_handsfree_dial(nullptr, "112"), 0);
  prv_command_done(HANDLE_A, BLE_HS_EREJECT, true, 30U);
  pbl_test_assert_eq(s_event.command.result, PBL_BT_HANDSFREE_RESULT_REJECTED);
  pbl_test_assert_eq(s_event.command.status, BLE_HS_EREJECT);
  pbl_test_assert(s_event.command.has_reason);
  pbl_test_assert_eq(s_event.command.reason, 30);

  pbl_test_assert_eq(pbl_bt_handsfree_hangup(nullptr), 0);
  prv_command_done(HANDLE_A, BLE_HS_EREJECT, false, 0U);
  pbl_test_assert_eq(s_event.command.result, PBL_BT_HANDSFREE_RESULT_REJECTED);
  pbl_test_assert(!s_event.command.has_reason);

  pbl_test_assert_eq(pbl_bt_handsfree_hangup(nullptr), 0);
  prv_command_done(HANDLE_A, BLE_HS_ETIMEOUT, false, 0U);
  pbl_test_assert_eq(s_event.command.result, PBL_BT_HANDSFREE_RESULT_TIMED_OUT);

  pbl_test_assert_eq(pbl_bt_handsfree_hangup(nullptr), 0);
  prv_command_done(HANDLE_A, BLE_HS_ENOTCONN, false, 0U);
  pbl_test_assert_eq(s_event.command.result, PBL_BT_HANDSFREE_RESULT_FAILED);
  pbl_test_assert_eq(s_event.command.status, BLE_HS_ENOTCONN);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_COMMAND], 5);
}

PBL_TEST(handsfree, the_peer_is_told_not_to_cancel_echo_and_the_application_not_how_it_went) {
  s_aec = true;
  prv_serve(HANDLE_A, s_a);
  pbl_test_assert_eq(s_nrecs, 1);

  /* A command of the application right behind it: its result is the second one */
  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), 0);
  prv_command_done(HANDLE_A, BLE_HS_EREJECT, false, 0U);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_COMMAND], 0);
  prv_command_done(HANDLE_A, 0, false, 0U);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_COMMAND], 1);
  pbl_test_assert_eq(s_event.command.result, PBL_BT_HANDSFREE_RESULT_ACCEPTED);

  /* What was not answered when the service went is not waited for over the next one */
  prv_hfp(BLE_BR_HFP_HF_EVENT_DISCONNECT, HANDLE_A);
  s_nrec_rc = BLE_HS_ENOTSUP;
  prv_hfp(BLE_BR_HFP_HF_EVENT_CONNECT, HANDLE_A);
  pbl_test_assert_eq(s_nrecs, 2);
  pbl_test_assert_eq(pbl_bt_handsfree_answer(nullptr), 0);
  prv_command_done(HANDLE_A, 0, false, 0U);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_COMMAND], 2);

  /* Nor is a peer told while the echo is not cancelled here */
  pbl_bt_handsfree_set_aec(false);
  prv_serve(HANDLE_B, s_b);
  pbl_test_assert_eq(s_nrecs, 2);
}

PBL_TEST(handsfree, volume_and_microphone_gain) {
  struct pbl_bt_handsfree_status status;
  struct ble_br_hfp_hf_event event = {.conn_handle = HANDLE_A};

  pbl_test_assert_eq(pbl_bt_handsfree_set_volume(PBL_BT_HANDSFREE_VOLUME_MAX + 1U), -EINVAL);
  pbl_test_assert_eq(pbl_bt_handsfree_set_mic_gain(PBL_BT_HANDSFREE_VOLUME_MAX + 1U), -EINVAL);

  /* Without a peer they are kept, and told to the one that connects */
  pbl_test_assert_eq(pbl_bt_handsfree_set_volume(9U), 0);
  pbl_test_assert_eq(pbl_bt_handsfree_set_mic_gain(4U), 0);
  pbl_test_assert_eq(s_gain_handle, BLE_HS_CONN_HANDLE_NONE);
  pbl_test_assert_eq(s_volume, 9);
  pbl_test_assert_eq(s_mic_gain, 4);
  s_host_volume = 0U;
  s_host_mic_gain = 0U;
  prv_serve(HANDLE_A, s_a);
  pbl_test_assert_eq(s_gain_handle, HANDLE_A);
  pbl_test_assert_eq(s_host_volume, 9);
  pbl_test_assert_eq(s_host_mic_gain, 4);

  /* With one, it is told at once and answers */
  pbl_test_assert_eq(pbl_bt_handsfree_set_volume(10U), 0);
  pbl_test_assert_eq(s_host_volume, 10);
  pbl_test_assert_eq(s_volume, 10);
  pbl_test_assert_eq(pbl_bt_handsfree_set_mic_gain(5U), 0);
  pbl_test_assert_eq(s_host_mic_gain, 5);
  pbl_test_assert_eq(s_mic_gain, 5);
  prv_command_done(HANDLE_A, 0, false, 0U);
  prv_command_done(HANDLE_A, 0, false, 0U);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_COMMAND], 2);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert_eq(status.volume, 10);
  pbl_test_assert_eq(status.mic_gain, 5);

  /* The peer sets them */
  event.type = BLE_BR_HFP_HF_EVENT_VOLUME;
  event.volume.gain = 2U;
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_VOLUME);
  pbl_test_assert_eq(s_event.volume.gain, 2);
  pbl_test_assert_eq(s_volume, 2);
  event.type = BLE_BR_HFP_HF_EVENT_MIC_GAIN;
  event.mic_gain.gain = 1U;
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_MIC_GAIN);
  pbl_test_assert_eq(s_event.mic_gain.gain, 1);
  pbl_test_assert_eq(s_mic_gain, 1);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert_eq(status.volume, 2);
  pbl_test_assert_eq(status.mic_gain, 1);
}

PBL_TEST(handsfree, who_calls) {
  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 1);

  /* The copy has the name: it is looked up among the contacts of the peer that rings, once */
  s_lookup_ret = 0;
  s_lookup_name = "Ann Lee";
  prv_clip(HANDLE_B, "+34600111222", PBL_BT_HANDSFREE_NUMBER_TYPE_INTERNATIONAL);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_CALLER);
  pbl_test_assert_mem_eq(s_event_addr, s_b, sizeof(s_b));
  pbl_test_assert_str_eq(s_event.caller.number, "+34600111222");
  pbl_test_assert_eq(s_event.caller.type, PBL_BT_HANDSFREE_NUMBER_TYPE_INTERNATIONAL);
  pbl_test_assert_str_eq(s_event_name, "Ann Lee");
  pbl_test_assert(!s_event.caller.repeated);
  pbl_test_assert_eq(s_lookups, 1);
  pbl_test_assert_mem_eq(s_lookup_addr, s_b, sizeof(s_b));
  pbl_test_assert_str_eq(s_lookup_number, "+34600111222");

  prv_clip(HANDLE_B, "+34600111222", PBL_BT_HANDSFREE_NUMBER_TYPE_INTERNATIONAL);
  pbl_test_assert(s_event.caller.repeated);
  pbl_test_assert_str_eq(s_event_name, "Ann Lee");
  pbl_test_assert_eq(s_lookups, 1);

  /* The state of the call tells the number from then on */
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALL, 1);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_CALL);
  pbl_test_assert_str_eq(s_event.call.number, "+34600111222");

  /* The next call is another one, also from the same number */
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 0);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALL, 0);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 1);
  pbl_test_assert_str_eq(s_event.call.number, "");
  s_lookup_ret = -ENOENT;
  prv_clip(HANDLE_B, "+34600111222", PBL_BT_HANDSFREE_NUMBER_TYPE_INTERNATIONAL);
  pbl_test_assert(!s_event.caller.repeated);
  pbl_test_assert_ptr_eq(s_event.caller.name, nullptr);
  pbl_test_assert_eq(s_lookups, 2);
}

PBL_TEST(handsfree, who_calls_told_by_the_peer_later) {
  prv_serve(HANDLE_A, s_a);
  prv_serve(HANDLE_B, s_b);
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALLSETUP, 1);

  s_lookup_ret = -EINPROGRESS;
  prv_clip(HANDLE_A, "555123", PBL_BT_HANDSFREE_NUMBER_TYPE_UNKNOWN);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_CALLER);
  pbl_test_assert_ptr_eq(s_event.caller.name, nullptr);

  /* Another number, a contact of another peer and no name at all are not about this call */
  prv_looked_up(s_a, "555124", "Bob");
  prv_looked_up(s_b, "555123", "Bob");
  prv_looked_up(s_a, "555123", nullptr);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_CALLER_NAME], 0);

  prv_looked_up(s_a, "555123", "John Doe");
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_CALLER_NAME);
  pbl_test_assert_mem_eq(s_event_addr, s_a, sizeof(s_a));
  pbl_test_assert_str_eq(s_event.caller.number, "555123");
  pbl_test_assert_str_eq(s_event_name, "John Doe");

  /* Which the next ring comes with */
  prv_clip(HANDLE_A, "555123", PBL_BT_HANDSFREE_NUMBER_TYPE_UNKNOWN);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_CALLER);
  pbl_test_assert(s_event.caller.repeated);
  pbl_test_assert_str_eq(s_event_name, "John Doe");
  pbl_test_assert_eq(s_lookups, 1);
}

PBL_TEST(handsfree, the_audio_holds_the_link_and_the_phone_book) {
  prv_serve(HANDLE_A, s_a);
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALL, 1);

  prv_audio(HANDLE_A, true);
  pbl_test_assert_eq(s_busy_count, 1);
  pbl_test_assert_eq(s_pauses, 1);
  pbl_test_assert(s_streams);

  prv_audio(HANDLE_A, false);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);
  pbl_test_assert(!s_streams);

  /* Also when the link goes with the audio still there */
  prv_audio(HANDLE_A, true);
  pbl_test_assert_eq(s_pauses, 1);
  prv_link(PBL_BT_LINK_EVENT_DOWN, HANDLE_A, s_a);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);
  pbl_test_assert(!s_streams);
}

PBL_TEST(handsfree, audio_that_cannot_be_had) {
  struct ble_br_hfp_hf_event event = {
    .type = BLE_BR_HFP_HF_EVENT_AUDIO_CONNECT,
    .conn_handle = HANDLE_A,
    .audio_connect = {.status = BLE_HS_ETIMEOUT},
  };
  struct pbl_bt_handsfree_status status;

  prv_serve(HANDLE_A, s_a);
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALL, 1);

  /* The connection */
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED);
  pbl_test_assert_eq(s_event.audio_failed.status, BLE_HS_ETIMEOUT);
  pbl_test_assert(!s_event.audio_failed.streams);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);

  /* Given back while it was set up: nothing to tell */
  s_events = 0U;
  event.audio_connect.status = BLE_HS_EDONE;
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_events, 0);

  /* In a form the device cannot carry: the peer gets it back, and nothing was held */
  event.audio_connect = (typeof(event.audio_connect)){
    .sco_handle = 0x0101,
    .codec = BLE_BR_HFP_HF_CODEC_MSBC,
    .air_mode = BLE_BR_HFP_HF_AIR_MODE_CVSD,
    .rx_pkt_len = 60,
    .tx_pkt_len = 60,
  };
  s_command = "";
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED);
  pbl_test_assert_eq(s_event.audio_failed.status, -ENOTSUP);
  pbl_test_assert_str_eq(s_command, "audio off");
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED], 0);

  /* Or in packets of two sizes */
  event.audio_connect.air_mode = BLE_BR_HFP_HF_AIR_MODE_TRANSPARENT;
  event.audio_connect.tx_pkt_len = 30;
  s_command = "";
  s_hfp_fn(&event, nullptr);
  pbl_test_assert_eq(s_event.audio_failed.status, -ENOTSUP);
  pbl_test_assert_str_eq(s_command, "audio off");

  /* The microphone and the speaker: the peer gets the audio back, and nothing stays held */
  s_start_ret = -EIO;
  s_command = "";
  prv_audio(HANDLE_A, true);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED], 1);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED);
  pbl_test_assert_eq(s_event.audio_failed.status, -EIO);
  pbl_test_assert(s_event.audio_failed.streams);
  pbl_test_assert_str_eq(s_command, "audio off");
  pbl_test_assert_eq(s_commanded, HANDLE_A);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);

  prv_audio(HANDLE_A, false);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.audio);

  /* The next call has its audio as any other */
  s_start_ret = 0;
  prv_audio(HANDLE_A, true);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED);
  pbl_test_assert_eq(s_busy_count, 1);
  pbl_test_assert_eq(s_pauses, 1);
  prv_audio(HANDLE_A, false);
}

PBL_TEST(handsfree, audio_that_is_refused) {
  struct pbl_bt_handsfree_status status;

  prv_serve(HANDLE_A, s_a);
  prv_indicator(HANDLE_A, BLE_BR_HFP_HF_IND_CALL, 1);

  /* Given back as it is told: neither stream starts, and nothing is held */
  s_refuse = true;
  prv_audio(HANDLE_A, true);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED], 1);
  pbl_test_assert_eq(s_events_of[PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED], 0);
  pbl_test_assert_str_eq(s_command, "audio off");
  pbl_test_assert_eq(s_commanded, HANDLE_A);
  pbl_test_assert(!s_streams);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);

  prv_audio(HANDLE_A, false);
  pbl_test_assert_eq(s_event.type, PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert_eq(s_busy_count, 0);
  pbl_test_assert_eq(s_pauses, 0);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.audio);

  /* Audio that is not refused is taken as any other */
  s_refuse = false;
  prv_audio(HANDLE_A, true);
  pbl_test_assert(s_streams);
  pbl_test_assert_eq(s_busy_count, 1);
  pbl_test_assert_eq(s_pauses, 1);
  prv_audio(HANDLE_A, false);
}

PBL_TEST(handsfree, dial_rechecks_idle_on_host) {
  struct pbl_bt_handsfree_status status;
  prv_serve(HANDLE_B, s_b);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert_eq(status.call, PBL_BT_HANDSFREE_CALL_IDLE);
  pbl_test_assert(status.can_dial);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 1);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.can_dial);
  pbl_test_assert_eq(pbl_bt_handsfree_dial(status.addr, "5550100"), -EBUSY);
  prv_indicator(HANDLE_B, BLE_BR_HFP_HF_IND_CALLSETUP, 0);
  pbl_test_assert_eq(pbl_bt_handsfree_dial(status.addr, "5550100"), 0);
  pbl_test_assert_eq(s_commanded, HANDLE_B);
  pbl_test_assert_str_eq(s_command, "dial");
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.can_dial);
  pbl_test_assert_eq(pbl_bt_handsfree_dial(status.addr, "5550100"), -EBUSY);
  prv_command_done(HANDLE_B, 0, false, 0U);
  pbl_test_assert_eq(pbl_bt_handsfree_get_status(nullptr, &status), 0);
  pbl_test_assert(status.can_dial);
}
