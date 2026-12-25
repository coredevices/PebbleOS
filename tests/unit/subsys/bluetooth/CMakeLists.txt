# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_gattc_service
  SOURCES
    subsys/bluetooth/clients/gatt.c
    subsys/bluetooth/clients/op_queue.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES CONFIG_NIMBLE_LOG_LEVEL=0
)

pbl_unit_test(test_ancs_client
  SOURCES
    subsys/bluetooth/clients/ancs/ancs.c
    tests/unit/support/fakes/fake_gattc_service.c
  INCLUDES third_party/nimble/mynewt-nimble/nimble/host/include
)

pbl_unit_test(test_ams_client
  SOURCES
    subsys/bluetooth/clients/ams/ams.c
    tests/unit/support/fakes/fake_gattc_service.c
  INCLUDES third_party/nimble/mynewt-nimble/nimble/host/include
)

pbl_unit_test(test_link
  SOURCES
    subsys/bluetooth/link/link.c
    subsys/bluetooth/link/reconnect.c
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
    CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS=2
    CONFIG_BT_LINK_DISCOVERABLE_TIMEOUT_S=120
)

pbl_unit_test(test_handsfree
  SOURCES
    subsys/bluetooth/handsfree/handsfree.c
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
    CONFIG_NIMBLE_BLE_BREDR_SCO=1
    CONFIG_NIMBLE_BLE_BREDR_HFP_HF=1
    CONFIG_NIMBLE_BLE_BREDR_HFP_HF_MAX_CONNECTIONS=2
    CONFIG_BT_HANDSFREE_AEC=1
    CONFIG_BT_PHONEBOOK=1
)

pbl_unit_test(test_link_peer
  SOURCES
    subsys/bluetooth/link/peer.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    "CONFIG_BT_LINK_FILE=\"/bt_link\""
)

pbl_unit_test(test_link_reconnect
  SOURCES
    subsys/bluetooth/link/reconnect.c
)

pbl_unit_test(test_phonebook
  SOURCES
    subsys/bluetooth/phonebook/phonebook.c
    subsys/bluetooth/phonebook/store.c
    lib/vcard/vcard.c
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
    CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS=2
    "CONFIG_BT_PHONEBOOK_FILE=\"/contacts\""
    CONFIG_BT_PHONEBOOK_FILE_SIZE=32768
)

pbl_unit_test(test_responsiveness
  SOURCES
    subsys/bluetooth/responsiveness.c
    tests/unit/support/fakes/fake_rtc.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_BT_RESPONSE_TIME_MAX_INTERVAL_MIN_MS=45
    CONFIG_BT_RESPONSE_TIME_MAX_INTERVAL_MAX_MS=60
    CONFIG_BT_RESPONSE_TIME_MAX_LATENCY=4
    CONFIG_BT_RESPONSE_TIME_MIN_INTERVAL_MS=15
    CONFIG_BT_RESPONSE_TIME_SUPERVISION_TIMEOUT_MS=6000
)

pbl_unit_test(test_nimble_port
  SOURCES
    third_party/nimble/port/npl_os_pbl.c
    tests/unit/support/fakes/fake_rtc.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES CONFIG_NIMBLE_LOG_LEVEL=0
)

pbl_unit_test(test_hci_alloc
  SOURCES
    third_party/nimble/transport/hci_alloc.c
    third_party/nimble/mynewt-nimble/nimble/transport/common/hci_h4/src/hci_h4.c
    third_party/nimble/mynewt-nimble/nimble/transport/src/transport.c
    third_party/nimble/mynewt-nimble/porting/nimble/src/endian.c
    third_party/nimble/mynewt-nimble/porting/nimble/src/os_mbuf.c
    third_party/nimble/mynewt-nimble/porting/nimble/src/os_mempool.c
    tests/unit/support/fakes/fake_rtc.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/transport
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/nimble/transport/common/hci_h4/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_HOST=1
    CONFIG_NIMBLE_BLE_TRANSPORT_LL_CUSTOM=1
    CONFIG_NIMBLE_BLE_TRANSPORT_ACL_FROM_HS_COUNT=4
    CONFIG_NIMBLE_BLE_TRANSPORT_ACL_FROM_LL_COUNT=4
    CONFIG_NIMBLE_BLE_TRANSPORT_ISO_FROM_HS_COUNT=1
    CONFIG_NIMBLE_BLE_TRANSPORT_ISO_FROM_LL_COUNT=1
)

pbl_unit_test(test_handsfree_msbc
  SOURCES
    subsys/bluetooth/handsfree/msbc.c
)

pbl_unit_test(test_handsfree_audio
  SOURCES
    subsys/bluetooth/handsfree/audio.c
    subsys/bluetooth/handsfree/msbc.c
    lib/aec/aec.c
    lib/plc/plc.c
    third_party/sbc/libsbc/src/bits.c
    third_party/sbc/libsbc/src/sbc.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/sbc/libsbc/include
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_BT_HANDSFREE_LOG_LEVEL=0
    CONFIG_BT_HANDSFREE_AEC=1
    CONFIG_BT_HANDSFREE_PLC=1
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_BREDR=1
    CONFIG_NIMBLE_BLE_BREDR_SCO=1
    CONFIG_NIMBLE_BLE_BREDR_HFP_HF=1
    # The codec puts alignas where C23 does not take it: the host needs no alignment
    "alignas(x)="
  # libsbc's fixed-point code left-shifts negative values
  COMPILE_OPTIONS -fno-sanitize=shift-base
)

pbl_unit_test(test_prf_backend
  SOURCES
    third_party/nimble/store/prf_backend.c
    third_party/nimble/store/prf_sync.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/host/store/config/src
    third_party/nimble/store
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_STORE_CONFIG_PERSIST=1
)

pbl_unit_test(test_prf_store
  SOURCES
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
)

pbl_unit_test(test_prf_store_records
  SOURCES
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
)

pbl_unit_test(test_bt_store
  SOURCES
    subsys/bluetooth/store.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/host/store/config/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_STORE_CONFIG=1
)

pbl_unit_test(test_bt_adv
  SOURCES
    subsys/bluetooth/adv/adv.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES CONFIG_NIMBLE_LOG_LEVEL=0
)

pbl_unit_test(test_bt_gap
  SOURCES
    subsys/bluetooth/gap.c
    subsys/bluetooth/pairability.c
    subsys/bluetooth/pairing_confirm.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_SM_SC=1
    CONFIG_NIMBLE_BLE_SM_SC_ONLY=1
    CONFIG_NIMBLE_BLE_SM_IO_CAP_DISPLAY_YESNO=1
)

# Without Secure Connections only, a repeat pairing is ignored
pbl_unit_test(test_bt_gap_ignore_repeat
  SOURCE test_bt_gap.c
  SOURCES
    subsys/bluetooth/gap.c
    subsys/bluetooth/pairability.c
    subsys/bluetooth/pairing_confirm.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_BLE_SM_SC=1
    CONFIG_NIMBLE_BLE_SM_IO_CAP_DISPLAY_YESNO=1
)

pbl_unit_test(test_bt_gatts
  SOURCES
    subsys/bluetooth/services/gatts.c
    subsys/bluetooth/services/bas/bas.c
    subsys/bluetooth/services/dis/dis.c
    subsys/bluetooth/services/pps/pps.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/host/services/bas/include
    third_party/nimble/mynewt-nimble/nimble/host/services/dis/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES CONFIG_NIMBLE_LOG_LEVEL=0
)

pbl_unit_test(test_bt_clients
  SOURCES
    subsys/bluetooth/clients/gap.c
    subsys/bluetooth/clients/service_changed.c
    tests/unit/support/fakes/fake_gattc_service.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/host/services/gatt/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES CONFIG_NIMBLE_LOG_LEVEL=0
)

pbl_unit_test(test_bt_init
  SOURCES
    subsys/bluetooth/init.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/host/services/gap/include
    third_party/nimble/mynewt-nimble/nimble/host/services/gatt/include
    third_party/nimble/mynewt-nimble/nimble/host/util/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_NIMBLE_ID_ADDR=1
    CONFIG_BT_ADV=1
    CONFIG_BT_HOST_RESET_PANIC=1
)
