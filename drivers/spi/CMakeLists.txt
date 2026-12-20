# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(spi.c)
pbl_library_sources_ifdef(CONFIG_SPI_NRF5 nrf5.c)
pbl_library_sources_ifdef(CONFIG_SPI_NRF54L nrf54l.c)
pbl_library_sources_ifdef(CONFIG_SPI_DA1453X da1453x.c)
pbl_library_sources_ifdef(CONFIG_SPI_PAC55XX pac55xx.c)
pbl_library_sources_ifdef(CONFIG_SPI_PL022 pl022.c)
pbl_library_sources_ifdef(CONFIG_SPI_SF32LB57 sf32lb57.c)
pbl_library_sources_ifdef(CONFIG_SPI_STM32F4 stm32f4.c)
pbl_library_sources_ifdef(CONFIG_SPI_SHELL shell.c)
