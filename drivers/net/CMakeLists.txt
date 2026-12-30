# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_ETHERNET ethernet)
pbl_add_subdirectory_ifdef(CONFIG_MDIO mdio)
pbl_add_subdirectory_ifdef(CONFIG_NET_PHY phy)
pbl_add_subdirectory_ifdef(CONFIG_WIFI wifi)
