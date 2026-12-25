# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_net_wifi
  SOURCES
    drivers/base/device.c
    drivers/net/wifi/regdom_db.c
    drivers/net/wifi/wifi.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_WIFI_LOG_LEVEL=0
    "CONFIG_WIFI_COUNTRY=\"00\""
)
