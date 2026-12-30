# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_include_directories(include)

pbl_add_subdirectory_ifdef(CONFIG_SOC_STM32F4 stm32f4)
pbl_add_subdirectory_ifdef(CONFIG_SOC_STM32G4 stm32g4)
pbl_add_subdirectory_ifdef(CONFIG_SOC_STM32H7 stm32h7)
pbl_add_subdirectory_ifdef(CONFIG_SOC_STM32L5 stm32l5)
