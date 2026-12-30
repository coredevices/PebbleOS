# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_BATTERY_SIMPLE battery)
pbl_add_subdirectory_ifdef(CONFIG_CHARGER charger)
