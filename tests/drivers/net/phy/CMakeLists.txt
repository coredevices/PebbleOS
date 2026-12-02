# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_net_phy
  SOURCES
    drivers/base/device.c
    drivers/net/phy/phy.c
    drivers/net/phy/generic.c
    drivers/net/mdio/mdio.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_NET_PHY_LOG_LEVEL=0
)
