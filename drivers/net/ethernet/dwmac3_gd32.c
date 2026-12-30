/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dwmac.h"

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>

// The pins select the interface to the PHY, next to their remaps
static const struct pbl_eth_dwmac_glue_ops s_glue_ops;

// No checksum insertion: this MAC gives an IPv4 header the checksum of the frame before
#define PBL_ETH_DWMAC_GD32_DEFINE(sym, _name, _base, _irq, _clk_mac, _clk_tx, _clk_rx, _interface, \
                                  _pbl, _no_pbl_x8, _phy, _pinctrl)                                \
  PBL_ETH_DWMAC_DEFINE(sym, _name, dwmac3, &pbl_eth_dwmac3_nocsum__ops, _base, _irq, _interface,   \
                       _pbl, _no_pbl_x8, _phy, _pinctrl, &s_glue_ops, nullptr,                     \
                       .clk_mac = _clk_mac, .clk_tx = _clk_tx, .clk_rx = _clk_rx)

#include PBL_DT_INSTANCES(gd_gd32e507_dwmac)
