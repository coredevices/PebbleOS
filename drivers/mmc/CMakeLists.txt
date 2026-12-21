# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(mmc.c)
pbl_library_sources_ifdef(CONFIG_MMC_PL18X pl18x.c)
pbl_library_sources_ifdef(CONFIG_MMC_SDIO sdio.c)
pbl_library_sources_ifdef(CONFIG_MMC_SF32LB57 sf32lb57.c)
pbl_library_sources_ifdef(CONFIG_MMC_SPI spi.c)
