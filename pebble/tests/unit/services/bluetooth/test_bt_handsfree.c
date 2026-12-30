/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/handsfree.h>
#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/drivers/audio.h>
#include <pbl/drivers/power/charger.h>

#include <fake_work.h>
#include <host/ble_br_gap.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/bt_settings.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>

static const uint8_t s_phone[6] = {1, 2, 3, 4, 5, 6};

// Devices: only their addresses matter.
static const int s_mic;
static const int s_speaker;
static const int s_charger;
const struct pbl_audio *const MIC = (const struct pbl_audio *)&s_mic;
const struct pbl_audio *const SPEAKER = (const struct pbl_audio *)&s_speaker;
const struct pbl_charger *const CHARGER = (const struct pbl_charger *)&s_charger;

#define MIC_DEFAULT_GAIN_MDB 24000

static int s_caps_ret;
static int32_t s_mic_gain = -1;

int pbl_audio_get_caps(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                       struct pbl_audio_caps *caps) {
  pbl_test_assert_ptr_eq(audio, MIC);
  pbl_test_assert_eq(dir, PBL_AUDIO_CAPTURE);
  if (s_caps_ret != 0) {
    return s_caps_ret;
  }
  *caps = (struct pbl_audio_caps){.gain_default_mdb = MIC_DEFAULT_GAIN_MDB};
  return 0;
}

int pbl_audio_set_gain(const struct pbl_audio *audio, enum pbl_audio_dir dir, int32_t gain_mdb) {
  pbl_test_assert_ptr_eq(audio, MIC);
  pbl_test_assert_eq(dir, PBL_AUDIO_CAPTURE);
  s_mic_gain = gain_mdb;
  return 0;
}

static int s_high_load_requests;
static int s_high_load_releases;

int pbl_charger_high_load_request(const struct pbl_charger *charger) {
  pbl_test_assert_ptr_eq(charger, CHARGER);
  s_high_load_requests++;
  return 0;
}

int pbl_charger_high_load_release(const struct pbl_charger *charger) {
  pbl_test_assert_ptr_eq(charger, CHARGER);
  s_high_load_releases++;
  return 0;
}

// Classic link
////////////////////////////////////////////////////////////////

static uint32_t s_class_of_device;
static int s_class_of_device_ret;
static ble_br_gap_event_fn *s_br_gap_fn;
static struct pbl_bt_link_listener *s_link_listener;
static int s_link_starts;
static int s_link_start_ret;
static int s_link_stops;
static const uint8_t *s_disconnected_addr;
static const uint8_t *s_confirmed_addr;
static int s_confirm_count;
static bool s_confirm_accept;

int ble_br_gap_set_class_of_device(uint32_t cod) {
  s_class_of_device = cod;
  return s_class_of_device_ret;
}

int ble_br_gap_user_confirm(const uint8_t *addr, bool accept) {
  s_confirmed_addr = addr;
  s_confirm_accept = accept;
  s_confirm_count++;
  return 0;
}

void pbl_bt_link_init(ble_br_gap_event_fn *gap_event_fn, void *arg) {
  s_br_gap_fn = gap_event_fn;
}

void pbl_bt_link_listener_register(struct pbl_bt_link_listener *listener) {
  s_link_listener = listener;
}

int pbl_bt_link_start(void) {
  s_link_starts++;
  return s_link_start_ret;
}

int pbl_bt_link_stop(void) {
  s_link_stops++;
  return 0;
}

int pbl_bt_link_disconnect(const uint8_t *addr) {
  s_disconnected_addr = addr;
  return 0;
}

// Hands-free profile and phonebook
////////////////////////////////////////////////////////////////

static struct pbl_bt_handsfree_config s_hf_config;
static pbl_bt_handsfree_event_fn *s_hf_fn;
static int s_hf_init_ret;
static int s_answer_ret;
static int s_answer_count;
static int s_hangup_ret;
static int s_hangup_count;
static int s_set_audio_count;
static bool s_set_audio_on;
static const uint8_t *s_set_audio_addr;
static int s_status_ret;
static struct pbl_bt_handsfree_status s_status;
static int s_phonebook_init_count;
static int s_phonebook_init_ret;
static const uint8_t *s_phonebook_cleared;

int pbl_bt_handsfree_init(const struct pbl_bt_handsfree_config *config,
                          pbl_bt_handsfree_event_fn *fn, void *arg) {
  s_hf_config = *config;
  s_hf_fn = fn;
  return s_hf_init_ret;
}

int pbl_bt_handsfree_answer(const uint8_t *addr) {
  s_answer_count++;
  return s_answer_ret;
}

int pbl_bt_handsfree_hangup(const uint8_t *addr) {
  s_hangup_count++;
  return s_hangup_ret;
}

int pbl_bt_handsfree_set_audio(const uint8_t *addr, bool on) {
  s_set_audio_count++;
  s_set_audio_on = on;
  s_set_audio_addr = addr;
  return 0;
}

int pbl_bt_handsfree_get_status(const uint8_t *addr, struct pbl_bt_handsfree_status *status) {
  if (s_status_ret != 0) {
    return s_status_ret;
  }
  *status = s_status;
  return 0;
}

int pbl_bt_phonebook_init(pbl_bt_phonebook_event_fn *fn, void *arg) {
  s_phonebook_init_count++;
  return s_phonebook_init_ret;
}

int pbl_bt_phonebook_clear(const uint8_t *addr) {
  s_phonebook_cleared = addr;
  return 0;
}

// Settings
////////////////////////////////////////////////////////////////

static bool s_saved_enabled;
static int s_saved_count;

bool bt_settings_get_handsfree(void) {
  return s_saved_enabled;
}

void bt_settings_set_handsfree(bool enable) {
  s_saved_enabled = enable;
  s_saved_count++;
}

// Phone events
////////////////////////////////////////////////////////////////

#define MAX_EVENTS 8

static struct {
  PhoneEventType type;
  char number[32];
  char name[32];
} s_events[MAX_EVENTS];
static int s_event_count;
static PebblePhoneCaller s_caller;

PebblePhoneCaller *phone_call_util_create_caller(const char *number, const char *name) {
  pbl_test_assert_lt(s_event_count, MAX_EVENTS);
  strncpy(s_events[s_event_count].number, number ? number : "", 31);
  strncpy(s_events[s_event_count].name, name ? name : "", 31);
  return &s_caller;
}

void phone_call_service_put_event(const PebblePhoneEvent *event) {
  pbl_test_assert_eq(event->source, PhoneCallSource_Handsfree);
  pbl_test_assert_lt(s_event_count, MAX_EVENTS);
  if (event->type == PhoneEventType_Incoming || event->type == PhoneEventType_CallerID) {
    pbl_test_assert_ptr_eq(event->caller, &s_caller);
  } else {
    pbl_test_assert(event->caller == nullptr);
  }
  s_events[s_event_count++].type = event->type;
}

// Helpers
////////////////////////////////////////////////////////////////

static void prv_hf_event(struct pbl_bt_handsfree_event event) {
  event.addr = s_phone;
  pbl_test_assert(s_hf_fn != nullptr);
  s_hf_fn(&event, nullptr);
}

static void prv_simple(enum pbl_bt_handsfree_event_type type) {
  prv_hf_event((struct pbl_bt_handsfree_event){.type = type});
}

static void prv_call(enum pbl_bt_handsfree_call state, const char *number) {
  s_status.call = state;
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_CALL,
    .call = {.state = state, .number = number},
  });
}

static void prv_audio_connected(void) {
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED,
    .audio = {.wideband = true},
  });
}

static void prv_link_event(enum pbl_bt_link_event_type type) {
  const struct pbl_bt_link_event event = {.type = type};

  pbl_test_assert(s_link_listener != nullptr);
  s_link_listener->fn(&event, nullptr);
}

static void prv_reset_counters(void) {
  s_link_starts = 0;
  s_link_stops = 0;
  s_saved_count = 0;
  s_event_count = 0;
  memset(s_events, 0, sizeof(s_events));
  s_set_audio_count = 0;
  s_answer_count = 0;
  s_hangup_count = 0;
  s_high_load_requests = 0;
  s_high_load_releases = 0;
  s_mic_gain = -1;
}

static void prv_cancel_work(void) {
  struct pbl_delayed_work *work;

  while ((work = fake_work_get_next()) != nullptr) {
    (void)pbl_delayed_work_cancel(work);
  }
}

static void prv_init(bool enabled) {
  s_saved_enabled = enabled;
  bt_handsfree_init();
  prv_reset_counters();
}

static bool s_running_timer[PBL_ANALYTICS_KEY_COUNT];
static int s_count[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_timer_start(enum pbl_analytics_key key) {
  s_running_timer[key] = true;
}

void sys_pbl_analytics_timer_stop(enum pbl_analytics_key key) {
  s_running_timer[key] = false;
}

void sys_pbl_analytics_add(enum pbl_analytics_key key, int32_t amount) {
  s_count[key] += amount;
}

PBL_TEST_SETUP(bt_handsfree) {
  memset(s_count, 0, sizeof(s_count));
  memset(s_running_timer, 0, sizeof(s_running_timer));
  s_caps_ret = 0;
  s_class_of_device_ret = 0;
  s_link_start_ret = 0;
  s_disconnected_addr = nullptr;
  s_confirm_count = 0;
  s_hf_init_ret = 0;
  s_answer_ret = 0;
  s_hangup_ret = 0;
  s_status_ret = 0;
  s_status = (struct pbl_bt_handsfree_status){};
  s_phonebook_init_count = 0;
  s_phonebook_init_ret = 0;
  s_phonebook_cleared = nullptr;
  prv_reset_counters();
}

PBL_TEST_TEARDOWN(bt_handsfree) {
  // Leave no call, no audio and a stopped stack for the next test.
  if (s_hf_fn != nullptr) {
    prv_simple(PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
    prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED);
  }
  bt_handsfree_handle_stop();
  prv_cancel_work();
}

#define ASSERT_EVENTS(...)                                                     \
  do {                                                                         \
    const PhoneEventType expected[] = {__VA_ARGS__};                           \
    pbl_test_assert_eq(s_event_count, sizeof(expected) / sizeof(expected[0])); \
    for (int i = 0; i < s_event_count; i++) {                                  \
      pbl_test_assert_eq(s_events[i].type, expected[i]);                       \
    }                                                                          \
  } while (0)

// Named to run before any init succeeds: one cannot be undone.
PBL_TEST(bt_handsfree, a_before_init_nothing_happens) {
  bt_handsfree_handle_start();
  bt_handsfree_set_enabled(true);
  bt_handsfree_handle_bond_deleted(s_phone);
  bt_handsfree_handle_stop();

  pbl_test_assert_eq(s_link_starts, 0);
  pbl_test_assert_eq(s_link_stops, 0);
  pbl_test_assert_eq(s_saved_count, 0);
  pbl_test_assert(s_disconnected_addr == nullptr);
  pbl_test_assert(!bt_handsfree_is_enabled());
}

PBL_TEST(bt_handsfree, a_failed_init_leaves_calls_off) {
  s_hf_init_ret = -ENOMEM;
  s_saved_enabled = true;
  bt_handsfree_init();

  pbl_test_assert(!bt_handsfree_is_enabled());
  // No contacts without calls.
  pbl_test_assert_eq(s_phonebook_init_count, 0);
  bt_handsfree_handle_start();
  pbl_test_assert_eq(s_link_starts, 0);
}

PBL_TEST(bt_handsfree, init) {
  s_saved_enabled = true;
  bt_handsfree_init();

  pbl_test_assert_eq(s_class_of_device, BLE_BR_GAP_COD_SERVICE_AUDIO |
                                            BLE_BR_GAP_COD_MAJOR_AUDIO_VIDEO |
                                            BLE_BR_GAP_COD_MINOR_HANDSFREE);
  pbl_test_assert(s_br_gap_fn != nullptr);
  pbl_test_assert(s_link_listener != nullptr);
  pbl_test_assert_ptr_eq(s_hf_config.mic, MIC);
  pbl_test_assert_ptr_eq(s_hf_config.speaker, SPEAKER);
  pbl_test_assert_eq(s_hf_config.mic_gain_mdb, 36000);
  pbl_test_assert_eq(s_hf_config.speaker_headroom_mdb, 6000);
  pbl_test_assert_eq(s_hf_config.volume_step_mdb, 1000);
  pbl_test_assert_eq(s_hf_config.aec_delay_ms, 20);
  pbl_test_assert_eq(s_hf_config.aec_span_ms, 10);
  pbl_test_assert_eq(s_phonebook_init_count, 1);
  // As saved.
  pbl_test_assert(bt_handsfree_is_enabled());

  s_saved_enabled = false;
  bt_handsfree_init();
  pbl_test_assert(!bt_handsfree_is_enabled());
}

PBL_TEST(bt_handsfree, calls_without_contacts) {
  s_phonebook_init_ret = -ENOMEM;
  prv_init(true);
  pbl_test_assert(bt_handsfree_is_enabled());
}

PBL_TEST(bt_handsfree, calls_without_a_class_of_device) {
  s_class_of_device_ret = BLE_HS_EINVAL;
  prv_init(true);
  pbl_test_assert(bt_handsfree_is_enabled());
}

PBL_TEST(bt_handsfree, start_and_stop_with_calls_on) {
  prv_init(true);

  bt_handsfree_handle_start();
  pbl_test_assert_eq(s_link_starts, !bt_handsfree_is_on_demand());
  bt_handsfree_handle_stop();
  pbl_test_assert_eq(s_link_stops, 1);
}

PBL_TEST(bt_handsfree, start_and_stop_with_calls_off) {
  prv_init(false);

  bt_handsfree_handle_start();
  bt_handsfree_handle_stop();
  pbl_test_assert_eq(s_link_starts, 0);
  pbl_test_assert_eq(s_link_stops, 0);
}

PBL_TEST(bt_handsfree, link_that_fails_to_start) {
  s_link_start_ret = -EIO;
  prv_init(true);

  bt_handsfree_handle_start();
  pbl_test_assert_eq(s_link_starts, !bt_handsfree_is_on_demand());
}

PBL_TEST(bt_handsfree, turning_calls_on_and_off_while_running) {
  prv_init(false);
  bt_handsfree_handle_start();

  bt_handsfree_set_enabled(true);
  pbl_test_assert(bt_handsfree_is_enabled());
  pbl_test_assert(s_saved_enabled);
  pbl_test_assert_eq(s_link_starts, !bt_handsfree_is_on_demand());

  // No change, nothing to do.
  bt_handsfree_set_enabled(true);
  pbl_test_assert_eq(s_saved_count, 1);
  pbl_test_assert_eq(s_link_starts, !bt_handsfree_is_on_demand());

  bt_handsfree_set_enabled(false);
  pbl_test_assert(!bt_handsfree_is_enabled());
  pbl_test_assert(!s_saved_enabled);
  pbl_test_assert_eq(s_link_stops, 1);
}

PBL_TEST(bt_handsfree, turning_calls_on_while_stopped_is_saved) {
  prv_init(false);

  bt_handsfree_set_enabled(true);
  pbl_test_assert(s_saved_enabled);
  pbl_test_assert_eq(s_link_starts, 0);

  bt_handsfree_set_enabled(false);
  pbl_test_assert_eq(s_link_stops, 0);

  // Started with the stack.
  bt_handsfree_set_enabled(true);
  bt_handsfree_handle_start();
  pbl_test_assert_eq(s_link_starts, !bt_handsfree_is_on_demand());
}

PBL_TEST(bt_handsfree, bond_deleted_forgets_the_phone) {
  prv_init(true);

  bt_handsfree_handle_bond_deleted(s_phone);
  pbl_test_assert_ptr_eq(s_disconnected_addr, s_phone);
  pbl_test_assert_ptr_eq(s_phonebook_cleared, s_phone);
}

PBL_TEST(bt_handsfree, service_connection) {
  prv_init(true);

  pbl_test_assert(!bt_handsfree_is_connected());
  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
  pbl_test_assert(bt_handsfree_is_connected());

  // A failure to connect changes nothing.
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED,
    .status = BLE_HS_ETIMEOUT,
  });
  pbl_test_assert(bt_handsfree_is_connected());

  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED);
  pbl_test_assert(!bt_handsfree_is_connected());
  // Without a call, nothing to tell.
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(bt_handsfree, incoming_call_and_caller) {
  prv_init(true);

  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "+34600000000");
  ASSERT_EVENTS(PhoneEventType_Incoming);
  pbl_test_assert_str_eq(s_events[0].number, "+34600000000");
  pbl_test_assert_str_eq(s_events[0].name, "");

  // The same state again is not news.
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "+34600000000");
  pbl_test_assert_eq(s_event_count, 1);

  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_CALLER,
    .caller = {.number = "+34600000000", .name = "Alice"},
  });
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_CallerID);
  pbl_test_assert_str_eq(s_events[1].name, "Alice");

  // Repeated with each ring: told once.
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_CALLER,
    .caller = {.number = "+34600000000", .name = "Alice", .repeated = true},
  });
  pbl_test_assert_eq(s_event_count, 2);

  // A name found later, e.g. in the contacts.
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_CALLER_NAME,
    .caller = {.number = "+34600000000", .name = "Alice B."},
  });
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_CallerID, PhoneEventType_CallerID);
  pbl_test_assert_str_eq(s_events[2].name, "Alice B.");
}

PBL_TEST(bt_handsfree, unanswered_call_is_hidden) {
  prv_init(true);

  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_Hide);
}

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE_ON_DEMAND
PBL_TEST(bt_handsfree, callback_takes_audio_and_reports_cancel) {
  prv_init(true);
  bt_handsfree_handle_start();
  pbl_test_assert(bt_handsfree_call_request(HandsfreeRequest_Callback));
  pbl_test_assert_eq(s_link_starts, 1);
  prv_call(PBL_BT_HANDSFREE_CALL_OUTGOING, nullptr);
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 0);
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Outgoing, PhoneEventType_End);
}

PBL_TEST(bt_handsfree, callback_already_active_requests_audio) {
  prv_init(true);
  bt_handsfree_handle_start();
  pbl_test_assert(bt_handsfree_call_request(HandsfreeRequest_Callback));
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  struct pbl_delayed_work *work = fake_work_get_next();
  pbl_test_assert(work != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(work), 1500);
  s_status.audio = false;
  fake_work_fire(work);
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert(s_set_audio_on);
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Start, PhoneEventType_End);
}

PBL_TEST(bt_handsfree, callback_connection_failed) {
  prv_init(true);
  bt_handsfree_handle_start();
  pbl_test_assert(bt_handsfree_call_request(HandsfreeRequest_Callback));
  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED);
  ASSERT_EVENTS(PhoneEventType_Disconnect);
}

PBL_TEST(bt_handsfree, callback_release_clears_audio_request) {
  prv_init(true);
  bt_handsfree_handle_start();
  pbl_test_assert(bt_handsfree_call_request(HandsfreeRequest_Callback));
  bt_handsfree_call_request(HandsfreeRequest_Release);
  prv_call(PBL_BT_HANDSFREE_CALL_OUTGOING, nullptr);
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert_eq(s_event_count, 0);
}
#endif

PBL_TEST(bt_handsfree, outgoing_call_is_not_shown) {
  prv_init(true);

  prv_call(PBL_BT_HANDSFREE_CALL_OUTGOING, "123");
  pbl_test_assert_eq(s_event_count, 0);
  // Nor its end.
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(bt_handsfree, transfer_does_not_retry_watch_audio) {
  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, nullptr);
  pbl_test_assert_eq(bt_handsfree_answer(), 0);
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  prv_audio_connected();
  pbl_test_assert(bt_handsfree_has_audio());
  pbl_test_assert_eq(bt_handsfree_set_audio(false), 0);
  pbl_test_assert(!s_set_audio_on);
  prv_simple(PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert(!bt_handsfree_has_audio());
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert_eq(bt_handsfree_set_audio(true), 0);
  pbl_test_assert(s_set_audio_on);
}

PBL_TEST(bt_handsfree, call_answered_here) {
  struct pbl_delayed_work *work;

  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");

  pbl_test_assert_eq(bt_handsfree_answer(), 0);
  pbl_test_assert_eq(s_answer_count, 1);

  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_Start);

  // The phone brings the audio, which is taken, with the speaker's high load.
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 0);
  pbl_test_assert_eq(s_high_load_requests, 1);
  // Once.
  prv_audio_connected();
  pbl_test_assert_eq(s_high_load_requests, 1);

  // Later, the audio is asked for if the phone has not brought it.
  work = fake_work_get_next();
  pbl_test_assert(work != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(work), 1500);
  s_status.audio = true;
  fake_work_fire(work);
  pbl_test_assert_eq(s_set_audio_count, 0);

  prv_simple(PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert_eq(s_high_load_releases, 1);
  // The microphone is left at its default gain for its other users.
  pbl_test_assert_eq(s_mic_gain, MIC_DEFAULT_GAIN_MDB);

  pbl_test_assert_eq(bt_handsfree_hangup(), 0);
  pbl_test_assert_eq(s_hangup_count, 1);
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_Start, PhoneEventType_End);
}

PBL_TEST(bt_handsfree, audio_refused_while_ringing_is_asked_for) {
  struct pbl_delayed_work *work;

  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");

  // In-band ringing: not answered here yet.
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert(!s_set_audio_on);
  pbl_test_assert_ptr_eq(s_set_audio_addr, s_phone);
  pbl_test_assert_eq(s_high_load_requests, 0);

  pbl_test_assert_eq(bt_handsfree_answer(), 0);
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);

  work = fake_work_get_next();
  pbl_test_assert(work != nullptr);
  s_status.audio = false;
  fake_work_fire(work);
  pbl_test_assert_eq(s_set_audio_count, 2);
  pbl_test_assert(s_set_audio_on);
}

PBL_TEST(bt_handsfree, no_audio_asked_for_a_call_gone) {
  struct pbl_delayed_work *work;

  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");
  pbl_test_assert_eq(bt_handsfree_answer(), 0);
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  work = fake_work_get_next();
  pbl_test_assert(work != nullptr);

  // Ended before the delay.
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  fake_work_fire(work);
  pbl_test_assert_eq(s_set_audio_count, 0);
}

PBL_TEST(bt_handsfree, no_audio_asked_without_a_status) {
  struct pbl_delayed_work *work;

  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");
  pbl_test_assert_eq(bt_handsfree_answer(), 0);
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  work = fake_work_get_next();
  pbl_test_assert(work != nullptr);

  s_status_ret = -ENOTCONN;
  fake_work_fire(work);
  pbl_test_assert_eq(s_set_audio_count, 0);

  // Nor for a call the phone no longer has active, the next one answered here too.
  s_status_ret = 0;
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "456");
  pbl_test_assert_eq(bt_handsfree_answer(), 0);
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  work = fake_work_get_next();
  pbl_test_assert(work != nullptr);
  s_status.call = PBL_BT_HANDSFREE_CALL_IDLE;
  fake_work_fire(work);
  pbl_test_assert_eq(s_set_audio_count, 0);
}

PBL_TEST(bt_handsfree, call_answered_at_the_phone_keeps_its_audio) {
  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_Start);

  pbl_test_assert(fake_work_get_next() == nullptr);
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert(!s_set_audio_on);
}

PBL_TEST(bt_handsfree, failed_answer) {
  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");

  s_answer_ret = -ENOTCONN;
  pbl_test_assert_eq(bt_handsfree_answer(), -ENOTCONN);

  // Not answered here: its audio stays at the phone.
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert(!s_set_audio_on);
}

PBL_TEST(bt_handsfree, failed_hangup) {
  prv_init(true);

  s_hangup_ret = -ENOTCONN;
  pbl_test_assert_eq(bt_handsfree_hangup(), -ENOTCONN);
}

PBL_TEST(bt_handsfree, waiting_call_after_the_active_one_ends) {
  prv_init(true);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");
  prv_call(PBL_BT_HANDSFREE_CALL_ACTIVE, nullptr);

  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "456");
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_Start, PhoneEventType_End,
                PhoneEventType_Incoming);
  pbl_test_assert_str_eq(s_events[3].number, "456");
}

PBL_TEST(bt_handsfree, service_lost_during_a_call) {
  prv_init(true);
  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
  prv_call(PBL_BT_HANDSFREE_CALL_INCOMING, "123");
  pbl_test_assert_eq(bt_handsfree_answer(), 0);

  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED);
  ASSERT_EVENTS(PhoneEventType_Incoming, PhoneEventType_Disconnect);
  pbl_test_assert(!bt_handsfree_is_connected());

  // The idle state that follows tells nothing more, and the answer no longer holds.
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  pbl_test_assert_eq(s_event_count, 2);
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert(!s_set_audio_on);
}

PBL_TEST(bt_handsfree, audio_disconnected_without_caps) {
  prv_init(true);

  s_caps_ret = -ENODEV;
  prv_simple(PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert_eq(s_mic_gain, -1);
  // Never requested: nothing to release.
  pbl_test_assert_eq(s_high_load_releases, 0);
}

PBL_TEST(bt_handsfree, other_events_change_nothing) {
  prv_init(true);

  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED,
    .audio_failed = {.status = BLE_HS_ETIMEOUT, .streams = true},
  });
  prv_simple(PBL_BT_HANDSFREE_EVENT_RING);
  prv_simple(PBL_BT_HANDSFREE_EVENT_VOLUME);

  pbl_test_assert_eq(s_event_count, 0);
  pbl_test_assert_eq(s_set_audio_count, 0);
  pbl_test_assert(!bt_handsfree_is_connected());
}

PBL_TEST(bt_handsfree, link_events_change_nothing) {
  prv_init(true);

  prv_link_event(PBL_BT_LINK_EVENT_UP);
  prv_link_event(PBL_BT_LINK_EVENT_DOWN);
  prv_link_event(PBL_BT_LINK_EVENT_UNTRUSTED);
  prv_link_event(PBL_BT_LINK_EVENT_MODE);

  pbl_test_assert_eq(s_link_starts, 0);
  pbl_test_assert_eq(s_link_stops, 0);
  pbl_test_assert(s_disconnected_addr == nullptr);
}

PBL_TEST(bt_handsfree, classic_pairing_is_refused) {
  struct ble_br_gap_event event = {.type = BLE_BR_GAP_EVENT_USER_CONFIRM};

  prv_init(true);
  memcpy(event.user_confirm.addr, s_phone, sizeof(s_phone));

  s_br_gap_fn(&event, nullptr);
  pbl_test_assert_eq(s_confirm_count, 1);
  pbl_test_assert(!s_confirm_accept);
  pbl_test_assert_mem_eq(s_confirmed_addr, s_phone, sizeof(s_phone));

  // Other events are left to the link.
  event.type = BLE_BR_GAP_EVENT_CONNECT;
  s_br_gap_fn(&event, nullptr);
  pbl_test_assert_eq(s_confirm_count, 1);
}

PBL_TEST(bt_handsfree, tracks_service_and_audio_separately) {
  prv_init(true);
  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_connected_time_ms)]);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_audio_time_ms)]);
  prv_audio_connected();
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_audio_time_ms)]);
  prv_simple(PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_audio_time_ms)]);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_connected_time_ms)]);
  prv_audio_connected();
  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_audio_time_ms)]);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_hfp_connected_time_ms)]);
}

PBL_TEST(bt_handsfree, counts_command_failures) {
  prv_init(true);
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_COMMAND,
    .command = {.result = PBL_BT_HANDSFREE_RESULT_TIMED_OUT, .status = BLE_HS_ETIMEOUT},
  });
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_COMMAND,
    .command = {.result = PBL_BT_HANDSFREE_RESULT_ACCEPTED},
  });
  pbl_test_assert_eq(s_count[PBL_ANALYTICS_KEY(bt_hfp_failure_count)], 1);
}

static int s_dial_count;
static bool s_on_host;
static int s_dial_result;

int ble_br_gap_call(ble_br_gap_call_fn *fn, void *arg) {
  s_on_host = true;
  const int ret = fn(arg);
  s_on_host = false;
  return ret;
}

int pbl_bt_handsfree_dial(const uint8_t *addr, const char *number) {
  pbl_test_assert_str_eq(number, "5550100");
  pbl_test_assert(s_on_host);
  pbl_test_assert(addr == nullptr);
  s_dial_count++;
  if (s_dial_result) {
    // No audio may be accepted before the host has actually sent the dial command.
    prv_audio_connected();
  }
  return s_dial_result;
}

PBL_TEST(bt_handsfree, dial_only_on_idle_service) {
  prv_init(true);
  s_dial_count = 0;
  pbl_test_assert(!bt_handsfree_can_dial());
  prv_simple(PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED);
  s_status.service = true;
  pbl_test_assert(!bt_handsfree_can_dial());
  s_status.can_dial = true;
  pbl_test_assert(bt_handsfree_can_dial());
  pbl_test_assert_eq(bt_handsfree_dial("5550100"), 0);
  pbl_test_assert_eq(s_dial_count, 1);
  prv_call(PBL_BT_HANDSFREE_CALL_OUTGOING, nullptr);
  prv_audio_connected();
  pbl_test_assert_eq(s_set_audio_count, 0);
  prv_call(PBL_BT_HANDSFREE_CALL_IDLE, nullptr);
  ASSERT_EVENTS(PhoneEventType_Outgoing, PhoneEventType_End);
}

PBL_TEST(bt_handsfree, dial_rejection_ends_setup) {
  prv_init(true);
  s_status.service = true;
  pbl_test_assert_eq(bt_handsfree_dial("5550100"), 0);
  prv_hf_event((struct pbl_bt_handsfree_event){
    .type = PBL_BT_HANDSFREE_EVENT_COMMAND,
    .command = {.dial = true, .result = PBL_BT_HANDSFREE_RESULT_REJECTED},
  });
  ASSERT_EVENTS(PhoneEventType_Disconnect);
}

PBL_TEST(bt_handsfree, busy_dial_does_not_claim_audio) {
  prv_init(true);
  s_dial_result = -EBUSY;
  pbl_test_assert_eq(bt_handsfree_dial("5550100"), -EBUSY);
  s_dial_result = 0;
  pbl_test_assert_eq(s_set_audio_count, 1);
  pbl_test_assert(!s_set_audio_on);
  prv_call(PBL_BT_HANDSFREE_CALL_OUTGOING, nullptr);
  pbl_test_assert_eq(s_event_count, 0);
}
