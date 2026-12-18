# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()

pbl_include_directories(include)

pbl_add_subdirectory_ifdef(CONFIG_SOC_GD32E50X gd32e50x)
