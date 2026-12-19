# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(
  canopen.c
  emcy.c
  od.c
  pdo_map.c
  sdo.c
)
pbl_library_sources_ifdef(CONFIG_CANOPEN_CAN can.c pdo.c)
pbl_library_sources_ifdef(CONFIG_CANOPEN_ETHERCAT coe.c)
pbl_library_sources_ifdef(CONFIG_CANOPEN_CIA402 cia402.c)
pbl_library_sources_ifdef(CONFIG_CANOPEN_STORAGE storage.c)
