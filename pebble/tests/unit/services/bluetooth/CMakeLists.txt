# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_bonding
  SOURCES
    pebble/apps/common/services/bluetooth/bonding.c
    subsys/bluetooth/prf_store/legacy.c
    tests/unit/support/fakes/fake_spi_flash.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    subsys/bluetooth/prf_store
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  PLATFORMS emery
)

# The same, over the other layout of the PRF store.
pebble_unit_test(test_bonding_records
  SOURCE test_bonding.c
  SOURCES
    pebble/apps/common/services/bluetooth/bonding.c
    subsys/bluetooth/prf_store/records.c
    tests/unit/support/fakes/fake_spi_flash.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    subsys/bluetooth/prf_store
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  PLATFORMS emery
)

pebble_unit_test(test_pairability
  SOURCES
    pebble/apps/common/services/bluetooth/pairability.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  PLATFORMS emery
)

pebble_unit_test(test_bt_settings
  MODULES settings
  SOURCES
    pebble/apps/common/services/blob_db/faithful.c
    pebble/apps/common/services/bluetooth/bt_settings.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES CONFIG_SERVICE_BLOB_DB
  PLATFORMS emery
)

pebble_unit_test(test_bt_local_id
  SOURCES
    pebble/apps/common/services/bluetooth/local_id.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/host/services/gap/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_BREDR=1
)

pebble_unit_test(test_bt_gateway
  SOURCES
    pebble/apps/common/services/bluetooth/gateway.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_PP_TRANSPORT_GATT=1
    CONFIG_BT_ANCS_CLIENT=1
    CONFIG_BT_AMS_CLIENT=1
)

pebble_unit_test(test_bt_advertising
  SOURCES
    pebble/apps/common/services/bluetooth/advertising.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  OVERRIDES version
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_SERVICE_BLUETOOTH_VENDOR_ID=0x0EEA
    CONFIG_SERVICE_BLUETOOTH_ADV_RECONNECT=1
)

# With hands-free calls, without the reconnection advertisement.
pebble_unit_test(test_bt_advertising_handsfree
  SOURCE test_bt_advertising.c
  SOURCES
    pebble/apps/common/services/bluetooth/advertising.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  OVERRIDES version
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_SERVICE_BLUETOOTH_VENDOR_ID=0x0EEA
    CONFIG_SERVICE_BLUETOOTH_HANDSFREE=1
)

pebble_unit_test(test_bt_ctl
  SOURCES
    pebble/apps/common/services/bluetooth/bluetooth_ctl.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_BT_SERVICE_BAS=1
    CONFIG_SERVICE_BLUETOOTH_HANDSFREE=1
    CONFIG_SETTINGS=1
)

pebble_unit_test(test_bt_link
  SOURCES
    pebble/apps/common/services/bluetooth/link.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_BT_RESPONSE_TIME_MIN_INTERVAL_MS=15
    CONFIG_BT_RESPONSE_TIME_MAX_INTERVAL_MIN_MS=45
    CONFIG_BT_RESPONSE_TIME_MAX_INTERVAL_MAX_MS=60
)

set(handsfree_test_args
  SOURCE test_bt_handsfree.c
  SOURCES
    pebble/apps/common/services/bluetooth/handsfree.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_BREDR=1
    CONFIG_SERVICE_BLUETOOTH_HANDSFREE=1
    CONFIG_BT_HANDSFREE_AEC=1
    CONFIG_BT_PHONEBOOK=1
    CONFIG_CHARGER_HIGH_LOAD=1
)

pebble_unit_test(test_bt_handsfree ${handsfree_test_args})
pebble_unit_test(test_bt_handsfree_on_demand ${handsfree_test_args}
  CONFIG_SERVICE_BLUETOOTH_HANDSFREE_ON_DEMAND=1
)
