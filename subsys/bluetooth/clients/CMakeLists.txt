# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(gap.c gatt.c op_queue.c service_changed.c)
pbl_iterable_section(bt_gattc_ntf)

pbl_add_subdirectory_ifdef(CONFIG_BT_AMS_CLIENT ams)
pbl_add_subdirectory_ifdef(CONFIG_BT_ANCS_CLIENT ancs)
