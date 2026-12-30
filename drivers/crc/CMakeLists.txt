# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(crc.c)
pbl_library_sources_ifdef(CONFIG_CRC_PAC55XX pac55xx.c)
pbl_library_sources_ifdef(CONFIG_CRC_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_CRC_STM32 stm32.c)
pbl_library_sources_ifdef(CONFIG_CRC_SHELL shell.c)
