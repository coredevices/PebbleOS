/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbl/drivers/usb/udc/driver.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/work.h>
#include <pbl/usb/usb.h>
#include <pbl/usb/usbd.h>

#include <pbl_test.h>

// A controller of FAKE_NUM_EPS endpoints, with FAKE_CAPS, as fast as FAKE_MAX_SPEED
#ifndef FAKE_NUM_EPS
#define FAKE_NUM_EPS 8U
#endif
#ifndef FAKE_CAPS
#define FAKE_CAPS 0U
#endif
#ifndef FAKE_MAX_SPEED
#define FAKE_MAX_SPEED PBL_UDC_SPEED_FULL
#endif

static const struct pbl_udc s_udc = {
  .num_eps = FAKE_NUM_EPS,
  .max_speed = FAKE_MAX_SPEED,
  .caps = FAKE_CAPS,
};
const struct pbl_udc *const UDC = &s_udc;

// The speed the bus runs at
static enum pbl_udc_speed s_speed = PBL_UDC_SPEED_FULL;

static const struct pbl_udc_callbacks *s_cb;
static uint8_t s_in[4096];
static size_t s_in_len;
static bool s_stalled;
// Halted endpoints other than 0, by number, OUT then IN
static bool s_ep_halted[2][16];
static bool s_connected;
// Enabled endpoints, by number, OUT then IN
static bool s_enabled_eps[2][16];
// Length of the last transfer queued on each endpoint, by number, OUT then IN; -1 for none
static int s_queued[2][16];
// What the last transfer queued on each endpoint holds, up to 64 bytes
static uint8_t s_queued_data[2][16][64];
// The buffer of the last transfer queued on each endpoint, by number, OUT then IN
static void *s_queued_buf[2][16];
// An endpoint whose transfers fail to queue with -EBUSY, or 0 for none
static uint8_t s_fail_ep;
// An endpoint the controller refuses to enable, or -1
static int s_ep_refused = -1;
// An endpoint whose transfer ends, as from the interrupt, while another one is disabled, or 0
static uint8_t s_xfer_on_disable;

// The buffer of the data stage of the last OUT control request
static void *s_ep0_out_buf;
// Whether work for the system work queue waits in s_deferred, for the test to run it
static bool s_defer_sys_workq;
static struct pbl_work *s_deferred;

// The stack's work runs at once: a request is answered before its event returns
bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  if (s_defer_sys_workq && q == &pbl_sys_workq) {
    s_deferred = work;
    return true;
  }
  work->fn(work);
  return true;
}

[[maybe_unused]] static void prv_run_deferred(void) {
  struct pbl_work *work = s_deferred;

  s_deferred = nullptr;
  if (work != nullptr) {
    work->fn(work);
  }
}

void pbl_workq_thread(void *arg) {
}

void pbl_thread_sleep(pbl_timeout_t timeout) {
}

int pbl_device_init(const struct pbl_device *dev) {
  return 0;
}

int pbl_udc_init(const struct pbl_udc *udc) {
  return 0;
}

uint8_t pbl_udc_num_eps(const struct pbl_udc *udc) {
  return udc->num_eps;
}

enum pbl_udc_speed pbl_udc_max_speed(const struct pbl_udc *udc) {
  return udc->max_speed;
}

uint8_t pbl_udc_caps(const struct pbl_udc *udc) {
  return udc->caps;
}

void pbl_udc_register(const struct pbl_udc *udc, const struct pbl_udc_callbacks *cb, void *arg) {
  s_cb = cb;
}

int pbl_udc_enable(const struct pbl_udc *udc) {
  s_connected = true;
  return 0;
}

int pbl_udc_disable(const struct pbl_udc *udc) {
  return 0;
}

bool pbl_udc_vbus_present(const struct pbl_udc *udc) {
  return true;
}

int pbl_udc_wakeup(const struct pbl_udc *udc) {
  return 0;
}

enum pbl_udc_speed pbl_udc_speed(const struct pbl_udc *udc) {
  return s_speed;
}

int pbl_udc_set_address(const struct pbl_udc *udc, uint8_t addr) {
  return 0;
}

int pbl_udc_ep_enable(const struct pbl_udc *udc, uint8_t ep, enum pbl_udc_ep_type type,
                      uint16_t mps) {
  bool in = (ep & PBL_UDC_EP_IN) != 0U;
  uint8_t n = ep & ~PBL_UDC_EP_IN;

  pbl_test_assert(n < FAKE_NUM_EPS);
  if (ep == s_ep_refused) {
    return -EINVAL;
  }
  if (n != 0U && (FAKE_CAPS & PBL_UDC_CAP_EP_ONE_DIR) != 0U) {
    pbl_test_assert(!s_enabled_eps[!in][n]);
  }
  s_enabled_eps[in][n] = true;
  return 0;
}

int pbl_udc_ep_disable(const struct pbl_udc *udc, uint8_t ep) {
  s_enabled_eps[(ep & PBL_UDC_EP_IN) != 0U][ep & ~PBL_UDC_EP_IN] = false;
  if (s_xfer_on_disable != 0U && ep != s_xfer_on_disable) {
    s_cb->xfer_done(UDC, s_xfer_on_disable, 1, nullptr);
  }
  return 0;
}

int pbl_udc_ep_set_halt(const struct pbl_udc *udc, uint8_t ep, bool halt) {
  if ((ep & ~PBL_UDC_EP_IN) != 0U) {
    s_ep_halted[(ep & PBL_UDC_EP_IN) != 0U][ep & ~PBL_UDC_EP_IN] = halt;
  } else {
    s_stalled |= halt;
  }
  return 0;
}

int pbl_udc_ep_queue(const struct pbl_udc *udc, uint8_t ep, void *buf, size_t len) {
  if (ep == s_fail_ep && ep != 0U) {
    return -EBUSY;
  }
  if ((ep & ~PBL_UDC_EP_IN) != 0U) {
    bool in = (ep & PBL_UDC_EP_IN) != 0U;
    uint8_t n = ep & ~PBL_UDC_EP_IN;

    s_queued[in][n] = (int)len;
    s_queued_buf[in][n] = buf;
    if (buf != nullptr) {
      memcpy(s_queued_data[in][n], buf, len < 64U ? len : 64U);
    }
  }
  if (ep == 0U) {
    s_ep0_out_buf = buf;
  }
  if (ep == PBL_UDC_EP_IN && len != 0U) {
    pbl_test_assert(len <= sizeof(s_in));
    memcpy(s_in, buf, len);
    s_in_len = len;
  }
  return 0;
}

// A control request: the length of an IN data stage, or -1 when the device stalls
static int prv_request(uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint16_t length) {
  uint8_t setup[8] = {
    type,
    req,
    (uint8_t)value,
    (uint8_t)(value >> 8),
    (uint8_t)index,
    (uint8_t)(index >> 8),
    (uint8_t)length,
    (uint8_t)(length >> 8),
  };

  s_in_len = 0U;
  s_stalled = false;
  pbl_test_assert(s_cb != nullptr);
  s_cb->event(UDC, PBL_UDC_EVENT_SETUP, setup, nullptr);

  return s_stalled ? -1 : (int)s_in_len;
}

// An OUT control request with len bytes of data: 0, or -1 when the device stalls
[[maybe_unused]] static int prv_request_out(uint8_t type, uint8_t req, uint16_t value,
                                            uint16_t index, const void *data, uint16_t len) {
  s_ep0_out_buf = nullptr;
  if (prv_request(type, req, value, index, len) < 0) {
    return -1;
  }
  pbl_test_assert(s_ep0_out_buf != nullptr);
  memcpy(s_ep0_out_buf, data, len);
  s_cb->xfer_done(UDC, 0U, (int)len, nullptr);
  return s_stalled ? -1 : 0;
}

[[maybe_unused]] static int prv_request_in(uint8_t type, uint8_t req, uint16_t value,
                                           uint16_t index, uint16_t length) {
  return prv_request(PBL_USB_DIR_IN | type, req, value, index, length);
}

[[maybe_unused]] static int prv_get_descriptor(uint8_t type, uint8_t index) {
  return prv_request_in(PBL_USB_TYPE_STANDARD | PBL_USB_RECIP_DEVICE, PBL_USB_REQ_GET_DESCRIPTOR,
                        (uint16_t)((type << 8) | index), 0U, 0xffffU);
}

[[maybe_unused]] static int prv_vendor(uint8_t req, uint16_t value, uint16_t index) {
  return prv_request_in(PBL_USB_TYPE_VENDOR | PBL_USB_RECIP_DEVICE, req, value, index, 0xffffU);
}

[[maybe_unused]] static uint16_t prv_le16(size_t off) {
  return (uint16_t)(s_in[off] | (s_in[off + 1U] << 8));
}

// The UTF-16LE string of len bytes at off, as ASCII, its null characters as '|'
[[maybe_unused]] static void prv_assert_utf16(size_t off, size_t len, const char *expected) {
  char str[128] = {0};

  pbl_test_assert(len / 2U < sizeof(str));
  for (size_t i = 0U; i < len / 2U; i++) {
    pbl_test_assert_eq(s_in[off + 2U * i + 1U], 0);
    str[i] = s_in[off + 2U * i] != 0U ? (char)s_in[off + 2U * i] : '|';
  }
  pbl_test_assert_str_eq(str, expected);
}

[[maybe_unused]] static const uint8_t s_ms_os_20_uuid[16] = {
  0xdf, 0x60, 0xdd, 0xd8, 0x89, 0x45, 0xc7, 0x4c, 0x9c, 0xd2, 0x65, 0x9d, 0x9e, 0x64, 0x8a, 0x9f,
};

[[maybe_unused]] static const uint8_t s_webusb_uuid[16] = {
  0x38, 0xb6, 0x08, 0x34, 0xa9, 0x09, 0xa0, 0x47, 0x8b, 0xfd, 0xa0, 0x76, 0x88, 0x15, 0xb6, 0x65,
};

#define GUID "{DE07B10A-24B5-440C-A638-F3855BEB7979}"

// The compatible ID and registry property of a WinUSB function, at off
[[maybe_unused]] static void prv_assert_winusb(size_t off) {
  static const uint8_t compat[20] = {20, 0, 3, 0, 'W', 'I', 'N', 'U', 'S', 'B'};

  pbl_test_assert_mem_eq(&s_in[off], compat, sizeof(compat));
  off += sizeof(compat);

  pbl_test_assert_eq(prv_le16(off), 132);
  pbl_test_assert_eq(prv_le16(off + 2U), 4);
  pbl_test_assert_eq(prv_le16(off + 4U), 7);
  pbl_test_assert_eq(prv_le16(off + 6U), 42);
  prv_assert_utf16(off + 8U, 42U, "DeviceInterfaceGUIDs|");
  pbl_test_assert_eq(prv_le16(off + 50U), 80);
  prv_assert_utf16(off + 52U, 80U, GUID "||");
}

// BOS with the USB 2.0 extension, MS OS 2.0 for a set of set_len bytes, and WebUSB
[[maybe_unused]] static void prv_assert_bos(uint16_t set_len) {
  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_BOS, 0U), 64);
  pbl_test_assert_eq(s_in[0], 5);
  pbl_test_assert_eq(s_in[1], 0x0f);
  pbl_test_assert_eq(prv_le16(2U), 64);
  pbl_test_assert_eq(s_in[4], 3);

  static const uint8_t usb20_ext[7] = {7, 0x10, 0x02, 0, 0, 0, 0};
  pbl_test_assert_mem_eq(&s_in[5], usb20_ext, sizeof(usb20_ext));

  pbl_test_assert_eq(s_in[12], 28);
  pbl_test_assert_eq(s_in[13], 0x10);
  pbl_test_assert_eq(s_in[14], 0x05);
  pbl_test_assert_eq(s_in[15], 0);
  pbl_test_assert_mem_eq(&s_in[16], s_ms_os_20_uuid, 16U);
  pbl_test_assert_eq(prv_le16(32U), 0x0000);
  pbl_test_assert_eq(prv_le16(34U), 0x0603);
  pbl_test_assert_eq(prv_le16(36U), set_len);
  pbl_test_assert_eq(s_in[38], 0x01);
  pbl_test_assert_eq(s_in[39], 0);

  pbl_test_assert_eq(s_in[40], 24);
  pbl_test_assert_eq(s_in[41], 0x10);
  pbl_test_assert_eq(s_in[42], 0x05);
  pbl_test_assert_eq(s_in[43], 0);
  pbl_test_assert_mem_eq(&s_in[44], s_webusb_uuid, 16U);
  pbl_test_assert_eq(prv_le16(60U), 0x0100);
  pbl_test_assert_eq(s_in[62], 0x02);
  pbl_test_assert_eq(s_in[63], 1);
}

[[maybe_unused]] static void prv_assert_common(void) {
  static const uint8_t url[] = {18,  3,   1,   'e', 'x', 'a', 'm', 'p', 'l',
                                'e', '.', 'c', 'o', 'm', '/', 'u', 's', 'b'};

  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_DEVICE, 0U), 18);
  pbl_test_assert_eq(prv_le16(2U), 0x0210);

  pbl_test_assert_eq(prv_vendor(0x02, 1U, 2U), sizeof(url));
  pbl_test_assert_mem_eq(s_in, url, sizeof(url));
  pbl_test_assert_eq(prv_vendor(0x02, 2U, 2U), -1);
  pbl_test_assert_eq(prv_vendor(0x01, 0U, 8U), -1);
  pbl_test_assert_eq(prv_vendor(0x03, 0U, 7U), -1);
}
