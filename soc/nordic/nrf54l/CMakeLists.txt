# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_include_directories(.)
pbl_library_sources_ifdef(CONFIG_SOC_NRF54L_CPUAPP init.c power_off.c)
pbl_library_sources_ifndef(CONFIG_SOC_NRF54L_CPUAPP flpr.c)
