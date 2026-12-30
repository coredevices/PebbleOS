/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/bt_hci/driver.h>
#include <pbl/drivers/mbox.h>
#include <pbl/drivers/remoteproc.h>

/**
 * @defgroup drivers_bt_hci_sf32lb SiFli SF32LB LCPU
 * @ingroup drivers_bt_hci
 * @brief The controller the SF32LB ROM runs on the LCPU, reached over shared memory.
 *
 * H4 packets go through a byte ring each way, rung for with mailbox doorbells. On the SF32LB52
 * the controller keeps the audio of a synchronous connection off HCI, in a pair of rings of its
 * own, which the driver turns into H4 synchronous data and back. The identity address in the
 * eFUSE, where there is one, is given to the controller as it boots.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_BT_HCI_SF32LB_PKT_MAX (1U + 3U + 255U)

struct pbl_bt_hci_sf32lb;

struct pbl_bt_hci_sf32lb_sco {
  uint16_t handle;
  uint16_t frame_len;
  uint8_t air_mode;
  bool active;
  unsigned int bad_frames;
  unsigned int tx_dropped;
};

struct pbl_bt_hci_sf32lb_state {
  const struct pbl_bt_hci_sf32lb *sf;
  struct pbl_mbox_client cl;
  struct pbl_mbox_client audio_cl;
  struct pbl_bt_hci_sf32lb_sco sco;
  uint8_t pkt[PBL_BT_HCI_SF32LB_PKT_MAX];
  uint16_t pkt_len;
  uint16_t pkt_need;
  uint16_t pkt_out;
  uint16_t pass;
  bool pkt_done;
  volatile uint32_t rx_pending;
  bool busy;
  uint8_t tx_type;
  uint16_t tx_left;
  uint8_t sco_tx[3U + 255U];
  uint16_t sco_tx_len;
  bool idle;
};
/** @endcond */

/** @brief SF32LB LCPU controller. */
struct pbl_bt_hci_sf32lb {
  /** Controller. */
  struct pbl_bt_hci hci;
  /** Driver runtime state. */
  struct pbl_bt_hci_sf32lb_state *state;
  /** LCPU. */
  const struct pbl_rproc *lcpu;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_bt_hci_ops pbl_bt_hci_sf32lb_ops;
int pbl_bt_hci_sf32lb_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an SF32LB LCPU controller.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _lcpu LCPU, run by the SF32LB remote processor driver.
 */
#define PBL_BT_HCI_SF32LB_DEFINE(sym, _name, _lcpu)                              \
  PBL_BT_HCI_STATE_DEFINE(sym);                                                  \
  static struct pbl_bt_hci_sf32lb_state sym##_sf32lb_state;                      \
  PBL_DEVICE_INSTANCE(sym, struct pbl_bt_hci_sf32lb, struct pbl_bt_hci, hci) = { \
    .hci = PBL_BT_HCI_INIT(sym, _name, pbl_bt_hci_sf32lb_init, &(_lcpu)->dev,    \
                           &pbl_bt_hci_sf32lb_ops),                              \
    .state = &sym##_sf32lb_state,                                                \
    .lcpu = (_lcpu),                                                             \
  }

/** @} */
