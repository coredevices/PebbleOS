# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_SOC_NRF52 nrf52)
pbl_add_subdirectory_ifdef(CONFIG_SOC_NRF54L nrf54l)
