# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(bt_hci.c)
pbl_library_sources_ifdef(CONFIG_BT_HCI_BLUENRG bluenrg.c)
pbl_library_sources_ifdef(CONFIG_BT_HCI_NRF_SDC nrf_sdc.c)
pbl_library_sources_ifdef(CONFIG_BT_HCI_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_BT_HCI_SF32LB_SCO sf32lb_sco.c)
pbl_library_sources_ifdef(CONFIG_BT_HCI_TI_CC256X ti_cc256x.c)
pbl_library_sources_ifdef(CONFIG_BT_HCI_UART uart.c)
