/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// A controller of 4 endpoints, each number in both directions: just enough for the functions
#define FAKE_NUM_EPS 4U
#define FAKE_CAPS    0U

#include "usbd_numbering.h"

PBL_TEST_SETUP(usbd_numbering_two_dir) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);
}

PBL_TEST(usbd_numbering_two_dir, endpoints) {
  pbl_test_assert_eq(pbl_usbd_ep(PBL_USBD_FUNCTION(a_vendor), 0x01), 0x01);
  pbl_test_assert_eq(pbl_usbd_ep(PBL_USBD_FUNCTION(a_vendor), 0x81), 0x81);
  pbl_test_assert_eq(pbl_usbd_ep(PBL_USBD_FUNCTION(b_serial), 0x81), 0x82);
  pbl_test_assert_eq(pbl_usbd_ep(PBL_USBD_FUNCTION(b_serial), 0x01), 0x02);
  pbl_test_assert_eq(pbl_usbd_ep(PBL_USBD_FUNCTION(b_serial), 0x82), 0x83);
}

PBL_TEST(usbd_numbering_two_dir, config_desc) {
  pbl_test_assert_eq(prv_config_desc(), CONFIG_LEN);
  pbl_test_assert_eq(CFG(OFF_VENDOR, s_vendor_desc, bulk_out.bEndpointAddress), 0x01);
  pbl_test_assert_eq(CFG(OFF_VENDOR, s_vendor_desc, bulk_in.bEndpointAddress), 0x81);
  pbl_test_assert_eq(CFG(OFF_SERIAL, s_serial_desc, notify.bEndpointAddress), 0x82);
  pbl_test_assert_eq(CFG(OFF_SERIAL, s_serial_desc, data_out.bEndpointAddress), 0x02);
  pbl_test_assert_eq(CFG(OFF_SERIAL, s_serial_desc, data_in.bEndpointAddress), 0x83);
  pbl_test_assert_eq(s_in[OFF_DFU + offsetof(struct pbl_usb_desc_iface, bInterfaceNumber)], 3);
}
