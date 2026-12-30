# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(nvmem.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_AT24 at24.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_NRF_FICR nrf_ficr.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_STM32_ROMEM stm32_romem.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_RTC_BACKUP rtc_backup.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_RMEM rmem.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_PAC55XX_INFO pac55xx_info.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_POSIX posix.c)
pbl_library_sources_ifdef(CONFIG_NVMEM_SHELL shell.c)
