# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources_ifdef(CONFIG_NIMBLE_HCI_DRIVER hci_alloc.c hci_driver.c)
pbl_library_sources_ifdef(CONFIG_NIMBLE_HCI_FAKE hci_fake.c)
pbl_library_sources_ifdef(CONFIG_NIMBLE_HCI_NRF_SDC hci_alloc.c hci_nrf_sdc.c)
pbl_library_sources_ifdef(CONFIG_NIMBLE_ID_ADDR_POSIX id_addr_posix.c)
pbl_library_sources_ifdef(CONFIG_NIMBLE_ID_ADDR_QEMU id_addr_qemu.c)
pbl_host_sources_ifdef(CONFIG_NIMBLE_ID_ADDR_POSIX id_addr_posix_bottom.c)
