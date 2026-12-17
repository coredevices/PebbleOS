# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(mfd.c)
pbl_library_sources_ifdef(CONFIG_MFD_MAX14690 max14690.c)
pbl_library_sources_ifdef(CONFIG_MFD_NPM1300 npm1300.c)
pbl_library_sources_ifdef(CONFIG_MFD_NRF_CRACEN nrf_cracen.c)
pbl_library_sources_ifdef(CONFIG_MFD_PAC55XX_AFE pac55xx_afe.c)
