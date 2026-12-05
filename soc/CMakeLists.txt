# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_SOC_FAMILY_NATIVE native)
pbl_add_subdirectory_ifdef(CONFIG_SOC_FAMILY_NRF nrf)
pbl_add_subdirectory_ifdef(CONFIG_SOC_FAMILY_QEMU qemu)
pbl_add_subdirectory_ifdef(CONFIG_SOC_FAMILY_RPI rpi)
pbl_add_subdirectory_ifdef(CONFIG_SOC_FAMILY_SF32LB sf32lb)
pbl_add_subdirectory_ifdef(CONFIG_SOC_FAMILY_STM32 st)
