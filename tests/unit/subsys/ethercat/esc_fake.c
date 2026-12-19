/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "esc_fake.h"

#include <string.h>

#include <pbl/drivers/esc/driver.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>

#include <kernel_test.h>
#include <pbl_test.h>

// A controller whose memory the test, as the master, reads and writes, raising the AL events a
// controller would.

uint8_t ef_mem[0x2000];
uint32_t ef_events;
bool ef_irq_enabled;

static const struct pbl_ethercat_device *s_dev;

// ---- stubs ------------------------------------------------------------------

void pbl_log_sync(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
                  ...) {
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
}

// ---- fake controller --------------------------------------------------------

static bool prv_covers(uint16_t addr, size_t len, uint16_t reg) {
  return reg >= addr && reg < addr + len;
}

static int prv_init(const struct pbl_esc *esc) {
  return 0;
}

static int prv_read(const struct pbl_esc *esc, uint16_t addr, void *buf, size_t len) {
  pbl_put_le32(ef_events, &ef_mem[PBL_ESC_REG_AL_EVENT]);
  memcpy(buf, &ef_mem[addr], len);

  if (prv_covers(addr, len, PBL_ESC_REG_AL_CONTROL)) {
    ef_events &= ~PBL_ESC_AL_EVENT_CONTROL;
  }
  if (prv_covers(addr, len, s_dev->mbx_out_start + s_dev->mbx_out_size - 1U)) {
    ef_events &= ~PBL_ESC_AL_EVENT_SM(0);
  }
  if (prv_covers(addr, len, PBL_ESC_REG_SM(1) + PBL_ESC_SM_ACTIVATE)) {
    ef_events &= ~PBL_ESC_AL_EVENT_SM_CHANGE;
  }
  if (prv_covers(addr, len, s_dev->pd_out_start)) {
    ef_events &= ~PBL_ESC_AL_EVENT_SM(2);
  }
  if (prv_covers(addr, len, PBL_ESC_REG_DC_SYNC0_STATUS)) {
    ef_events &= ~PBL_ESC_AL_EVENT_SYNC0;
  }

  return 0;
}

static int prv_write(const struct pbl_esc *esc, uint16_t addr, const void *buf, size_t len) {
  memcpy(&ef_mem[addr], buf, len);

  // Events of SyncManagers the master reads clear when the PDI writes their first byte.
  if (prv_covers(addr, len, s_dev->mbx_in_start)) {
    ef_events &= ~PBL_ESC_AL_EVENT_SM(1);
  }
  if (prv_covers(addr, len, s_dev->mbx_in_start + s_dev->mbx_in_size - 1U)) {
    ef_mem[PBL_ESC_REG_SM(1) + PBL_ESC_SM_STATUS] |= PBL_ESC_SM_STATUS_MBX_FULL;
  }

  return 0;
}

static int prv_set_events(const struct pbl_esc *esc, bool enable) {
  ef_irq_enabled = enable;
  return 0;
}

static const struct pbl_esc_ops s_ops = {
  .init = prv_init,
  .read = prv_read,
  .write = prv_write,
  .set_events = prv_set_events,
};

PBL_ESC_STATE_DEFINE(ef_esc);
const struct pbl_esc ef_esc = PBL_ESC_INIT(ef_esc, "esc", nullptr, &s_ops, sizeof(ef_mem));

// ---- master -----------------------------------------------------------------

void ef_sleep(uint32_t ms) {
  pbl_thread_sleep(PBL_MSEC(ms));
}

void ef_raise(uint32_t events) {
  ef_events |= events;
  if ((ef_events & pbl_get_le32(&ef_mem[PBL_ESC_REG_AL_EVENT_MASK])) != 0U && ef_irq_enabled) {
    pbl_test_isr_enter();
    pbl_esc_report_events(&ef_esc, PBL_ESC_EVENT_IRQ);
    pbl_test_isr_exit();
  }
  ef_sleep(1U);
}

uint8_t ef_status(void) {
  return ef_mem[PBL_ESC_REG_AL_STATUS];
}

uint16_t ef_status_code(void) {
  return pbl_get_le16(&ef_mem[PBL_ESC_REG_AL_STATUS_CODE]);
}

void ef_request(uint8_t control) {
  pbl_put_le16(control, &ef_mem[PBL_ESC_REG_AL_CONTROL]);
  ef_raise(PBL_ESC_AL_EVENT_CONTROL);
}

void ef_sm(uint8_t n, uint16_t start, uint16_t len, uint8_t control, bool enable) {
  uint8_t *sm = &ef_mem[PBL_ESC_REG_SM(n)];

  pbl_put_le16(start, &sm[PBL_ESC_SM_START]);
  pbl_put_le16(len, &sm[PBL_ESC_SM_LEN]);
  sm[PBL_ESC_SM_CONTROL] = control;
  sm[PBL_ESC_SM_ACTIVATE] = enable ? PBL_ESC_SM_ACTIVATE_ENABLE : 0U;
}

void ef_config_mbx(void) {
  ef_sm(0, s_dev->mbx_out_start, s_dev->mbx_out_size,
        PBL_ESC_SM_CONTROL_MAILBOX | PBL_ESC_SM_CONTROL_WRITE, true);
  ef_sm(1, s_dev->mbx_in_start, s_dev->mbx_in_size,
        PBL_ESC_SM_CONTROL_MAILBOX | PBL_ESC_SM_CONTROL_READ, true);
}

void ef_config_pd(uint16_t out_len, uint16_t in_len) {
  ef_sm(2, s_dev->pd_out_start, out_len, PBL_ESC_SM_CONTROL_BUFFERED | PBL_ESC_SM_CONTROL_WRITE,
        out_len > 0U);
  ef_sm(3, s_dev->pd_in_start, in_len, PBL_ESC_SM_CONTROL_BUFFERED | PBL_ESC_SM_CONTROL_READ,
        in_len > 0U);
}

void ef_mbx_put(uint8_t type, uint8_t cnt, const uint8_t *data, uint16_t len) {
  uint8_t *mbx = &ef_mem[s_dev->mbx_out_start];

  memset(mbx, 0, s_dev->mbx_out_size);
  pbl_put_le16(len, mbx);
  mbx[5] = (uint8_t)(type | (cnt << 4));
  memcpy(&mbx[PBL_ETHERCAT_MBX_HDR_LEN], data, len);
  ef_raise(PBL_ESC_AL_EVENT_SM(0));
}

// Take the message the device wrote to its send mailbox, which must have one.
const uint8_t *ef_mbx_take(void) {
  static uint8_t msg[1024];

  pbl_test_assert_ne(ef_mem[PBL_ESC_REG_SM(1) + PBL_ESC_SM_STATUS] & PBL_ESC_SM_STATUS_MBX_FULL, 0);
  memcpy(msg, &ef_mem[s_dev->mbx_in_start], s_dev->mbx_in_size);
  ef_mem[PBL_ESC_REG_SM(1) + PBL_ESC_SM_STATUS] &= (uint8_t)~PBL_ESC_SM_STATUS_MBX_FULL;
  ef_raise(PBL_ESC_AL_EVENT_SM(1));

  return msg;
}

bool ef_mbx_full(void) {
  return (ef_mem[PBL_ESC_REG_SM(1) + PBL_ESC_SM_STATUS] & PBL_ESC_SM_STATUS_MBX_FULL) != 0U;
}

void ef_to_preop(void) {
  ef_config_mbx();
  ef_request(PBL_ESC_AL_STATE_PREOP);
  pbl_test_assert_eq(ef_status(), PBL_ESC_AL_STATE_PREOP);
}

void ef_reset(const struct pbl_ethercat_device *dev) {
  s_dev = dev;
  memset(ef_mem, 0, sizeof(ef_mem));
  ef_events = 0U;
  ef_irq_enabled = false;
}
