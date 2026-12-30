/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/bt_hci/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_bt_hci_bluenrg ST BlueNRG-MS
 * @ingroup drivers_bt_hci
 * @brief @ref drivers_bt_hci driver for the ST BlueNRG-MS network processor, on SPI.
 *
 * H4 packets go over SPI, each read or write starting with a five-byte header exchange in which
 * the controller tells whether it is ready and how much it can take or has to give. The
 * controller raises its interrupt line while it has data.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define BLUENRG_BUF_SIZE 260U

struct pbl_bt_hci_bluenrg;

struct pbl_bt_hci_bluenrg_state {
  const struct pbl_bt_hci_bluenrg *nrg;
  struct pbl_mutex lock;
  struct pbl_work rx_work;
  uint8_t rx_buf[BLUENRG_BUF_SIZE];
  uint8_t tx_buf[BLUENRG_BUF_SIZE];
  uint16_t rx_len;
  uint16_t rx_pos;
  uint16_t tx_len;
  bool open;
};
/** @endcond */

/** @brief ST BlueNRG-MS. */
struct pbl_bt_hci_bluenrg {
  /** Controller. */
  struct pbl_bt_hci hci;
  /** Driver runtime state. */
  struct pbl_bt_hci_bluenrg_state *state;
  /** SPI device. */
  struct pbl_spi_dev spi;
  /** Interrupt, high while the controller has data. */
  struct pbl_irq_spec irq;
  /** Interrupt line, as an input. */
  struct pbl_gpio irq_in;
  /** Reset line, active while the controller is held in reset. */
  struct pbl_gpio reset;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_bt_hci_ops pbl_bt_hci_bluenrg_ops;
int pbl_bt_hci_bluenrg_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an ST BlueNRG-MS.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _bus SPI bus.
 * @param _cs Chip select index.
 * @param _max_hz Highest SPI clock frequency, in Hz.
 * @param _irq Interrupt, from the interrupt line, rising.
 * @param _irq_in Interrupt line, from PBL_GPIO().
 * @param _reset Reset line, from PBL_GPIO().
 */
#define PBL_BT_HCI_BLUENRG_DEFINE(sym, _name, _bus, _cs, _max_hz, _irq, _irq_in, _reset) \
  PBL_BT_HCI_STATE_DEFINE(sym);                                                          \
  static struct pbl_bt_hci_bluenrg_state sym##_bluenrg_state;                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_bt_hci_bluenrg, struct pbl_bt_hci, hci) = {        \
    .hci = PBL_BT_HCI_INIT(sym, _name, pbl_bt_hci_bluenrg_init, &(_bus)->dev,            \
                           &pbl_bt_hci_bluenrg_ops),                                     \
    .state = &sym##_bluenrg_state,                                                       \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, 0U),                                          \
    .irq = _irq,                                                                         \
    .irq_in = _irq_in,                                                                   \
    .reset = _reset,                                                                     \
  }

/** @} */
