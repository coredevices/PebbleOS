/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_udc.h"

// A single WinUSB interface: the device is not composite, and the set has no subsets
static const struct pbl_usb_desc_iface s_vendor_desc = {
  .bLength = sizeof(struct pbl_usb_desc_iface),
  .bDescriptorType = PBL_USB_DESC_INTERFACE,
  .bInterfaceNumber = 0U,
  .bInterfaceClass = 0xffU,
};

PBL_USBD_FUNCTION_DEFINE(vendor) = {
  .desc = &s_vendor_desc,
  .desc_len = sizeof(s_vendor_desc),
  .winusb_guid = GUID,
};

PBL_TEST_SETUP(usbd_bos_single) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);
}

PBL_TEST(usbd_bos_single, common) {
  prv_assert_common();
}

PBL_TEST(usbd_bos_single, bos) {
  prv_assert_bos(162U);
}

PBL_TEST(usbd_bos_single, descriptor_set) {
  static const uint8_t header[] = {10, 0, 0, 0, 0x00, 0x00, 0x03, 0x06, 162, 0};

  pbl_test_assert_eq(prv_vendor(0x01, 0U, 7U), 162);
  pbl_test_assert_mem_eq(s_in, header, sizeof(header));
  prv_assert_winusb(sizeof(header));
}
