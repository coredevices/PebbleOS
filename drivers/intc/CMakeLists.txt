# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(intc.c)
pbl_library_sources_ifdef(CONFIG_INTC_STM32_EXTI stm32_exti.c)
pbl_library_sources_ifdef(CONFIG_INTC_SHELL shell.c)
