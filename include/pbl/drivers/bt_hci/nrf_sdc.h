/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/bt_hci/driver.h>

/**
 * @defgroup drivers_bt_hci_nrf_sdc Nordic SoftDevice Controller
 * @ingroup drivers_bt_hci
 * @brief The Nordic SoftDevice Controller, from the nonfree libraries, on the nRF54L radio.
 *
 * The controller runs in the image, on the multiprotocol service layer, and is called through its
 * C API: the driver turns H4 packets into its calls, and its events and data into H4 packets, on
 * a thread of its own. It is a low energy controller only.
 * @{
 */

/** @brief SoftDevice Controller. */
struct pbl_bt_hci_nrf_sdc {
  /** Controller. */
  struct pbl_bt_hci hci;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_bt_hci_ops pbl_bt_hci_nrf_sdc_ops;
/** @endcond */

/**
 * @brief Define the SoftDevice Controller. There is one, the library's.
 *
 * @param sym Symbol.
 * @param _name Name.
 */
#define PBL_BT_HCI_NRF_SDC_DEFINE(sym, _name)                                      \
  PBL_BT_HCI_STATE_DEFINE(sym);                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_bt_hci_nrf_sdc, struct pbl_bt_hci, hci) = {  \
    .hci = PBL_BT_HCI_INIT(sym, _name, nullptr, nullptr, &pbl_bt_hci_nrf_sdc_ops), \
  }

/** @} */
