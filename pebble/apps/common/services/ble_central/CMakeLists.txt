# SPDX-FileCopyrightText: 2026 Scott Harrison
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(ble_central_syscalls.c)
pbl_library_sources_ifdef(CONFIG_SERVICE_BLE_CENTRAL ble_central.c)
