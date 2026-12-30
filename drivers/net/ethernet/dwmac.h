/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/net/ethernet.h>
#include <pbl/drivers/net/mdio.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/section.h>
#include <pbl/util/misc.h>

// A whole frame, in whole cache lines
#define DWMAC_BUF_SIZE 1536U

static_assert(DWMAC_BUF_SIZE % PBL_DCACHE_LINE_SIZE == 0U, "buffers share cache lines");

#define DWMAC_MII  0U
#define DWMAC_RMII 1U

struct pbl_eth_dwmac;

// Clock ranges of the MDC divider, the same in every version
#define DWMAC_MDC_CR_DIV42  0U
#define DWMAC_MDC_CR_DIV62  1U
#define DWMAC_MDC_CR_DIV16  2U
#define DWMAC_MDC_CR_DIV26  3U
#define DWMAC_MDC_CR_DIV102 4U
#define DWMAC_MDC_CR_DIV124 5U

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
  // Most beats in a DMA burst, times the multiplier of the core with pbl_mult.
  uint8_t pbl;
  // Whether the core multiplies pbl: by 8, or by 4 in the 3.x cores with a 4xPBL mode.
  bool pbl_mult;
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

extern const struct pbl_eth_ops pbl_eth_dwmac3__ops;
// For the cores without checksum insertion.
extern const struct pbl_eth_ops pbl_eth_dwmac3_nocsum__ops;
extern const struct pbl_eth_ops pbl_eth_dwmac4__ops;
extern const struct pbl_mdio_ops pbl_mdio_dwmac3__ops;
extern const struct pbl_mdio_ops pbl_mdio_dwmac4__ops;

void pbl_eth_dwmac3__irq(const struct pbl_eth_dwmac *e);
void pbl_eth_dwmac4__irq(const struct pbl_eth_dwmac *e);

struct pbl_mdio_dwmac_state {
  // Clock range of the MDC divider.
  uint32_t cr;
};

struct pbl_mdio_dwmac {
  // MDIO bus.
  struct pbl_mdio mdio;
  // Driver state.
  struct pbl_mdio_dwmac_state *state;
  // Register base of the MAC.
  uintptr_t base;
  // Bus clock of the MAC, whose rate sets the MDC divider.
  struct pbl_clk clk;
  // Transmit clock of the MAC.
  struct pbl_clk clk_tx;
  // Receive clock of the MAC.
  struct pbl_clk clk_rx;
  // Pin states of the MAC, MDIO pins among them.
  struct pbl_pinctrl pinctrl;
};

static inline const struct pbl_mdio_dwmac *pbl_mdio_dwmac__from_mdio(const struct pbl_mdio *mdio) {
  return PBL_CONTAINER_OF(mdio, const struct pbl_mdio_dwmac, mdio);
}

// Waits for the bits of a register to clear.
int pbl_eth_dwmac__wait_clear(uintptr_t reg, uint32_t mask, uint32_t timeout_us);

// Enables the bus, transmit and receive clocks.
int pbl_eth_dwmac__enable_clocks(const struct pbl_eth_dwmac *e);

// Bin of an address in the 64-bin hash filter.
uint32_t pbl_eth_dwmac__hash_bin(const uint8_t addr[PBL_ETH_ADDR_LEN]);

// Sets the clock range from the bus clock and selects the pins.
int pbl_mdio_dwmac__init(const struct pbl_mdio *mdio);

// _core is the version of the MAC, dwmac3 or dwmac4, and _ops its operations. The clocks come
// last, as the .clk_mac, .clk_tx and .clk_rx initializers: theirs hold commas
#define PBL_ETH_DWMAC_DEFINE(sym, _name, _core, _ops, _base, _irq, _interface, _pbl, _no_pbl_x8, \
                             _phy, _pinctrl, _glue, _glue_data, ...)                             \
  static_assert(                                                                                 \
      (_pbl) == 1 || (_pbl) == 2 || (_pbl) == 4 || (_pbl) == 8 || (_pbl) == 16 || (_pbl) == 32,  \
      "snps,pbl is 1, 2, 4, 8, 16 or 32");                                                       \
  PBL_ETH_STATE_DEFINE(sym);                                                                     \
  static struct pbl_eth_dwmac_state sym##_dwmac_state;                                           \
  static struct pbl_eth_dwmac_desc sym##_tx_desc[CONFIG_ETH_DWMAC_TX_BUFS] PBL_NOCACHE           \
      PBL_ALIGNED(16);                                                                           \
  static struct pbl_eth_dwmac_desc sym##_rx_desc[CONFIG_ETH_DWMAC_RX_BUFS] PBL_NOCACHE           \
      PBL_ALIGNED(16);                                                                           \
  static uint8_t sym##_tx_buf[CONFIG_ETH_DWMAC_TX_BUFS][DWMAC_BUF_SIZE] PBL_ALIGNED(             \
      PBL_DCACHE_LINE_SIZE);                                                                     \
  static uint8_t sym##_rx_buf[CONFIG_ETH_DWMAC_RX_BUFS][DWMAC_BUF_SIZE] PBL_ALIGNED(             \
      PBL_DCACHE_LINE_SIZE);                                                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_eth_dwmac, struct pbl_eth, eth) = {                        \
    .eth = PBL_ETH_INIT(sym, _name, nullptr, _ops, _phy, nullptr),                               \
    .state = &sym##_dwmac_state,                                                                 \
    .base = (_base),                                                                             \
    .irq = (_irq),                                                                               \
    .interface = (_interface),                                                                   \
    .pbl = (_pbl),                                                                               \
    .pbl_mult = !(_no_pbl_x8),                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                \
    .glue = (_glue),                                                                             \
    .glue_data = (_glue_data),                                                                   \
    .tx_desc = sym##_tx_desc,                                                                    \
    .rx_desc = sym##_rx_desc,                                                                    \
    .tx_buf = sym##_tx_buf,                                                                      \
    .rx_buf = sym##_rx_buf,                                                                      \
    __VA_ARGS__,                                                                                 \
  };                                                                                             \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_ETH_DWMAC_IRQ_PRIO, pbl_eth_##_core##__irq, &sym##_inst, 0)

#define PBL_MDIO_DWMAC_DEFINE(sym, _name, _core, _base, _clk, _clk_tx, _clk_rx, _pinctrl) \
  PBL_MDIO_STATE_DEFINE(sym);                                                             \
  static struct pbl_mdio_dwmac_state sym##_dwmac_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mdio_dwmac, struct pbl_mdio, mdio) = {              \
    .mdio = PBL_MDIO_INIT(sym, _name, nullptr, &pbl_mdio_##_core##__ops),                 \
    .state = &sym##_dwmac_state,                                                          \
    .base = (_base),                                                                      \
    .clk = _clk,                                                                          \
    .clk_tx = _clk_tx,                                                                    \
    .clk_rx = _clk_rx,                                                                    \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                         \
  }
