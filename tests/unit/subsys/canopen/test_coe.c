/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "coe.h"
#include "esc_fake.h"

#include <errno.h>
#include <string.h>

#include <pbl/canopen/canopen.h>
#include <pbl/kernel/kernel.h>
#include <pbl/kernel/thread.h>
#include <pbl/util/byteorder.h>

#include <kernel_test.h>
#include <pbl_test.h>

// A CANopen over EtherCAT node on the fake controller, driven by the test as the master.

void pbl_canopen_reset_for_test(void);
void pbl_ethercat_reset_for_test(void);

#define STACK 16384

static struct pbl_canopen s_co;
static uint8_t s_stack[STACK] __attribute__((aligned(8)));
static struct pbl_thread s_thread;
static void (*s_scenario)(void);
static uint8_t s_cnt;
static int s_syncs;
static enum pbl_canopen_nmt_state s_nmt;

static void prv_sync_cb(struct pbl_canopen *co, uint8_t counter, uint32_t cycles, void *arg) {
  s_syncs++;
}

static void prv_nmt_cb(struct pbl_canopen *co, enum pbl_canopen_nmt_state state, void *arg) {
  s_nmt = state;
}

static const struct pbl_canopen_callbacks s_cb = {
  .nmt = prv_nmt_cb,
  .sync = prv_sync_cb,
};

// Send a CoE message and return the reply, past the mailbox header.
static const uint8_t *prv_coe(uint8_t service, const uint8_t *data, uint16_t len) {
  uint8_t msg[64] = {0};
  const uint8_t *reply;

  pbl_put_le16((uint16_t)(service << 12), msg);
  memcpy(&msg[2], data, len);
  s_cnt = (uint8_t)(s_cnt % 7U + 1U);
  ef_mbx_put(PBL_ETHERCAT_MBX_COE, s_cnt, msg, (uint16_t)(len + 2U));
  reply = ef_mbx_take();
  pbl_test_assert_eq(reply[5] & 0x0fU, PBL_ETHERCAT_MBX_COE);

  return &reply[PBL_ETHERCAT_MBX_HDR_LEN];
}

// SDO request, returning the SDO part of the response.
static const uint8_t *prv_sdo(uint8_t cmd, uint16_t index, uint8_t sub, uint32_t val) {
  uint8_t req[8] = {cmd, (uint8_t)index, (uint8_t)(index >> 8), sub};
  const uint8_t *resp;

  pbl_put_le32(val, &req[4]);
  resp = prv_coe(0x2U, req, sizeof(req));
  // Aborts are SDO requests, other answers SDO responses
  pbl_test_assert_eq(pbl_get_le16(resp) >> 12, resp[2] == 0x80 ? 0x2U : 0x3U);

  return &resp[2];
}

static uint32_t prv_sdo_abort(uint8_t cmd, uint16_t index, uint8_t sub, uint32_t val) {
  const uint8_t *resp = prv_sdo(cmd, index, sub, val);

  pbl_test_assert_eq(resp[0], 0x80);
  return pbl_get_le32(&resp[4]);
}

static void prv_entry(void *arg) {
  const struct pbl_canopen_config cfg = {
    .esc = &ef_esc,
    .od = &coe,
    .cb = &s_cb,
  };

  pbl_test_assert_eq(pbl_device_init(&ef_esc.dev), 0);
  pbl_test_assert_eq(pbl_canopen_init(&s_co, &cfg), 0);
  pbl_test_assert_eq(pbl_canopen_start(&s_co), 0);
  ef_sleep(1U);
  s_scenario();
  pbl_test_assert_eq(pbl_canopen_stop(&s_co), 0);
  pbl_test_kernel_stop();
}

static void prv_run(void (*scenario)(void)) {
  const struct pbl_thread_attr attr = {
    .name = "test",
    .entry = prv_entry,
    .prio = 2,
    .privileged = true,
    .stack = s_stack,
    .stack_size = STACK,
  };

  s_scenario = scenario;
  pbl_test_assert_eq(pbl_thread_create(&s_thread, &attr), 0);
  pbl_test_kernel_run();
}

PBL_TEST_SETUP(coe) {
  memset(&s_thread, 0, sizeof(s_thread));
  pbl_canopen_reset_for_test();
  pbl_ethercat_reset_for_test();
  ef_reset(coe.ethercat);
  s_cnt = 0U;
  s_syncs = 0;
  s_nmt = PBL_CANOPEN_NMT_INITIALIZING;
}

PBL_TEST_TEARDOWN(coe) {
}

// ---- tests ------------------------------------------------------------------

PBL_TEST(coe, config) {
  const struct pbl_canopen_config both = {.esc = &ef_esc, .can = (void *)&ef_esc, .od = &coe};
  struct pbl_canopen co;

  // One transport per node
  pbl_test_assert_eq(pbl_canopen_init(&co, &both), -EINVAL);
  // The SII of the dictionary, for controllers that emulate the EEPROM
  pbl_test_assert_gt(coe.ethercat->sii_len, 0x80U);
  pbl_test_assert_eq(pbl_get_le32(&coe.ethercat->sii[0x10]), 0x12345678U);
  pbl_test_assert_eq(coe.ethercat->mbx_out_size, 64U);
}

static void prv_sdo_scenario(void) {
  static const char label[] = "new label!";
  const uint8_t *resp;
  uint8_t req[8 + sizeof(label)];
  char text[128];
  size_t len;
  size_t got;

  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_INIT);
  pbl_test_assert_eq(pbl_canopen_nmt_state(&s_co), PBL_CANOPEN_NMT_STOPPED);
  ef_to_preop();
  pbl_test_assert_eq(s_nmt, PBL_CANOPEN_NMT_PRE_OPERATIONAL);

  // Expedited
  resp = prv_sdo(0x40, 0x1018, 1, 0);
  pbl_test_assert_eq(resp[0], 0x43);
  pbl_test_assert_eq(pbl_get_le32(&resp[4]), 0x12345678U);
  resp = prv_sdo(0x23, COE_VALUE, 0, 0x01020304U);
  pbl_test_assert_eq(resp[0], 0x60);
  pbl_test_assert_eq(pbl_canopen_od_read(&s_co, COE_VALUE, 0, &got, 4U), 4);
  pbl_test_assert_eq((uint32_t)got, 0x01020304U);

  // Normal upload: as much data as the mailbox takes, then segments
  resp = prv_sdo(0x40, COE_LABEL, 0, 0);
  pbl_test_assert_eq(resp[0], 0x41);
  len = pbl_get_le32(&resp[4]);
  pbl_test_assert_eq(len, 80U);
  memcpy(text, &resp[8], 48U);
  got = 48U;
  resp = prv_sdo(0x60, 0, 0, 0);
  pbl_test_assert_eq(resp[0] & 0xe1U, 0x01U);
  memcpy(&text[got], &resp[1], len - got);
  text[len] = '\0';
  pbl_test_assert_eq(strncmp(text, "a label longer than one CoE mailbox", 35), 0);

  // Normal download, the data in the initiate message
  req[0] = 0x21;
  pbl_put_le16(COE_LABEL, &req[1]);
  req[3] = 0;
  pbl_put_le32(sizeof(label) - 1U, &req[4]);
  memcpy(&req[8], label, sizeof(label) - 1U);
  resp = prv_coe(0x2U, req, (uint16_t)(8U + sizeof(label) - 1U));
  pbl_test_assert_eq(resp[2], 0x60);
  pbl_test_assert_eq(pbl_canopen_od_read(&s_co, COE_LABEL, 0, text, sizeof(text)),
                     (int)sizeof(label) - 1);
  pbl_test_assert_eq(memcmp(text, label, sizeof(label) - 1U), 0);

  // Complete access is not supported, nor is SDO information.
  pbl_test_assert_eq(prv_sdo_abort(0x50, 0x1018, 0, 0), 0x06010000U);
  resp = prv_coe(0x8U, (const uint8_t[]){0x01, 0x00, 0x00, 0x00}, 4U);
  pbl_test_assert_eq(pbl_get_le16(resp) >> 12, 0x8U);
  pbl_test_assert_eq(resp[2], 0x07);
  pbl_test_assert_eq(pbl_get_le32(&resp[6]), 0x06010000U);

  // Back to Init: no more mailbox, stopped
  ef_request(PBL_ESC_AL_STATE_INIT);
  pbl_test_assert_eq(s_nmt, PBL_CANOPEN_NMT_STOPPED);
}

PBL_TEST(coe, sdo) {
  prv_run(prv_sdo_scenario);
}

static void prv_pdo_scenario(void) {
  const struct pbl_ethercat_device *dev = coe.ethercat;
  uint8_t output = 0U;
  int16_t setpoint = 0;
  const uint8_t *msg;

  ef_to_preop();

  // Two TxPDOs assigned by default, seven bytes of inputs: only the first one now.
  pbl_test_assert_eq(prv_sdo(0x2f, 0x1c13, 0, 1)[0], 0x60);
  ef_config_pd(3U, 7U);
  ef_request(PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_PREOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_INVALID_INPUT_CONFIG);
  ef_config_pd(3U, 5U);
  ef_request(PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_SAFEOP);

  // Inputs from the dictionary, the SYNC callback first
  pbl_test_assert_eq(s_syncs, 1);
  pbl_test_assert_eq(ef_mem[dev->pd_in_start], 0x11);
  pbl_test_assert_eq(pbl_get_le32(&ef_mem[dev->pd_in_start + 1U]), 0xaabbccddU);

  // The layout is fixed past PreOp.
  pbl_test_assert_eq(prv_sdo_abort(0x2f, 0x1c13, 0, 2), 0x08000022U);
  pbl_test_assert_eq(prv_sdo_abort(0x2f, 0x1a00, 0, 1), 0x08000022U);

  // Outputs written to the dictionary in Op only
  ef_mem[dev->pd_out_start] = 0x55;
  pbl_put_le16(0x1234U, &ef_mem[dev->pd_out_start + 1U]);
  ef_raise(PBL_ESC_AL_EVENT_SM(2));
  pbl_test_assert_eq(pbl_canopen_od_read(&s_co, COE_OUTPUT, 0, &output, 1U), 1);
  pbl_test_assert_eq(output, 0);
  ef_request(PBL_ESC_AL_STATE_OP);
  pbl_test_assert_eq(s_nmt, PBL_CANOPEN_NMT_OPERATIONAL);
  ef_raise(PBL_ESC_AL_EVENT_SM(2));
  pbl_test_assert_eq(pbl_canopen_od_read(&s_co, COE_OUTPUT, 0, &output, 1U), 1);
  pbl_test_assert_eq(output, 0x55);
  pbl_test_assert_eq(pbl_canopen_od_read(&s_co, COE_SETPOINT, 0, &setpoint, 2U), 2);
  pbl_test_assert_eq(setpoint, 0x1234);

  // Emergency messages in the mailbox
  pbl_test_assert_eq(pbl_canopen_emcy_raise(&s_co, 0x5000U, 0U, nullptr), 0);
  ef_sleep(1U);
  msg = ef_mbx_take();
  pbl_test_assert_eq(pbl_get_le16(&msg[PBL_ETHERCAT_MBX_HDR_LEN]) >> 12, 0x1U);
  pbl_test_assert_eq(pbl_get_le16(&msg[PBL_ETHERCAT_MBX_HDR_LEN + 2U]), 0x5000U);
  pbl_test_assert_eq(msg[PBL_ETHERCAT_MBX_HDR_LEN + 4U], 0x01);

  // Out of Op: pre-operational again
  ef_request(PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(s_nmt, PBL_CANOPEN_NMT_PRE_OPERATIONAL);
}

PBL_TEST(coe, pdo) {
  prv_run(prv_pdo_scenario);
}
