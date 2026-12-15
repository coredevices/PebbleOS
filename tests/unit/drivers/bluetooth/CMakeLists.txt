# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_bt_hci_sf32lb
  SOURCES
    drivers/base/device.c
    drivers/bluetooth/bt_hci.c
    drivers/bluetooth/sf32lb.c
    drivers/bluetooth/sf32lb_sco.c
    drivers/remoteproc/remoteproc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_BT_HCI_LOG_LEVEL=0
    CONFIG_BT_HCI_SF32LB_SCO=1
    CONFIG_CPU_IDLE=1
    CONFIG_SOC_SF32LB52=1
)
