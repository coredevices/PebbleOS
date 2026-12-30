# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(dma.c)
pbl_library_sources_ifdef(CONFIG_DMA_RP2350 rp2350.c)
pbl_library_sources_ifdef(CONFIG_DMA_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_DMA_STM32 stm32.c)
pbl_library_sources_ifdef(CONFIG_DMA_STM32H7 stm32h7.c)
pbl_library_sources_ifdef(CONFIG_DMA_STM32_BDMA stm32_bdma.c)
