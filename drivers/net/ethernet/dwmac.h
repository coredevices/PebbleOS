/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/net/ethernet.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/section.h>

// A whole frame, in whole cache lines
#define DWMAC_BUF_SIZE 1536U

#define DWMAC_MII  0U
#define DWMAC_RMII 1U

struct pbl_eth_dwmac;

// What a SoC adds around the MAC, each optional.
struct pbl_eth_dwmac_glue_ops {
  // Before the MAC reset, which latches the interface to the PHY.
  int (*init)(const struct pbl_eth_dwmac *e);
  // Once the MAC starts.
  void (*start)(const struct pbl_eth_dwmac *e);
  // Once the MAC stops.
  void (*stop)(const struct pbl_eth_dwmac *e);
};

struct pbl_eth_dwmac_desc {
  volatile uint32_t des[4];
};

struct pbl_eth_dwmac_state {
  uint32_t rx_next;
  uint32_t tx_head;
  uint32_t tx_tail;
  uint32_t tx_count;
  uint32_t rx_dropped;
  uint32_t tx_errors;
  uint32_t bus_errors;
};

struct pbl_eth_dwmac {
  // Ethernet controller.
  struct pbl_eth eth;
  // Driver state.
  struct pbl_eth_dwmac_state *state;
  // Register base.
  uintptr_t base;
  // Interrupt.
  pbl_irq_t irq;
  // Bus clock.
  struct pbl_clk clk_mac;
  // Transmit clock.
  struct pbl_clk clk_tx;
  // Receive clock.
  struct pbl_clk clk_rx;
  // Interface to the PHY, DWMAC_MII or DWMAC_RMII.
  uint8_t interface;
  // Most beats in a DMA burst, times 8 with pbl_x8.
  uint8_t pbl;
  // Whether bursts are 8 times pbl.
  bool pbl_x8;
  // Pin states.
  struct pbl_pinctrl pinctrl;
  // SoC glue.
  const struct pbl_eth_dwmac_glue_ops *glue;
  // Data of the SoC glue.
  const void *glue_data;
  // Transmit descriptors.
  struct pbl_eth_dwmac_desc *tx_desc;
  // Receive descriptors.
  struct pbl_eth_dwmac_desc *rx_desc;
  // Transmit buffers.
  uint8_t (*tx_buf)[DWMAC_BUF_SIZE];
  // Receive buffers.
  uint8_t (*rx_buf)[DWMAC_BUF_SIZE];
};

extern const struct pbl_eth_ops pbl_eth_dwmac__ops;

void pbl_eth_dwmac__irq(const struct pbl_eth_dwmac *e);

// The clocks come last, as the .clk_mac, .clk_tx and .clk_rx initializers: theirs hold commas
#define PBL_ETH_DWMAC_DEFINE(sym, _name, _base, _irq, _interface, _pbl, _no_pbl_x8, _phy,       \
                             _pinctrl, _glue, _glue_data, ...)                                  \
  static_assert(                                                                                \
      (_pbl) == 1 || (_pbl) == 2 || (_pbl) == 4 || (_pbl) == 8 || (_pbl) == 16 || (_pbl) == 32, \
      "snps,pbl is 1, 2, 4, 8, 16 or 32");                                                      \
  PBL_ETH_STATE_DEFINE(sym);                                                                    \
  static struct pbl_eth_dwmac_state sym##_dwmac_state;                                          \
  static struct pbl_eth_dwmac_desc sym##_tx_desc[CONFIG_ETH_DWMAC_TX_BUFS] PBL_NOCACHE          \
      PBL_ALIGNED(16);                                                                          \
  static struct pbl_eth_dwmac_desc sym##_rx_desc[CONFIG_ETH_DWMAC_RX_BUFS] PBL_NOCACHE          \
      PBL_ALIGNED(16);                                                                          \
  static uint8_t sym##_tx_buf[CONFIG_ETH_DWMAC_TX_BUFS][DWMAC_BUF_SIZE] PBL_ALIGNED(            \
      PBL_DCACHE_LINE_SIZE);                                                                    \
  static uint8_t sym##_rx_buf[CONFIG_ETH_DWMAC_RX_BUFS][DWMAC_BUF_SIZE] PBL_ALIGNED(            \
      PBL_DCACHE_LINE_SIZE);                                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_eth_dwmac, struct pbl_eth, eth){                          \
    .eth = PBL_ETH_INIT(sym, _name, nullptr, &pbl_eth_dwmac__ops, _phy, nullptr),               \
    .state = &sym##_dwmac_state,                                                                \
    .base = (_base),                                                                            \
    .irq = (_irq),                                                                              \
    .interface = (_interface),                                                                  \
    .pbl = (_pbl),                                                                              \
    .pbl_x8 = !(_no_pbl_x8),                                                                    \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                               \
    .glue = (_glue),                                                                            \
    .glue_data = (_glue_data),                                                                  \
    .tx_desc = sym##_tx_desc,                                                                   \
    .rx_desc = sym##_rx_desc,                                                                   \
    .tx_buf = sym##_tx_buf,                                                                     \
    .rx_buf = sym##_rx_buf,                                                                     \
    __VA_ARGS__,                                                                                \
  };                                                                                            \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_ETH_DWMAC_IRQ_PRIO, pbl_eth_dwmac__irq, &sym##_inst, 0)
