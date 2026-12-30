# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(reset_cause.c)
pbl_library_sources_ifdef(CONFIG_RESET_CAUSE_NRF52_POWER nrf52_power.c)
pbl_library_sources_ifdef(CONFIG_RESET_CAUSE_SF32LB_PMUC sf32lb_pmuc.c)
pbl_library_sources_ifdef(CONFIG_RESET_CAUSE_STM32F4_RCC stm32f4_rcc.c)
pbl_library_sources_ifdef(CONFIG_RESET_CAUSE_STM32H7_RCC stm32h7_rcc.c)
pbl_library_sources_ifdef(CONFIG_RESET_CAUSE_QEMU qemu.c)
