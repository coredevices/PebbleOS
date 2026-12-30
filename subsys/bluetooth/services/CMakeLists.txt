# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(gatts.c)
pbl_iterable_section(bt_gatts)

pbl_add_subdirectory_ifdef(CONFIG_BT_SERVICE_BAS bas)
pbl_add_subdirectory_ifdef(CONFIG_BT_SERVICE_DIS dis)
pbl_add_subdirectory_ifdef(CONFIG_BT_SERVICE_PPS pps)
