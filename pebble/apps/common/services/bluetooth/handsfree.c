/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/handsfree.h>
#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/drivers/audio.h>
#include <pbl/drivers/power/charger.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>

#include <host/ble_br_gap.h>
#include <pebble/services/bluetooth/bt_settings.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>

PBL_LOG_MODULE_DECLARE(service_bluetooth, CONFIG_SERVICE_BLUETOOTH_LOG_LEVEL);

#define CLASS_OF_DEVICE \
  (BLE_BR_GAP_COD_SERVICE_AUDIO | BLE_BR_GAP_COD_MAJOR_AUDIO_VIDEO | BLE_BR_GAP_COD_MINOR_HANDSFREE)

/* A phone brings the audio of a call by itself well within this of the call changing. */
#define PHONE_AUDIO_MS 1500

/* What the audio path asks for: the speaker is right next to the microphone. */
static struct pbl_bt_handsfree_config s_config = {
  .mic_gain_mdb = 36000,
  .speaker_headroom_mdb = 6000,
  .volume_step_mdb = 1000,
#ifdef CONFIG_BT_HANDSFREE_AEC
  .aec_delay_ms = 20U,
  .aec_span_ms = 10U,
#endif
};

static bool s_initialized;
static PBL_MUTEX_DEFINE(s_lock);
/* s_lock guards the link policy. */
static bool s_enabled;
static bool s_running;
static bool s_requested;
static atomic_bool s_connected;
/* Set once a call is answered or returned here, until that call ends. */
static atomic_bool s_audio_wanted;
static atomic_bool s_audio_active;
/* Only the host thread touches what follows. */
static enum pbl_bt_handsfree_call s_call;
static uint64_t s_call_changed_ms;
#ifdef CONFIG_CHARGER_HIGH_LOAD
static bool s_high_load;
#endif

static void prv_take_audio(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_take_audio_work, prv_take_audio);

static void prv_put_phone_event(PhoneEventType type, const char *number, const char *name) {
  PebblePhoneEvent event = {
    .type = type,
    .source = PhoneCallSource_Handsfree,
  };

  if (type == PhoneEventType_Incoming || type == PhoneEventType_CallerID) {
    event.caller = phone_call_util_create_caller(number, name);
  }

  phone_call_service_put_event(&event);
}

/* The speaker draws more than the default battery discharge limit allows. */
static void prv_high_load(bool on) {
#ifdef CONFIG_CHARGER_HIGH_LOAD
  if (on == s_high_load) {
    return;
  }

  s_high_load = on;
  if (on) {
    (void)pbl_charger_high_load_request(CHARGER);
  } else {
    (void)pbl_charger_high_load_release(CHARGER);
  }
#endif
}

/* A phone that brought the audio while the call rang had it refused, and may not bring it again. */
static void prv_take_audio(struct pbl_work *work) {
  struct pbl_bt_handsfree_status status;

  if (!atomic_load(&s_audio_wanted) || pbl_bt_handsfree_get_status(nullptr, &status) != 0 ||
      status.call != PBL_BT_HANDSFREE_CALL_ACTIVE || status.audio) {
    return;
  }

  const int ret = pbl_bt_handsfree_set_audio(nullptr, true);
  if (ret != 0) {
    PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
    PBL_LOG_WRN("Call audio request failed (%d)", ret);
  }
}

static void prv_handle_call(const struct pbl_bt_handsfree_event *event) {
  const enum pbl_bt_handsfree_call previous = s_call;

  s_call = event->call.state;
  s_call_changed_ms = pbl_uptime_ms();
  PBL_LOG_DBG("Call state %d", (int)s_call);

  switch (s_call) {
    case PBL_BT_HANDSFREE_CALL_INCOMING:
      atomic_store(&s_audio_wanted, false);
      /* The call in course ended with another one waiting. */
      if (previous == PBL_BT_HANDSFREE_CALL_ACTIVE) {
        prv_put_phone_event(PhoneEventType_End, nullptr, nullptr);
      }
      prv_put_phone_event(PhoneEventType_Incoming, event->call.number, nullptr);
      break;
    case PBL_BT_HANDSFREE_CALL_OUTGOING:
      if (atomic_load(&s_audio_wanted)) {
        prv_put_phone_event(PhoneEventType_Outgoing, nullptr, nullptr);
      }
      break;
    case PBL_BT_HANDSFREE_CALL_ACTIVE:
      prv_put_phone_event(PhoneEventType_Start, nullptr, nullptr);
      if (atomic_load(&s_audio_wanted)) {
        (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &s_take_audio_work,
                                          PBL_MSEC(PHONE_AUDIO_MS));
      }
      break;
    case PBL_BT_HANDSFREE_CALL_IDLE: {
      const bool wanted = atomic_exchange(&s_audio_wanted, false);
      if (previous == PBL_BT_HANDSFREE_CALL_INCOMING) {
        prv_put_phone_event(PhoneEventType_Hide, nullptr, nullptr);
      } else if (previous == PBL_BT_HANDSFREE_CALL_ACTIVE ||
                 (previous == PBL_BT_HANDSFREE_CALL_OUTGOING && wanted)) {
        prv_put_phone_event(PhoneEventType_End, nullptr, nullptr);
      }
      break;
    }
    default:
      break;
  }
}

/*
 * Audio that comes with a change of the call is the phone's own doing; audio that comes later to
 * a call in course was moved here by the user of the phone.
 */
static bool prv_audio_wanted(void) {
  if (atomic_load(&s_audio_wanted)) {
    return true;
  }

  return (s_call == PBL_BT_HANDSFREE_CALL_ACTIVE || s_call == PBL_BT_HANDSFREE_CALL_OUTGOING) &&
         pbl_uptime_ms() - s_call_changed_ms >= PHONE_AUDIO_MS;
}

static void prv_handle_audio_disconnected(void) {
  struct pbl_audio_caps caps;

  prv_high_load(false);

  /* The other users of the microphone leave its gain alone. */
  if (pbl_audio_get_caps(MIC, PBL_AUDIO_CAPTURE, &caps) == 0) {
    (void)pbl_audio_set_gain(MIC, PBL_AUDIO_CAPTURE, caps.gain_default_mdb);
  }
}

/* Runs on the host thread. */
static void prv_handsfree_event(const struct pbl_bt_handsfree_event *event, void *arg) {
  switch (event->type) {
    case PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED:
      PBL_ANALYTICS_TIMER_START(bt_hfp_connected_time_ms);
      PBL_LOG_INFO("Hands-free connected");
      atomic_store(&s_connected, true);
      break;
    case PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED:
      PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
      PBL_LOG_WRN("Hands-free connection failed (%d)", event->status);
      if (s_call == PBL_BT_HANDSFREE_CALL_IDLE && atomic_exchange(&s_audio_wanted, false)) {
        prv_put_phone_event(PhoneEventType_Disconnect, nullptr, nullptr);
      }
      break;
    case PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED:
      PBL_ANALYTICS_TIMER_STOP(bt_hfp_audio_time_ms);
      PBL_ANALYTICS_TIMER_STOP(bt_hfp_connected_time_ms);
      PBL_LOG_INFO("Hands-free disconnected");
      atomic_store(&s_audio_active, false);
      atomic_store(&s_connected, false);
      if (atomic_exchange(&s_audio_wanted, false) || s_call != PBL_BT_HANDSFREE_CALL_IDLE) {
        /* The call goes on at the phone, which the event that follows does not tell. */
        s_call = PBL_BT_HANDSFREE_CALL_IDLE;
        prv_put_phone_event(PhoneEventType_Disconnect, nullptr, nullptr);
      }
      break;
    case PBL_BT_HANDSFREE_EVENT_COMMAND:
      if (event->command.result != PBL_BT_HANDSFREE_RESULT_ACCEPTED) {
        PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
        if (event->command.dial && s_call == PBL_BT_HANDSFREE_CALL_IDLE &&
            atomic_exchange(&s_audio_wanted, false)) {
          prv_put_phone_event(PhoneEventType_Disconnect, nullptr, nullptr);
        }
        PBL_LOG_WRN("HFP command failed (%d), reason %d", event->command.status,
                    event->command.has_reason ? (int)event->command.reason : -1);
      }
      break;
    case PBL_BT_HANDSFREE_EVENT_CALL:
      if (event->call.state != s_call) {
        prv_handle_call(event);
      }
      break;
    case PBL_BT_HANDSFREE_EVENT_CALLER:
      if (!event->caller.repeated) {
        prv_put_phone_event(PhoneEventType_CallerID, event->caller.number, event->caller.name);
      }
      break;
    case PBL_BT_HANDSFREE_EVENT_CALLER_NAME:
      prv_put_phone_event(PhoneEventType_CallerID, event->caller.number, event->caller.name);
      break;
    case PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED:
      // Count the actual audio link even if we immediately give it back.
      PBL_ANALYTICS_TIMER_START(bt_hfp_audio_time_ms);
      if (!prv_audio_wanted()) {
        PBL_LOG_DBG("Audio brought by the phone, refused");
        const int ret = pbl_bt_handsfree_set_audio(event->addr, false);
        if (ret != 0) {
          PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
          PBL_LOG_WRN("Could not return call audio (%d)", ret);
        }
        break;
      }
      PBL_LOG_INFO("Call audio connected, wideband %d", (int)event->audio.wideband);
      atomic_store(&s_audio_active, true);
      prv_high_load(true);
      break;
    case PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED:
      PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
      PBL_LOG_WRN("Call audio failed (%d), streams %d", event->audio_failed.status,
                  (int)event->audio_failed.streams);
      break;
    case PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED:
      atomic_store(&s_audio_active, false);
      PBL_ANALYTICS_TIMER_STOP(bt_hfp_audio_time_ms);
      PBL_LOG_INFO("Call audio disconnected");
      prv_handle_audio_disconnected();
      break;
    default:
      break;
  }
}

/* Runs on the host thread. */
static void prv_link_event(const struct pbl_bt_link_event *event, void *arg) {
  switch (event->type) {
    case PBL_BT_LINK_EVENT_UP:
      PBL_LOG_INFO("Classic connected");
      break;
    case PBL_BT_LINK_EVENT_DOWN:
      PBL_LOG_INFO("Classic disconnected, reason 0x%03x", (unsigned int)event->down.reason);
      break;
    case PBL_BT_LINK_EVENT_UNTRUSTED:
      PBL_LOG_WRN("The phone has no Classic key for the device");
      break;
    default:
      break;
  }
}

static struct pbl_bt_link_listener s_link_listener = {.fn = prv_link_event};

/* Runs on the host thread. Phones pair over Low Energy only: the device is never discoverable. */
static void prv_br_gap_event(const struct ble_br_gap_event *event, void *arg) {
  if (event->type == BLE_BR_GAP_EVENT_USER_CONFIRM) {
    (void)ble_br_gap_user_confirm(event->user_confirm.addr, false);
  }
}

static void prv_record_policy(bool enabled) {
  const bool on_demand = bt_handsfree_is_on_demand();
  PBL_ANALYTICS_SET_UNSIGNED(bt_hfp_mode, !enabled ? 1 : (on_demand ? 3 : 2));
  PBL_LOG_INFO("Classic calls enabled=%d on_demand=%d", (int)enabled, (int)on_demand);
}

static void prv_collect_handsfree_stats(void) {
  if (s_initialized) {
    // Repeat the policy for bug reports whose log no longer covers startup.
    prv_record_policy(bt_handsfree_is_enabled());
  }
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_handsfree_stats);

void bt_handsfree_init(void) {
  int ret;

  if (ble_br_gap_set_class_of_device(CLASS_OF_DEVICE) != 0) {
    PBL_LOG_ERR("Could not set the class of device");
  }

  pbl_bt_link_init(prv_br_gap_event, nullptr);
  pbl_bt_link_listener_register(&s_link_listener);

  s_config.mic = MIC;
  s_config.speaker = SPEAKER;
  ret = pbl_bt_handsfree_init(&s_config, prv_handsfree_event, nullptr);
  if (ret != 0) {
    PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
    PBL_LOG_ERR("No hands-free calls (%d)", ret);
    return;
  }

#ifdef CONFIG_BT_PHONEBOOK
  ret = pbl_bt_phonebook_init(nullptr, nullptr);
  if (ret != 0) {
    PBL_LOG_WRN("No copy of the contacts (%d)", ret);
  }
#endif

  s_enabled = bt_settings_get_handsfree();
  s_initialized = true;
  prv_record_policy(s_enabled);
}

/* s_lock must be held. */
static bool prv_link_start(void) {
  const int ret = pbl_bt_link_start();

  if (ret != 0) {
    PBL_LOG_ERR("Classic link failed to start (%d)", ret);
  }
  return ret == 0;
}

static void prv_link_stop(void) {
  const int ret = pbl_bt_link_stop();
  if (ret != 0) {
    PBL_LOG_ERR("Classic link failed to stop (%d)", ret);
  }
}

bool bt_handsfree_is_on_demand(void) {
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE_ON_DEMAND
  return true;
#else
  return false;
#endif
}

bool bt_handsfree_call_request(HandsfreeRequest request) {
  const bool active = request != HandsfreeRequest_Release;
  if (!active) {
    atomic_store(&s_audio_wanted, false);
  }
  if (!bt_handsfree_is_on_demand() || !s_initialized) {
    return false;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (active && !s_requested && s_running && s_enabled) {
    // ANCS dials. Accept audio even if the call is already active when HFP connects.
    atomic_store(&s_audio_wanted, request == HandsfreeRequest_Callback);
    s_requested = prv_link_start();
    if (!s_requested) {
      atomic_store(&s_audio_wanted, false);
    }
  } else if (request == HandsfreeRequest_Callback && s_requested) {
    // A callback can take over a link opened to review a number.
    atomic_store(&s_audio_wanted, true);
  } else if (!active && s_requested) {
    s_requested = false;
    prv_link_stop();
  }
  const bool requested = s_requested;
  pbl_mutex_unlock(&s_lock);
  return requested;
}

void bt_handsfree_handle_start(void) {
  if (!s_initialized) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_running = true;
  if (s_enabled && !bt_handsfree_is_on_demand()) {
    prv_link_start();
  }
  pbl_mutex_unlock(&s_lock);
}

void bt_handsfree_handle_stop(void) {
  if (!s_initialized) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_running = false;
  s_requested = false;
  atomic_store(&s_audio_wanted, false);
  if (s_enabled) {
    prv_link_stop();
  }
  pbl_mutex_unlock(&s_lock);
}

bool bt_handsfree_is_enabled(void) {
  bool enabled;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  enabled = s_enabled;
  pbl_mutex_unlock(&s_lock);

  return enabled;
}

void bt_handsfree_set_enabled(bool enabled) {
  if (!s_initialized) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (enabled != s_enabled) {
    s_enabled = enabled;
    prv_record_policy(s_enabled);
    bt_settings_set_handsfree(enabled);
    if (s_running && enabled && !bt_handsfree_is_on_demand()) {
      prv_link_start();
    } else if (s_running && !enabled) {
      s_requested = false;
      atomic_store(&s_audio_wanted, false);
      prv_link_stop();
    }
  }
  pbl_mutex_unlock(&s_lock);
}

void bt_handsfree_handle_bond_deleted(const uint8_t *addr) {
  if (!s_initialized) {
    return;
  }

  (void)pbl_bt_link_disconnect(addr);
#ifdef CONFIG_BT_PHONEBOOK
  (void)pbl_bt_phonebook_clear(addr);
#endif
}

bool bt_handsfree_is_connected(void) {
  return atomic_load(&s_connected);
}

bool bt_handsfree_can_dial(void) {
  struct pbl_bt_handsfree_status status;
  return bt_handsfree_is_connected() && bt_handsfree_is_enabled() &&
         pbl_bt_handsfree_get_status(nullptr, &status) == 0 && status.can_dial;
}

// Dial and commit audio intent in one host turn, before any call or audio event can run.
static int prv_dial_on_host(void *arg) {
  const char *number = arg;
  const int ret = pbl_bt_handsfree_dial(nullptr, number);
  if (ret == 0) {
    atomic_store(&s_audio_wanted, true);
  }
  return ret;
}

int bt_handsfree_dial(const char *number) {
  if (!bt_handsfree_is_enabled()) {
    return -ENOTCONN;
  }
  const int ret = ble_br_gap_call(prv_dial_on_host, (void *)number);
  if (ret != 0 && ret != -EBUSY) {
    PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
    PBL_LOG_WRN("HFP dial failed (%d)", ret);
  }
  return ret;
}

bool bt_handsfree_has_audio(void) {
  return atomic_load(&s_audio_active);
}

int bt_handsfree_set_audio(bool watch) {
  // An explicit transfer supersedes any delayed request made at pickup.
  atomic_store(&s_audio_wanted, watch);
  if (watch == bt_handsfree_has_audio()) {
    return 0;
  }
  const int ret = pbl_bt_handsfree_set_audio(nullptr, watch);
  if (ret != 0) {
    atomic_store(&s_audio_wanted, false);
    PBL_LOG_WRN("Call audio transfer failed (%d)", ret);
  }
  return ret;
}

int bt_handsfree_answer(void) {
  int ret;

  atomic_store(&s_audio_wanted, true);
  ret = pbl_bt_handsfree_answer(nullptr);
  if (ret != 0) {
    atomic_store(&s_audio_wanted, false);
    PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
    PBL_LOG_ERR("Could not answer the call (%d)", ret);
  }

  return ret;
}

int bt_handsfree_hangup(void) {
  const int ret = pbl_bt_handsfree_hangup(nullptr);

  if (ret != 0) {
    PBL_ANALYTICS_ADD(bt_hfp_failure_count, 1);
    PBL_LOG_ERR("Could not end the call (%d)", ret);
  }

  return ret;
}

#ifdef CONFIG_SHELL
#include <errno.h>
#include <string.h>

#include <pbl/shell/shell.h>

static int prv_cmd_calls(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (argc > 1) {
    if (strcmp(argv[1], "on") == 0) {
      bt_handsfree_set_enabled(true);
    } else if (strcmp(argv[1], "off") == 0) {
      bt_handsfree_set_enabled(false);
    } else {
      pbl_shell_error(sh, "invalid mode '%s'", argv[1]);
      return -EINVAL;
    }
  }

  pbl_shell_print(sh, "Classic policy: %s",
                  bt_handsfree_is_on_demand() ? "on demand" : "always connected");
  pbl_shell_print(sh, "Calls %s, hands-free %s", bt_handsfree_is_enabled() ? "on" : "off",
                  bt_handsfree_is_connected() ? "connected" : "not connected");
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_pebble_bt, calls, nullptr, "Hands-free calls [on|off]", prv_cmd_calls, 1,
                     1);
#endif
