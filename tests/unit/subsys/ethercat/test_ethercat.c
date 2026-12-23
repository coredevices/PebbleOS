/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "esc_fake.h"

#include <errno.h>
#include <string.h>

#include <pbl/ethercat/ethercat.h>
#include <pbl/kernel/kernel.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>

#include <kernel_test.h>
#include <pbl_test.h>

// A device on a fake controller, driven by the test as the master.

void pbl_ethercat_reset_for_test(void);

#define STACK 16384

#define MBX_SIZE 64U
#define MBX_OUT  0x1000U
#define MBX_IN   0x1040U
#define PD_OUT   0x1080U
#define PD_IN    0x1100U

#define OUT_LEN 4U
#define IN_LEN  6U

static struct pbl_ethercat s_ec;
static void (*s_scenario)(void);
static uint8_t s_stack[STACK] __attribute__((aligned(8)));
static struct pbl_thread s_thread;

static int s_states;
static uint8_t s_from;
static uint8_t s_to;
static uint16_t s_refuse;
static int s_outputs;
static uint8_t s_out[OUT_LEN];
static int s_inputs;
static int s_coe;
static uint8_t s_coe_msg[MBX_SIZE];
static size_t s_coe_len;

static const struct pbl_ethercat_device s_dev = {
  .mbx_out_start = MBX_OUT,
  .mbx_out_size = MBX_SIZE,
  .mbx_in_start = MBX_IN,
  .mbx_in_size = MBX_SIZE,
  .pd_out_start = PD_OUT,
  .pd_in_start = PD_IN,
};

// ---- device -----------------------------------------------------------------

static uint16_t prv_state_cb(struct pbl_ethercat *ec, uint8_t from, uint8_t to, void *arg) {
  s_states++;
  s_from = from;
  s_to = to;
  if (to == PBL_ESC_AL_STATE_SAFEOP && from == PBL_ESC_AL_STATE_PREOP) {
    pbl_test_assert_eq(pbl_ethercat_set_pd_size(ec, OUT_LEN, IN_LEN), 0);
  }

  return to > from ? s_refuse : PBL_ETHERCAT_AL_NO_ERROR;
}

static void prv_outputs_cb(struct pbl_ethercat *ec, const uint8_t *data, size_t len, void *arg) {
  pbl_test_assert_eq(len, OUT_LEN);
  memcpy(s_out, data, len);
  s_outputs++;
}

static void prv_inputs_cb(struct pbl_ethercat *ec, uint8_t *data, size_t len, void *arg) {
  pbl_test_assert_eq(len, IN_LEN);
  s_inputs++;
  for (size_t i = 0U; i < len; i++) {
    data[i] = (uint8_t)(s_inputs + i);
  }
}

static void prv_coe_cb(struct pbl_ethercat *ec, const uint8_t *data, size_t len, void *arg) {
  s_coe++;
  memcpy(s_coe_msg, data, len);
  s_coe_len = len;
  // Echo, past a marker
  uint8_t reply[8] = {0xee};

  memcpy(&reply[1], data, len < 7U ? len : 7U);
  pbl_test_assert_eq(pbl_ethercat_mbx_send(ec, PBL_ETHERCAT_MBX_COE, reply, sizeof(reply)), 0);
}

static const struct pbl_ethercat_callbacks s_cb = {
  .state = prv_state_cb,
  .outputs = prv_outputs_cb,
  .inputs = prv_inputs_cb,
};

static const struct pbl_ethercat_mbx_handler s_coe_handler = {
  .type = PBL_ETHERCAT_MBX_COE,
  .receive = prv_coe_cb,
};

static void prv_entry(void *arg) {
  const struct pbl_ethercat_config cfg = {
    .esc = &ef_esc,
    .dev = &s_dev,
    .cb = &s_cb,
  };

  pbl_test_assert_eq(pbl_device_init(&ef_esc.dev), 0);
  pbl_test_assert_eq(pbl_ethercat_init(&s_ec, &cfg), 0);
  pbl_test_assert_eq(pbl_ethercat_mbx_register(&s_ec, &s_coe_handler), 0);
  pbl_test_assert_eq(pbl_ethercat_mbx_register(&s_ec, &s_coe_handler), -EALREADY);
  pbl_test_assert_eq(pbl_ethercat_start(&s_ec), 0);
  ef_sleep(1U);
  s_scenario();
  pbl_test_assert_eq(pbl_ethercat_stop(&s_ec), 0);
  pbl_test_assert(!ef_irq_enabled);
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

PBL_TEST_SETUP(ethercat) {
  memset(&s_thread, 0, sizeof(s_thread));
  pbl_ethercat_reset_for_test();
  ef_reset(&s_dev);
  s_states = 0;
  s_refuse = PBL_ETHERCAT_AL_NO_ERROR;
  s_outputs = 0;
  s_inputs = 0;
  s_coe = 0;
}

PBL_TEST_TEARDOWN(ethercat) {
}

// ---- tests ------------------------------------------------------------------

static void prv_states(void) {
  pbl_test_assert(ef_irq_enabled);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_INIT);

  // Mailbox SyncManagers not configured
  ef_request(PBL_ESC_AL_STATE_PREOP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_INIT | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_INVALID_MBX_CONFIG);

  // Ignored until acknowledged
  ef_config_mbx();
  ef_request(PBL_ESC_AL_STATE_PREOP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_INIT | PBL_ESC_AL_STATE_ERROR);
  ef_request(PBL_ESC_AL_STATE_PREOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_PREOP);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_NO_ERROR);
  pbl_test_assert_eq(s_to, PBL_ESC_AL_STATE_PREOP);
  pbl_test_assert_eq(pbl_ethercat_state(&s_ec), PBL_ESC_AL_STATE_PREOP);

  // One step up at a time
  ef_request(PBL_ESC_AL_STATE_OP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_PREOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_INVALID_STATE_CHANGE);
  ef_request(PBL_ESC_AL_STATE_PREOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_PREOP);

  // Unknown states and bootstrap
  ef_request(0x05U | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_UNKNOWN_STATE);
  ef_request(PBL_ESC_AL_STATE_INIT | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_INIT);
  ef_request(PBL_ESC_AL_STATE_BOOT);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_BOOT_NOT_SUPPORTED);
  ef_request(PBL_ESC_AL_STATE_INIT | PBL_ESC_AL_STATE_ERROR);

  // Process data SyncManagers that do not match the sizes
  ef_to_preop();
  ef_sm(2, PD_OUT, OUT_LEN + 1U, PBL_ESC_SM_CONTROL_BUFFERED | PBL_ESC_SM_CONTROL_WRITE, true);
  ef_request(PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_PREOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_INVALID_OUTPUT_CONFIG);
  // The application is told the change was taken back.
  pbl_test_assert_eq(s_from, PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(s_to, PBL_ESC_AL_STATE_PREOP);
  ef_config_pd(OUT_LEN, IN_LEN);
  ef_sm(3, PD_IN, IN_LEN, PBL_ESC_SM_CONTROL_BUFFERED | PBL_ESC_SM_CONTROL_WRITE, true);
  ef_request(PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_INVALID_INPUT_CONFIG);

  // Refused by the application
  ef_config_pd(OUT_LEN, IN_LEN);
  s_refuse = PBL_ETHERCAT_AL_INVALID_OUTPUT_MAPPING;
  ef_request(PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_INVALID_OUTPUT_MAPPING);
  s_refuse = PBL_ETHERCAT_AL_NO_ERROR;
  ef_request(PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_SAFEOP);

  // Down to Init at once
  ef_request(PBL_ESC_AL_STATE_INIT);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_INIT);
  pbl_test_assert_eq(s_from, PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(s_to, PBL_ESC_AL_STATE_INIT);
}

PBL_TEST(ethercat, states) {
  prv_run(prv_states);
}

static void prv_mailbox(void) {
  static const uint8_t req[] = {1, 2, 3, 4, 5};
  const uint8_t *msg;

  // No mailbox in Init
  ef_mbx_put(PBL_ETHERCAT_MBX_COE, 1U, req, sizeof(req));
  pbl_test_assert_eq(s_coe, 0);

  ef_to_preop();
  ef_mbx_put(PBL_ETHERCAT_MBX_COE, 1U, req, sizeof(req));
  pbl_test_assert_eq(s_coe, 1);
  pbl_test_assert_eq(s_coe_len, sizeof(req));
  pbl_test_assert_eq(memcmp(s_coe_msg, req, sizeof(req)), 0);

  msg = ef_mbx_take();
  pbl_test_assert_eq(pbl_get_le16(&msg[0]), 8);
  pbl_test_assert_eq(msg[5] & 0x0fU, PBL_ETHERCAT_MBX_COE);
  pbl_test_assert_eq(msg[5] >> 4, 1);
  pbl_test_assert_eq(msg[6], 0xee);
  pbl_test_assert_eq(msg[7], 1);

  // The same counter again is a repeat
  ef_mbx_put(PBL_ETHERCAT_MBX_COE, 1U, req, sizeof(req));
  pbl_test_assert_eq(s_coe, 1);

  // Replies queue while the master has not read the mailbox.
  ef_mbx_put(PBL_ETHERCAT_MBX_COE, 2U, req, sizeof(req));
  ef_mbx_put(PBL_ETHERCAT_MBX_COE, 3U, req, sizeof(req));
  pbl_test_assert_eq(s_coe, 3);
  msg = ef_mbx_take();
  pbl_test_assert_eq(msg[5] >> 4, 2);
  msg = ef_mbx_take();
  pbl_test_assert_eq(msg[5] >> 4, 3);
  pbl_test_assert(!ef_mbx_full());
  // Nothing more to send: the read event, still raised, is masked.
  pbl_test_assert_ne(ef_events & PBL_ESC_AL_EVENT_SM(1), 0U);
  pbl_test_assert_eq(pbl_get_le32(&ef_mem[PBL_ESC_REG_AL_EVENT_MASK]) & PBL_ESC_AL_EVENT_SM(1), 0U);

  // Sent from another thread, with no event pending
  pbl_test_assert_eq(pbl_ethercat_mbx_send(&s_ec, PBL_ETHERCAT_MBX_COE, req, 2U), 0);
  ef_sleep(1U);
  msg = ef_mbx_take();
  pbl_test_assert_eq(pbl_get_le16(&msg[0]), 2);

  // Unsupported protocol
  ef_mbx_put(PBL_ETHERCAT_MBX_FOE, 4U, req, sizeof(req));
  msg = ef_mbx_take();
  pbl_test_assert_eq(msg[5] & 0x0fU, PBL_ETHERCAT_MBX_ERR);
  pbl_test_assert_eq(pbl_get_le16(&msg[6]), 0x0001);
  pbl_test_assert_eq(pbl_get_le16(&msg[8]), 0x0002);

  // Lost reply: the master toggles the repeat request.
  ef_mem[PBL_ESC_REG_SM(1) + PBL_ESC_SM_ACTIVATE] ^= PBL_ESC_SM_ACTIVATE_REPEAT;
  ef_raise(PBL_ESC_AL_EVENT_SM_CHANGE);
  msg = ef_mbx_take();
  pbl_test_assert_eq(msg[5] & 0x0fU, PBL_ETHERCAT_MBX_ERR);
  pbl_test_assert_eq(ef_mem[PBL_ESC_REG_SM(1) + PBL_ESC_SM_PDI_CONTROL] & PBL_ESC_SM_PDI_REPEAT_ACK,
                     PBL_ESC_SM_PDI_REPEAT_ACK);

  // Nothing goes out once back in Init.
  ef_request(PBL_ESC_AL_STATE_INIT);
  pbl_test_assert_eq(pbl_ethercat_mbx_send(&s_ec, PBL_ETHERCAT_MBX_COE, req, 1U), -ENOTCONN);
  pbl_test_assert_eq(pbl_ethercat_mbx_send(&s_ec, PBL_ETHERCAT_MBX_COE, req,
                                           MBX_SIZE - PBL_ETHERCAT_MBX_HDR_LEN + 1U),
                     -EMSGSIZE);
}

PBL_TEST(ethercat, mailbox) {
  prv_run(prv_mailbox);
}

static void prv_process_data(void) {
  static const uint8_t out[OUT_LEN] = {0x11, 0x22, 0x33, 0x44};

  ef_to_preop();
  ef_config_pd(OUT_LEN, IN_LEN);
  ef_request(PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_SAFEOP);
  // Inputs written on entering SafeOp
  pbl_test_assert_eq(s_inputs, 1);
  pbl_test_assert_eq(ef_mem[PD_IN], 1);

  // Outputs ignored in SafeOp, inputs still updated
  memcpy(&ef_mem[PD_OUT], out, sizeof(out));
  ef_raise(PBL_ESC_AL_EVENT_SM(2));
  pbl_test_assert_eq(s_outputs, 0);
  pbl_test_assert_eq(s_inputs, 2);
  pbl_test_assert_eq(ef_mem[PD_IN + 5U], 7);

  ef_request(PBL_ESC_AL_STATE_OP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_OP);
  ef_raise(PBL_ESC_AL_EVENT_SM(2));
  pbl_test_assert_eq(s_outputs, 1);
  pbl_test_assert_eq(memcmp(s_out, out, sizeof(out)), 0);
  pbl_test_assert_eq(s_inputs, 3);

  // A local error drops to SafeOp
  pbl_test_assert_eq(pbl_ethercat_error(&s_ec, PBL_ETHERCAT_AL_SYNC_ERROR), 0);
  ef_sleep(1U);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_SYNC_ERROR);
  pbl_test_assert_eq(s_to, PBL_ESC_AL_STATE_SAFEOP);
  ef_raise(PBL_ESC_AL_EVENT_SM(2));
  pbl_test_assert_eq(s_outputs, 1);

  ef_request(PBL_ESC_AL_STATE_OP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_OP);

  // Outputs watchdog
  ef_mem[PBL_ESC_REG_SM(2) + PBL_ESC_SM_CONTROL] |= PBL_ESC_SM_CONTROL_WD;
  ef_mem[PBL_ESC_REG_WD_STATUS_PD] = 1U;
  ef_request(PBL_ESC_AL_STATE_SAFEOP);
  ef_request(PBL_ESC_AL_STATE_OP);
  ef_sleep(3U * CONFIG_ETHERCAT_WD_POLL_MS);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_OP);
  ef_mem[PBL_ESC_REG_WD_STATUS_PD] = 0U;
  ef_sleep(3U * CONFIG_ETHERCAT_WD_POLL_MS);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_SM_WATCHDOG);
}

PBL_TEST(ethercat, process_data) {
  prv_run(prv_process_data);
}

static void prv_dc(void) {
  uint8_t cycle[4];

  ef_to_preop();
  ef_config_pd(OUT_LEN, IN_LEN);
  ef_mem[PBL_ESC_REG_DC_ACTIVATION] = 0x03U;
  pbl_put_le32(100000U, cycle);
  memcpy(&ef_mem[PBL_ESC_REG_DC_SYNC0_CYCLE], cycle, sizeof(cycle));
  ef_request(PBL_ESC_AL_STATE_SAFEOP);
  pbl_test_assert_eq(ef_status_code(), PBL_ETHERCAT_AL_DC_SYNC0_CYCLE);

  pbl_put_le32(1000000U, cycle);
  memcpy(&ef_mem[PBL_ESC_REG_DC_SYNC0_CYCLE], cycle, sizeof(cycle));
  ef_request(PBL_ESC_AL_STATE_SAFEOP | PBL_ESC_AL_STATE_ERROR);
  ef_request(PBL_ESC_AL_STATE_OP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_OP);

  // Cycles on SYNC0, not on the outputs
  ef_raise(PBL_ESC_AL_EVENT_SM(2));
  pbl_test_assert_eq(s_outputs, 0);
  ef_raise(PBL_ESC_AL_EVENT_SYNC0);
  pbl_test_assert_eq(s_outputs, 1);
}

PBL_TEST(ethercat, dc) {
  prv_run(prv_dc);
}
