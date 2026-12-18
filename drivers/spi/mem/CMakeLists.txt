# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(spi_mem.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_GD32_SQPI gd32_sqpi.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_NRF5_QSPI nrf5_qspi.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_RP2350_QMI rp2350_qmi.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_SF32LB_MPI sf32lb_mpi.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_SPI spi.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_STM32_OSPI stm32_ospi.c)
pbl_library_sources_ifdef(CONFIG_SPI_MEM_STM32_QSPI stm32_qspi.c)
