# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_BT_ADV adv)
pbl_add_subdirectory_ifdef(CONFIG_BT_CENTRAL central)
pbl_add_subdirectory_ifdef(CONFIG_BT_GATT_CLIENT clients)
pbl_add_subdirectory_ifdef(CONFIG_BT_GATT_SERVER services)
pbl_add_subdirectory_ifdef(CONFIG_BT_HANDSFREE handsfree)
pbl_add_subdirectory_ifdef(CONFIG_BT_LINK link)
pbl_add_subdirectory_ifdef(CONFIG_BT_PHONEBOOK phonebook)
pbl_add_subdirectory_ifdef(CONFIG_BT_SHELL shell)
pbl_add_subdirectory_ifdef(CONFIG_BT_PRF_STORE prf_store)

if(CONFIG_BT)
  file(GLOB sources CONFIGURE_DEPENDS *.c)
  pbl_library()
  pbl_library_sources(${sources})
  pbl_iterable_section(bt_bond)
  pbl_iterable_section(bt_pairing)
endif()
