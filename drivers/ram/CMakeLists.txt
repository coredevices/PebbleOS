# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(ram.c)
pbl_library_sources_ifdef(CONFIG_RAM_HYPERRAM hyperram.c)
pbl_library_sources_ifdef(CONFIG_RAM_QEMU qemu.c)
pbl_library_sources_ifdef(CONFIG_RAM_STM32_FMC stm32_fmc.c)
pbl_library_sources_ifdef(CONFIG_RAM_XCCELA_PSRAM xccela_psram.c)
pbl_library_sources_ifdef(CONFIG_RAM_SHELL shell.c)
