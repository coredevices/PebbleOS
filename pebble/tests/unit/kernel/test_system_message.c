/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/work.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <kernel/events.h>
#include <kernel/language_pack_protocol.h>
#include <kernel/system_message.h>
#include <pbl_test.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <system/reboot_reason.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(bool, pbl_pp_session_has_capability, const struct pbl_pp_session *,
                enum pbl_pp_capability);
FAKE_VOID_FUNC(language_pack_protocol_handle_list, struct pbl_pp_session *, const uint8_t *,
               size_t);
FAKE_VOID_FUNC(language_pack_protocol_handle_remove, struct pbl_pp_session *, const uint8_t *,
               size_t);
FAKE_VOID_FUNC(language_pack_protocol_handle_select, struct pbl_pp_session *, const uint8_t *,
               size_t);
FAKE_VALUE_FUNC(bool, pbl_delayed_work_schedule, struct pbl_workq *, struct pbl_delayed_work *,
                pbl_timeout_t);

void sys_msg_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                   size_t length);

static struct pbl_pp_session *s_system_session = (struct pbl_pp_session *)0x5e55;

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_system_session;
}

static uint8_t s_sent[64];
static size_t s_sent_length;
static struct pbl_pp_session *s_sent_session;

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                size_t length, uint32_t timeout) {
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_SYSTEM_MESSAGE);
  pbl_test_assert_le(length, sizeof(s_sent));
  memcpy(s_sent, data, length);
  s_sent_length = length;
  s_sent_session = session;
  return 0;
}

static PebbleEvent s_event;
static int s_num_events;

void event_put(PebbleEvent *event) {
  s_event = *event;
  s_num_events++;
}

static bool s_status_valid[2];
static PbInstallStatus s_status[2];

bool pb_storage_get_status(PutBytesObjectType obj_type, PbInstallStatus *status) {
  const int i = (obj_type == ObjectFirmware) ? 0 : 1;
  if (s_status_valid[i]) {
    *status = s_status[i];
  }
  return s_status_valid[i];
}

bool pbl_sys_work_call(pbl_work_call_fn_t fn, void *data) {
  fn(data);
  return true;
}

static RebootReason s_reboot_reason;
static int s_num_reboots;

void reboot_reason_set(RebootReason *reason) {
  s_reboot_reason = *reason;
}

[[noreturn]] void pbl_reboot(void) {
  s_num_reboots++;
  pbl_test_panic();
  pbl_test_fail("unexpected reboot");
  abort();
}

// Deliver a message as the protocol layer does: in a heap buffer of its exact length.
static void prv_receive(const void *data, size_t length) {
  struct pbl_pp_session *session = (struct pbl_pp_session *)0xabc;
  uint8_t *buf = pbl_malloc(length);
  memcpy(buf, data, length);
  sys_msg_protocol_msg_callback(session, buf, length);
  pbl_free(buf);
}

static void prv_receive_type(SystemMessageType type) {
  const uint8_t msg[] = {0x00, type};
  prv_receive(msg, sizeof(msg));
}

PBL_TEST_SETUP(system_message) {
  RESET_FAKE(pbl_pp_session_has_capability);
  RESET_FAKE(language_pack_protocol_handle_list);
  RESET_FAKE(language_pack_protocol_handle_remove);
  RESET_FAKE(language_pack_protocol_handle_select);
  RESET_FAKE(pbl_delayed_work_schedule);
  FFF_RESET_HISTORY();
  s_sent_length = 0;
  s_sent_session = nullptr;
  s_num_events = 0;
  s_event = (PebbleEvent){};
  memset(s_status_valid, 0, sizeof(s_status_valid));
  s_num_reboots = 0;
}

PBL_TEST(system_message, send) {
  system_message_send(SysMsgReconnectRequestStop);
  pbl_test_assert_ptr_eq(s_sent_session, s_system_session);
  pbl_test_assert_eq(s_sent_length, 2);
  pbl_test_assert_eq(s_sent[0], 0x00);
  pbl_test_assert_eq(s_sent[1], SysMsgReconnectRequestStop);
}

PBL_TEST(system_message, send_firmware_start_response) {
  system_message_send_firmware_start_response(FirmwareUpdateStopped);
  pbl_test_assert_eq(s_sent_length, 3);
  const uint8_t expected[] = {0x00, SysMsgFirmwareStartResponse, FirmwareUpdateStopped};
  pbl_test_assert_mem_eq(s_sent, expected, sizeof(expected));
}

PBL_TEST(system_message, firmware_start_legacy) {
  prv_receive_type(SysMsgFirmwareStart);
  pbl_test_assert_eq(s_num_events, 1);
  pbl_test_assert_eq(s_event.type, PEBBLE_SYSTEM_MESSAGE_EVENT);
  pbl_test_assert_eq(s_event.firmware_update.type, PebbleSystemMessageFirmwareUpdateStartLegacy);
  pbl_test_assert_eq(s_event.firmware_update.total_transfer_size, 0);
}

PBL_TEST(system_message, firmware_start_smooth) {
  pbl_pp_session_has_capability_fake.return_val = true;
  const SysMsgSmoothFirmwareStartPayload msg = {
    .type = SysMsgFirmwareStart,
    .bytes_already_transferred = 100,
    .bytes_to_transfer = 900,
  };
  prv_receive(&msg, sizeof(msg));
  pbl_test_assert_eq(pbl_pp_session_has_capability_fake.arg1_val,
                     PBL_PP_CAP_SMOOTH_FW_INSTALL_PROGRESS);
  pbl_test_assert_eq(s_event.firmware_update.type, PebbleSystemMessageFirmwareUpdateStart);
  pbl_test_assert_eq(s_event.firmware_update.bytes_transferred, 100);
  pbl_test_assert_eq(s_event.firmware_update.total_transfer_size, 1000);

  // A short message falls back to the legacy start.
  prv_receive_type(SysMsgFirmwareStart);
  pbl_test_assert_eq(s_event.firmware_update.type, PebbleSystemMessageFirmwareUpdateStartLegacy);
}

PBL_TEST(system_message, firmware_status) {
  prv_receive_type(SysMsgFirmwareStatus);
  pbl_test_assert_eq(s_sent_length, 20);
  pbl_test_assert_eq(s_sent[1], SysMsgFirmwareStatusResponse);
  const uint8_t zeros[16] = {};
  pbl_test_assert_mem_eq(&s_sent[4], zeros, sizeof(zeros));

  s_status_valid[0] = s_status_valid[1] = true;
  s_status[0] = (PbInstallStatus){.num_bytes_written = 1, .crc_of_bytes = 2};
  s_status[1] = (PbInstallStatus){.num_bytes_written = 3, .crc_of_bytes = 4};
  prv_receive_type(SysMsgFirmwareStatus);
  uint32_t fields[4];
  memcpy(fields, &s_sent[4], sizeof(fields));
  // Resources first, then firmware.
  pbl_test_assert_eq(fields[0], 3);
  pbl_test_assert_eq(fields[1], 4);
  pbl_test_assert_eq(fields[2], 1);
  pbl_test_assert_eq(fields[3], 2);
}

PBL_TEST(system_message, firmware_complete_reboots_later) {
  prv_receive_type(SysMsgFirmwareComplete);
  pbl_test_assert_eq(s_event.firmware_update.type, PebbleSystemMessageFirmwareUpdateComplete);
  pbl_test_assert_eq(pbl_delayed_work_schedule_fake.call_count, 1);
  pbl_test_assert_eq(pbl_delayed_work_schedule_fake.arg2_val.ticks, PBL_MSEC(3000).ticks);
  pbl_test_assert_eq(s_num_reboots, 0);

  struct pbl_delayed_work *dwork = pbl_delayed_work_schedule_fake.arg1_val;
  pbl_test_assert_panic(dwork->work.fn(&dwork->work));
  pbl_test_assert_eq(s_num_reboots, 1);
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_SoftwareUpdate);
}

PBL_TEST(system_message, firmware_results) {
  prv_receive_type(SysMsgFirmwareFail);
  pbl_test_assert_eq(s_event.firmware_update.type, PebbleSystemMessageFirmwareUpdateFailed);
  prv_receive_type(SysMsgFirmwareUpToDate);
  pbl_test_assert_eq(s_event.firmware_update.type, PebbleSystemMessageFirmwareUpToDate);
  pbl_test_assert_eq(s_num_events, 2);
}

PBL_TEST(system_message, ignored) {
  prv_receive_type(SysMsgFirmwareAvailable_Deprecated);
  prv_receive_type(SysMsgMAPRetry);
  pbl_test_assert_eq(s_num_events, 0);
  pbl_test_assert_eq(s_sent_length, 0);
}

PBL_TEST(system_message, too_short) {
  const uint8_t msg[] = {0x00};
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(s_num_events, 0);
  pbl_test_assert_eq(s_sent_length, 0);
}

PBL_TEST(system_message, language_packs) {
  const uint8_t list[] = {0x00, SysMsgLanguagePacks, 0x01};
  prv_receive(list, sizeof(list));
  pbl_test_assert_eq(language_pack_protocol_handle_list_fake.call_count, 1);
  pbl_test_assert_eq(language_pack_protocol_handle_list_fake.arg2_val, sizeof(list));

  prv_receive_type(SysMsgLanguagePackRemove);
  pbl_test_assert_eq(language_pack_protocol_handle_remove_fake.call_count, 1);
  prv_receive_type(SysMsgLanguageSelect);
  pbl_test_assert_eq(language_pack_protocol_handle_select_fake.call_count, 1);
}
