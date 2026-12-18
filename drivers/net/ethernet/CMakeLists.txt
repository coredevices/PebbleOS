# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(ethernet.c)
pbl_library_sources_ifdef(CONFIG_ETH_DWMAC dwmac.c)
pbl_library_sources_ifdef(CONFIG_ETH_DWMAC3 dwmac3.c)
pbl_library_sources_ifdef(CONFIG_ETH_DWMAC4 dwmac4.c)
pbl_library_sources_ifdef(CONFIG_ETH_DWMAC_GD32 dwmac3_gd32.c)
pbl_library_sources_ifdef(CONFIG_ETH_DWMAC_STM32 dwmac_stm32.c)
pbl_library_sources_ifdef(CONFIG_ETH_TAP tap/eth_tap.c)
pbl_host_sources_ifdef(CONFIG_ETH_TAP tap/eth_tap_bottom.c)
