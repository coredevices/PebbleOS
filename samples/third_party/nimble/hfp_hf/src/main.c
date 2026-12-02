/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/handsfree.h>
#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/console/console.h>
#include <pbl/drivers/audio.h>
#include <pbl/drivers/power/charger.h>
#include <pbl/fs/fs.h>
#include <pbl/fs/pfs.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/shell/shell.h>

#include <host/ble_br_gap.h>
#include <host/ble_hs.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_pebble.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>

#define NAME "PebbleOS HF"

/* How long phones find the device over Low Energy, after a start and when asked to */
#define PAIRING_WINDOW_S 120U

#define CLASS_OF_DEVICE \
  (BLE_BR_GAP_COD_SERVICE_AUDIO | BLE_BR_GAP_COD_MAJOR_AUDIO_VIDEO | BLE_BR_GAP_COD_MINOR_HANDSFREE)

/* Where the bonds and the contacts are kept */
static struct pbl_fs_mount s_mount = {.mnt_point = "/", .ops = &pbl_fs_pfs_ops};

static PBL_SEM_DEFINE(s_synced, 0, 1);
static uint8_t s_own_addr_type;
/* Whether phones can also find and pair with the device over Bluetooth Classic */
static bool s_classic_pairing;
/* Whether phones find the device over Low Energy, and the time that is for */
static bool s_discoverable;
static struct pbl_delayed_work s_discoverable_work;
/* The phone whose pairing over Classic waits for the passkey to be confirmed */
static uint8_t s_confirm_addr[BLE_DEV_ADDR_LEN];
static bool s_confirm_waiting;

static void prv_print_addr(const char *what, const uint8_t *addr) {
  printf("hfp_hf: %s %02x:%02x:%02x:%02x:%02x:%02x\n", what, addr[5], addr[4], addr[3], addr[2],
         addr[1], addr[0]);
}

static int prv_gap_event(struct ble_gap_event *event, void *arg);

static void prv_advertise(void) {
  const char *name = ble_svc_gap_device_name();
  struct ble_hs_adv_fields fields = {
    .flags = s_discoverable ? BLE_HS_ADV_F_DISC_GEN : 0U,
    .name = (const uint8_t *)name,
    .name_len = strlen(name),
    .name_is_complete = 1,
  };
  /* Phones that know the device connect either way */
  const struct ble_gap_adv_params params = {
    .conn_mode = BLE_GAP_CONN_MODE_UND,
    .disc_mode = s_discoverable ? BLE_GAP_DISC_MODE_GEN : BLE_GAP_DISC_MODE_NON,
  };
  int rc;

  /* A phone told so pairs over Classic; otherwise over LE, which gives it both keys */
  if (s_classic_pairing) {
    fields.flags |= BLE_HS_ADV_F_LE_BREDR_CONTROLLER | BLE_HS_ADV_F_LE_BREDR_HOST;
  }

  rc = ble_gap_adv_set_fields(&fields);
  if (rc == 0) {
    rc = ble_gap_adv_start(s_own_addr_type, nullptr, BLE_HS_FOREVER, &params, prv_gap_event,
                           nullptr);
  }
  if (rc != 0) {
    printf("hfp_hf: advertising failed (%d)\n", rc);
    return;
  }

  printf("hfp_hf: advertising as %s, %s\n", name,
         s_discoverable ? "for phones to find" : "for phones that know it");
}

/* Runs on the host thread: lets phones find the device over Low Energy for a while, or not. */
static int prv_set_discoverable(void *arg) {
  s_discoverable = *(const bool *)arg;
  if (s_discoverable) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &s_discoverable_work,
                                      PBL_SEC(PAIRING_WINDOW_S));
  } else {
    (void)pbl_delayed_work_cancel(&s_discoverable_work);
  }

  if (ble_gap_adv_active()) {
    (void)ble_gap_adv_stop();
    prv_advertise();
  }

  return 0;
}

static void prv_discoverable_timeout(struct pbl_work *work) {
  bool on = false;

  (void)ble_br_gap_call(prv_set_discoverable, &on);
}

/* Runs on the host thread. */
static int prv_gap_event(struct ble_gap_event *event, void *arg) {
  struct ble_gap_conn_desc desc;

  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (event->connect.status != 0) {
        printf("hfp_hf: LE connection failed (%d)\n", event->connect.status);
        prv_advertise();
        break;
      }
      printf("hfp_hf: LE connected, handle %u\n", event->connect.conn_handle);
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      printf("hfp_hf: LE disconnected, reason 0x%03x\n", event->disconnect.reason);
      prv_advertise();
      break;
    case BLE_GAP_EVENT_MTU:
      printf("hfp_hf: LE MTU %u\n", event->mtu.value);
      break;
    case BLE_GAP_EVENT_ENC_CHANGE:
      if (event->enc_change.status != 0 ||
          ble_gap_conn_find(event->enc_change.conn_handle, &desc) != 0) {
        printf("hfp_hf: LE encryption failed (%d)\n", event->enc_change.status);
        break;
      }
      printf("hfp_hf: LE encrypted, %s%s\n", desc.sec_state.bonded ? "bonded" : "not bonded",
             desc.sec_state.authenticated ? ", authenticated" : "");
      break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      /* A bonded peer that lost its keys: forget ours and what is kept of it, and pair again. */
      if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
        (void)ble_store_util_delete_peer(&desc.peer_id_addr);
#ifdef CONFIG_BT_PHONEBOOK
        (void)pbl_bt_phonebook_clear(desc.peer_id_addr.val);
#endif
      }
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    default:
      break;
  }

  return 0;
}

/* Runs on the host thread: pairing over Classic, which the hands-free subsystem leaves alone. */
static void prv_br_gap_event(const struct ble_br_gap_event *event, void *arg) {
  switch (event->type) {
    case BLE_BR_GAP_EVENT_ENC_CHANGE:
      printf("hfp_hf: classic encryption %s (%d)\n", event->enc_change.encrypted ? "on" : "off",
             event->enc_change.status);
      break;
    case BLE_BR_GAP_EVENT_USER_CONFIRM:
      /* Only asked of a device that can show it: for its user to compare with the phone */
      memcpy(s_confirm_addr, event->user_confirm.addr, sizeof(s_confirm_addr));
      s_confirm_waiting = true;
      printf("hfp_hf: passkey %06u, answer with pairing confirm or pairing reject\n",
             (unsigned int)event->user_confirm.numeric_value);
      break;
    case BLE_BR_GAP_EVENT_PAIRING_COMPLETE:
      s_confirm_waiting = false;
      printf("hfp_hf: classic pairing %s (%d)\n",
             event->pairing_complete.status == 0 ? "done" : "failed",
             event->pairing_complete.status);
      break;
    case BLE_BR_GAP_EVENT_LINK_KEY:
      printf("hfp_hf: link key of type %u stored\n", event->link_key.key_type);
      break;
    default:
      break;
  }
}

static const char *const s_indicators[] = {
  [PBL_BT_HANDSFREE_INDICATOR_SERVICE] = "service",
  [PBL_BT_HANDSFREE_INDICATOR_CALL] = "call",
  [PBL_BT_HANDSFREE_INDICATOR_CALLSETUP] = "callsetup",
  [PBL_BT_HANDSFREE_INDICATOR_CALLHELD] = "callheld",
  [PBL_BT_HANDSFREE_INDICATOR_SIGNAL] = "signal",
  [PBL_BT_HANDSFREE_INDICATOR_ROAM] = "roam",
  [PBL_BT_HANDSFREE_INDICATOR_BATTERY] = "battchg",
};

/* Runs on the host thread. */
static void prv_link_event(const struct pbl_bt_link_event *event, void *arg) {
  switch (event->type) {
    case PBL_BT_LINK_EVENT_CONNECTING:
      prv_print_addr("connecting to", event->addr);
      break;
    case PBL_BT_LINK_EVENT_UP:
      prv_print_addr("classic connected to", event->addr);
      break;
    case PBL_BT_LINK_EVENT_FAILED:
      printf("hfp_hf: classic connection failed (%d)\n", event->status);
      break;
    case PBL_BT_LINK_EVENT_DOWN:
      printf("hfp_hf: classic disconnected, reason 0x%03x\n", event->down.reason);
      break;
    case PBL_BT_LINK_EVENT_MODE:
      if (event->mode.sniff) {
        printf("hfp_hf: classic link sniffs every %u ms\n", (unsigned int)event->mode.interval_ms);
      } else {
        printf("hfp_hf: classic link active\n");
      }
      break;
    case PBL_BT_LINK_EVENT_DISCOVERABLE:
      /* The advertisement says where to pair */
      s_classic_pairing = event->discoverable.on;
      if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
        prv_advertise();
      }
      break;
    default:
      /* Encryption is printed as the host tells it, with its failures */
      break;
  }
}

static struct pbl_bt_link_listener s_link_listener = {.fn = prv_link_event};

/* Runs on the host thread. */
static void prv_handsfree_event(const struct pbl_bt_handsfree_event *event, void *arg) {
  struct pbl_bt_handsfree_status status;

  switch (event->type) {
    case PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED:
      printf("hfp_hf: hands-free connected\n");
      break;
    case PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED:
      printf("hfp_hf: hands-free connection failed (%d)\n", event->status);
      break;
    case PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED:
      printf("hfp_hf: hands-free disconnected\n");
      break;
    case PBL_BT_HANDSFREE_EVENT_INDICATOR:
      printf("hfp_hf: %s %u\n", s_indicators[event->indicator.id], event->indicator.value);
      break;
    case PBL_BT_HANDSFREE_EVENT_RING:
      printf("hfp_hf: ring\n");
      break;
    case PBL_BT_HANDSFREE_EVENT_CALLER:
      printf("hfp_hf: call from \"%s\"\n", event->caller.number);
      if (event->caller.repeated) {
        break;
      }
      if (event->caller.type == PBL_BT_HANDSFREE_NUMBER_TYPE_INTERNATIONAL) {
        printf("hfp_hf: international number\n");
      }
      if (event->caller.name != nullptr) {
        printf("hfp_hf: contact \"%s\"\n", event->caller.name);
      }
      break;
    case PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED:
#ifdef CONFIG_CHARGER_HIGH_LOAD
      /* The speaker draws more than the battery gives by default. */
      (void)pbl_charger_high_load_request(CHARGER);
#endif
      printf("hfp_hf: audio connected, %s\n", event->audio.wideband ? "wideband" : "narrowband");
      break;
    case PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED:
      printf("hfp_hf: %s failed (%d)\n",
             event->audio_failed.streams ? "starting the audio" : "audio connection",
             event->audio_failed.status);
      break;
    case PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED:
#ifdef CONFIG_CHARGER_HIGH_LOAD
      (void)pbl_charger_high_load_release(CHARGER);
#endif
      (void)pbl_bt_handsfree_get_status(event->addr, &status);
      printf("hfp_hf: audio disconnected, %u packets received (%u bad), %u sent\n",
             status.stats.rx_packets, status.stats.rx_bad, status.stats.tx_packets);
      break;
    case PBL_BT_HANDSFREE_EVENT_VOLUME:
      printf("hfp_hf: volume %u\n", event->volume.gain);
      break;
    case PBL_BT_HANDSFREE_EVENT_MIC_GAIN:
      printf("hfp_hf: microphone gain %u\n", event->mic_gain.gain);
      break;
    case PBL_BT_HANDSFREE_EVENT_INBAND_RING:
      printf("hfp_hf: in-band ring %s\n", event->inband_ring.on ? "on" : "off");
      break;
    case PBL_BT_HANDSFREE_EVENT_COMMAND:
      if (event->command.result == PBL_BT_HANDSFREE_RESULT_ACCEPTED) {
        printf("hfp_hf: command accepted\n");
      } else if (event->command.result == PBL_BT_HANDSFREE_RESULT_TIMED_OUT) {
        printf("hfp_hf: command timed out\n");
      } else if (event->command.result == PBL_BT_HANDSFREE_RESULT_FAILED) {
        printf("hfp_hf: command failed (%d)\n", event->command.status);
      } else if (event->command.has_reason) {
        printf("hfp_hf: command rejected, error %u\n", event->command.reason);
      } else {
        printf("hfp_hf: command rejected\n");
      }
      break;
    default:
      /* The state of the call, and a name the phone gives later, which its phone book shows */
      break;
  }
}

#ifdef CONFIG_BT_PHONEBOOK
/* Runs on the host thread. */
static void prv_phonebook_event(const struct pbl_bt_phonebook_event *event, void *arg) {
  switch (event->type) {
    case PBL_BT_PHONEBOOK_EVENT_CONNECTED:
      if (event->connected.status != 0) {
        printf("hfp_hf: no access to the contacts (%d)\n", event->connected.status);
        break;
      }
      printf("hfp_hf: contacts connected, over %s\n", event->connected.l2cap ? "L2CAP" : "RFCOMM");
      break;
    case PBL_BT_PHONEBOOK_EVENT_DISCONNECTED:
      printf("hfp_hf: contacts disconnected\n");
      break;
    case PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE:
      printf("hfp_hf: contacts up to date, %u numbers kept\n", event->up_to_date.numbers);
      break;
    case PBL_BT_PHONEBOOK_EVENT_SYNC_DONE:
      if (event->sync.status != 0) {
        printf("hfp_hf: contacts sync failed (%d), %u numbers kept\n", event->sync.status,
               event->sync.numbers);
      } else if (event->sync.left_out != 0U) {
        printf("hfp_hf: %u contacts, %u numbers stored in %u ms; no room for %u more\n",
               event->sync.contacts, event->sync.numbers, (unsigned int)event->sync.duration_ms,
               event->sync.left_out);
      } else {
        printf("hfp_hf: %u contacts, %u numbers stored in %u ms\n", event->sync.contacts,
               event->sync.numbers, (unsigned int)event->sync.duration_ms);
      }
      break;
    case PBL_BT_PHONEBOOK_EVENT_LOOKUP:
      if (event->lookup.status != 0) {
        printf("hfp_hf: contacts request failed (%d)\n", event->lookup.status);
      } else if (event->lookup.name == nullptr) {
        printf("hfp_hf: not in the contacts\n");
      } else {
        /* A name the phone gave is told apart from one of the copy */
        printf("hfp_hf: contact \"%s\"%s\n", event->lookup.name,
               event->lookup.origin == PBL_BT_PHONEBOOK_ORIGIN_REMOTE ? " (phone)" : "");
      }
      break;
    case PBL_BT_PHONEBOOK_EVENT_ENTRIES:
      if (event->entries.status != 0) {
        printf("hfp_hf: contacts request failed (%d)\n", event->entries.status);
      } else {
        printf("hfp_hf: %u entries\n", event->entries.count);
      }
      break;
    default:
      break;
  }
}

#endif

/* What the audio path of the board asks for */
static struct pbl_bt_handsfree_config s_handsfree_config = {
  /* The speaker, right next to the microphone, must not saturate it */
  .mic_gain_mdb = 18000,
  /* The speaker distorts above this */
  .speaker_headroom_mdb = 6000,
  .volume_step_mdb = 1000,
#ifdef CONFIG_BT_HANDSFREE_AEC
  /* The echo gets to the microphone 2 to 5 ms after this, and the canceller looks that long */
  .aec_delay_ms = 20U,
  .aec_span_ms = 10U,
#endif
};

/* Runs on the host thread: answers the phone that waits for the passkey to be confirmed. */
static int prv_confirm(void *arg) {
  if (!s_confirm_waiting) {
    return -ENOENT;
  }

  s_confirm_waiting = false;

  return ble_br_gap_user_confirm(s_confirm_addr, *(const bool *)arg) == 0 ? 0 : -EIO;
}

static int prv_cmd_confirm(const struct pbl_shell *sh, size_t argc, char **argv) {
  bool accept = strcmp(argv[0], "confirm") == 0;
  const int ret = ble_br_gap_call(prv_confirm, &accept);

  if (ret == -ENOENT) {
    pbl_shell_error(sh, "no pairing waits for it");
  }

  return ret;
}

static int prv_cmd_discoverable(const struct pbl_shell *sh, size_t argc, char **argv) {
  bool on = strcmp(argv[0], "on") == 0;

  return ble_br_gap_call(prv_set_discoverable, &on);
}

static int prv_forget(void *arg) {
  return ble_store_clear() == 0 ? 0 : -EIO;
}

static int prv_cmd_forget(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret;

  (void)pbl_bt_link_disconnect(nullptr);
  ret = ble_br_gap_call(prv_forget, nullptr);
#ifdef CONFIG_BT_PHONEBOOK
  if (ret == 0) {
    ret = pbl_bt_phonebook_clear(nullptr);
  }
#endif

  return ret;
}

static const struct pbl_shell_cmd s_pairing_cmds[] = {
  PBL_SHELL_CMD(confirm, nullptr, "Confirm the passkey of a pairing over Classic", prv_cmd_confirm),
  PBL_SHELL_CMD(forget, nullptr, "Forget every phone, and what is kept of them", prv_cmd_forget),
  PBL_SHELL_CMD(off, nullptr, "Stop letting phones find the device over Low Energy",
                prv_cmd_discoverable),
  PBL_SHELL_CMD(on, nullptr, "Let phones find the device over Low Energy, for a while",
                prv_cmd_discoverable),
  PBL_SHELL_CMD(reject, nullptr, "Reject a pairing over Classic", prv_cmd_confirm),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(pairing, s_pairing_cmds, "Pairing with phones", nullptr);

static void prv_on_sync(void) {
  pbl_sem_give(&s_synced);
}

static void prv_on_reset(int reason) {
  printf("hfp_hf: host reset, reason %d\n", reason);
}

int main(void) {
  uint8_t addr[6];
  int rc;

  rc = pbl_fs_mount(&s_mount);
  if (rc != 0) {
    printf("hfp_hf: no storage for the bonds (%d)\n", rc);
    return rc;
  }

  nimble_port_init();
  ble_hs_cfg.sync_cb = prv_on_sync;
  ble_hs_cfg.reset_cb = prv_on_reset;
  /* A new bond replaces the oldest one when the store is full. */
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  ble_store_config_init();

  /* The services go in before the host starts. */
  ble_svc_gap_init();
  ble_svc_gatt_init();

  rc = ble_svc_gap_device_name_set(NAME);
  if (rc == 0) {
    rc = ble_br_gap_set_name(NAME);
  }
  if (rc == 0) {
    rc = ble_br_gap_set_class_of_device(CLASS_OF_DEVICE);
  }
  if (rc != 0) {
    printf("hfp_hf: adding the services failed (%d)\n", rc);
    return rc;
  }

  /* The link first: its events are printed before what its clients make of them */
  pbl_bt_link_init(prv_br_gap_event, nullptr);
  pbl_bt_link_listener_register(&s_link_listener);

  s_handsfree_config.mic = MIC;
  s_handsfree_config.speaker = SPEAKER;
  rc = pbl_bt_handsfree_init(&s_handsfree_config, prv_handsfree_event, nullptr);
  if (rc != 0) {
    printf("hfp_hf: no call audio (%d)\n", rc);
    return rc;
  }

#ifdef CONFIG_BT_PHONEBOOK
  rc = pbl_bt_phonebook_init(prv_phonebook_event, nullptr);
  if (rc != 0) {
    printf("hfp_hf: no storage for the contacts (%d)\n", rc);
  }
#endif

  nimble_port_pebble_init();

  pbl_sem_take(&s_synced, PBL_FOREVER);

  rc = ble_hs_util_ensure_addr(0);
  if (rc == 0) {
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
  }
  if (rc == 0) {
    rc = ble_hs_id_copy_addr(s_own_addr_type, addr, nullptr);
  }
  if (rc != 0) {
    printf("hfp_hf: no address (%d)\n", rc);
    return rc;
  }

  prv_print_addr("address", addr);

  /* Phones find the device for a while from here, then only when asked to */
  pbl_delayed_work_init(&s_discoverable_work, prv_discoverable_timeout);
  s_discoverable = true;
  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &s_discoverable_work,
                                    PBL_SEC(PAIRING_WINDOW_S));
  prv_advertise();

  /* A phone pairs over LE, which gives it the Classic key too, and then connects over Classic */
  rc = pbl_bt_link_start();
  if (rc == -ENOTSUP) {
    printf("hfp_hf: the controller has no Bluetooth Classic\n");
    return rc;
  }
  if (rc != 0) {
    printf("hfp_hf: becoming connectable failed (%d)\n", rc);
    return rc;
  }

  printf("hfp_hf: connectable over Classic\n");

  /* The calls are driven from the shell. */
  pbl_console_enable_prompt();

  while (true) {
    pbl_thread_sleep(PBL_SEC(60));
  }

  return 0;
}
