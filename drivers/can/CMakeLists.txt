# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(can.c)
pbl_library_sources_ifdef(CONFIG_CAN_CONSOLE console.c)
pbl_library_sources_ifdef(CONFIG_CAN_IPMS_CANFD ipms_canfd.c)
pbl_library_sources_ifdef(CONFIG_CAN_PAC55XX pac55xx.c)
pbl_library_sources_ifdef(CONFIG_CAN_STM32_BXCAN stm32_bxcan.c)
pbl_library_sources_ifdef(CONFIG_CAN_M_CAN m_can.c)
pbl_library_sources_ifdef(CONFIG_CAN_SOCKETCAN socketcan/socketcan.c)
pbl_host_sources_ifdef(CONFIG_CAN_SOCKETCAN socketcan/socketcan_bottom.c)
pbl_library_sources_ifdef(CONFIG_CAN_SHELL shell.c)
