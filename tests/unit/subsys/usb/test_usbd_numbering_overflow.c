/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// The controller of the two-direction test, with numbers that each serve one direction: the
// functions need 5, it has 3
#define FAKE_NUM_EPS 4U
#define FAKE_CAPS    PBL_UDC_CAP_EP_ONE_DIR

#include "usbd_numbering.h"

PBL_TEST(usbd_numbering_overflow, enable) {
  pbl_test_assert_eq(pbl_usbd_enable(), -ENOSPC);
  pbl_test_assert(!s_connected);
  pbl_test_assert(s_cb == nullptr);

  pbl_test_assert_eq(pbl_usbd_enable(), -ENOSPC);
  pbl_test_assert_eq(pbl_usbd_ep(PBL_USBD_FUNCTION(a_vendor), 0x01), 0xff);
}
