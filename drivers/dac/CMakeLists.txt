# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(dac.c)
pbl_library_sources_ifdef(CONFIG_DAC_STM32L5 stm32l5.c)
pbl_library_sources_ifdef(CONFIG_DAC_SHELL shell.c)
