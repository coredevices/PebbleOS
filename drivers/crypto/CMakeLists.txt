# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(crypto.c)
pbl_library_sources_ifdef(CONFIG_CRYPTO_NRF_CRACEN nrf_cracen.c)
pbl_library_sources_ifdef(CONFIG_CRYPTO_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_CRYPTO_STM32L5 stm32l5.c)
