# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The timezone database the tests check against, as a C array. The
# firmware bakes the same bytes into a resource.
set(timezone_fixture ${CMAKE_CURRENT_BINARY_DIR}/timezone_fixture.auto.h)
set(timezones_olson ${PBL_BASE}/pebble/apps/normal/resources/base/tzdata/timezones_olson.txt)
add_custom_command(
  OUTPUT ${timezone_fixture}
  COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/resources.py tzdata-header
          --input ${timezones_olson} --output ${timezone_fixture}
  DEPENDS ${timezones_olson} ${PBL_BASE}/pebble/tools/cmake/resources.py
  COMMENT "Generating timezone test fixture"
  VERBATIM
)
add_custom_target(pbl_timezone_fixture DEPENDS ${timezone_fixture})

pebble_unit_test(test_analytics_data_logging
  SOURCES
    pebble/apps/common/services/data_logging/analytics.c
)

pebble_unit_test(test_language_pack_protocol
  SOURCES pebble/apps/common/services/language_pack/protocol.c
)

pebble_unit_test(test_put_bytes
  SOURCES
    pebble/apps/common/services/put_bytes/put_bytes.c
    pebble/apps/common/services/put_bytes/put_bytes_storage.c
    tests/unit/support/fakes/fake_session.c
    pebble/tests/unit/support/fakes/fake_put_bytes_storage_mem.c
    pebble/tests/unit/support/fakes/fake_resource_storage.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_spi_flash.c
  PLATFORMS emery gabbro flint
)

pebble_unit_test(test_get_bytes
  SOURCES
    pebble/apps/common/services/get_bytes/get_bytes.c
    tests/unit/support/fakes/fake_session.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_SOC_POSIX
)

pebble_unit_test(test_language_pack
  MODULES resources
  SOURCES
    subsys/i18n/i18n.c
    pebble/tests/unit/support/fakes/fake_wire.c
    pebble/apps/common/services/language_pack/language_pack.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_language_pack_storage
  SOURCES
    pebble/apps/common/services/put_bytes/put_bytes_storage_file.c
    subsys/i18n/i18n.c
    pebble/tests/unit/support/fakes/fake_wire.c
    pebble/apps/common/services/language_pack/language_pack.c
    pebble/apps/common/resource/resource.c
    pebble/apps/common/resource/resource_storage.c
    pebble/apps/common/resource/resource_storage_builtin.c
    pebble/apps/common/resource/resource_storage_file.c
    pebble/apps/common/resource/resource_storage_flash.c
    subsys/fs/pfs/flash_translation.c
    subsys/fs/pfs/pfs.c
    subsys/fs/fs.c
    subsys/fs/pfs/pfs_fs.c
    tests/unit/support/fakes/fake_pfs.c
    pebble/apps/common/services/process_management/app_file.c
    drivers/flash/crc.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_spi_flash.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
    pebble/tests/unit/support/fixtures/resources/pfs_resource_table.c
)

pebble_unit_test(test_tick_timer
  SOURCES
    pebble/apps/common/services/tick_timer/service.c
  FUZZ
)

pebble_unit_test(test_cron
  MODULES time
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    subsys/cron/cron.c
)

pebble_unit_test(test_contacts
  MODULES settings timeline_item time rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/contacts/attributes_address.c
    pebble/apps/common/services/contacts/contacts.c
    pebble/apps/common/services/blob_db/contacts_db.c
)

pebble_unit_test(test_evented_timer
  SOURCES
    pebble/apps/common/services/evented_timer/service.c
  FUZZ
)

pebble_unit_test(test_music_endpoint
  SOURCES
    tests/unit/support/fakes/fake_session.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/music/endpoint.c
    pebble/apps/common/services/music/service.c
  DEFINES CONFIG_MUSIC_ALBUM_ART_RECENTS=2
)

pebble_unit_test(test_ping
  SOURCES
    pebble/apps/common/services/ping/service.c
)

pebble_unit_test(test_plugin_service
  SOURCES
    pebble/apps/common/services/plugin_service/service.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
  FUZZ
)

pebble_unit_test(test_remote_input
  SOURCES
    pebble/apps/common/services/remote_input/service.c
    pebble/apps/common/core/input_buttons.c
    subsys/input/input.c
  DEFINES
    CONFIG_SERVICE_TOUCH
)

pebble_unit_test(test_imaging
  SOURCES
    tests/unit/support/fakes/fake_session.c
    pebble/apps/common/services/imaging/imaging.c
    kernel/scratch.c
  DEFINES CONFIG_SCRATCH_HEAP_SHARED
)

pebble_unit_test(test_notification_image
  SOURCES
    pebble/apps/common/services/notifications/notification_image.c
  DEFINES CONFIG_NOTIFICATION_IMAGE_RECENTS=2
)

pebble_unit_test(test_compass_cal
  SOURCES
    pebble/apps/common/services/ecompass/correction.c
)

pebble_unit_test(test_light
  SOURCES
    pebble/apps/common/services/light/service.c
    subsys/cron/cron.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  MODULES time
  DEFINES
    CONFIG_BACKLIGHT_HAS_COLOR
    CONFIG_ALS_SCREEN_COMPENSATION
    CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT=25
    CONFIG_SERVICE_LIGHT_DARK_THRESHOLD=0
    CONFIG_SERVICE_LIGHT_DARK_THRESHOLD_DELTA=0
  FUZZ
)

pebble_unit_test(test_als_screen_compensation
  SOURCES
    pebble/apps/common/services/light/als_screen_compensation_math.c
    pebble/apps/common/services/light/als_screen_compensation_region.c
  DEFINES CONFIG_ALS_SCREEN_COMPENSATION CONFIG_ALS_BITS=16
)

pebble_unit_test(test_phone_pp
  SOURCES
    tests/unit/support/fakes/fake_session.c
    pebble/apps/common/services/phone_call/util.c
    pebble/apps/common/services/phone_pp/service.c
)

pebble_unit_test(test_phone_call
  SOURCES
    pebble/apps/common/services/phone_call/service.c
)

pebble_unit_test(test_phone_call_handsfree
  SOURCES
    pebble/apps/common/services/phone_call/service.c
  DEFINES
    CONFIG_SERVICE_BLUETOOTH_HANDSFREE=1
)

pebble_unit_test(test_debounced_connection_service
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_session.c
    pebble/tests/unit/support/fakes/fake_app_session.c
    pebble/apps/common/services/debounced_connection_service/service.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
  FUZZ
)

pebble_unit_test(test_timeline_item
  MODULES timeline_item time rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_clock
  MODULES resources time
  SOURCES
    subsys/i18n/i18n.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/timezone_database/service.c
    pebble/apps/common/services/clock/service.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  DEFINES
    CONFIG_BACKLIGHT_HAS_COLOR
    CONFIG_SERVICE_SERVICES_NORMAL
  FUZZ
)

pebble_unit_test(test_timezone_database
  SOURCES
    tests/unit/support/fakes/fake_spi_flash.c
    pebble/apps/common/services/timezone_database/service.c
  INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
  DEPENDS pbl_timezone_fixture
)

pebble_unit_test(test_wakeup
  MODULES resources settings rand
  SOURCES
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/services/wakeup/service.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  FUZZ
)

pebble_unit_test(test_migrate_wakeup
  MODULES resources settings rand
  SOURCES
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/services/wakeup/service.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_registry_endpoint
  SOURCES
    pebble/apps/common/services/registry_endpoint/service.c
)

pebble_unit_test(test_audio_endpoint
  SOURCES
    pebble/apps/common/services/audio_endpoint/service.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_speaker_service
  SOURCES
    pebble/apps/common/services/speaker/speaker_service.c
    pebble/apps/common/services/speaker/note_sequence.c
    pebble/apps/common/services/speaker/pcm_stream.c
    pebble/apps/common/services/speaker/track_player.c
  DEFINES CONFIG_SPEAKER=1 CONFIG_SERVICE_SPEAKER_STANDBY_MS=0 CONFIG_CHARGER_HIGH_LOAD=1
)

pebble_unit_test(test_speaker_syscalls
  SOURCES
    pebble/apps/common/services/speaker/speaker_syscalls.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
  FUZZ
)

pebble_unit_test(test_transcription
  SOURCES
    pebble/apps/common/services/voice/transcription.c
)

pebble_unit_test(test_speech_end
  SOURCES pebble/apps/common/services/voice/speech_end.c
  INCLUDES pebble/apps/common/services/voice third_party/libfvad/libfvad/include
)

pebble_unit_test(test_speech_end_fvad
  SOURCES pebble/apps/common/services/voice/speech_end.c
  INCLUDES pebble/apps/common/services/voice third_party/libfvad/libfvad/include
  LIBS fvad
)

pebble_unit_test(test_voice
  SOURCES
    pebble/apps/common/services/voice/transcription.c
    pebble/apps/common/services/voice/voice.c
  INCLUDES pebble/apps/common/services/voice
  DEFINES CONFIG_MIC
  FUZZ
)

pebble_unit_test(test_voice_endpoint
  MODULES rand
  SOURCES
    pebble/apps/common/services/voice/transcription.c
    pebble/apps/common/services/voice_endpoint/service.c
    tests/unit/support/fakes/fake_session.c
  DEFINES CONFIG_MIC
)

pebble_unit_test(test_app_cache
  MODULES settings
  SOURCES
    pebble/apps/common/services/process_management/app_file.c
    pebble/apps/common/services/app_cache/service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_ble_central_service
  SOURCES
    pebble/apps/common/services/ble_central/ble_central.c
    pebble/apps/common/services/ble_central/ble_central_syscalls.c
    tests/unit/support/stubs/stubs_nimble_port.c
  INCLUDES
    third_party/nimble/port/include
    third_party/nimble/mynewt-nimble/nimble/include
    third_party/nimble/mynewt-nimble/nimble/host/include
    third_party/nimble/mynewt-nimble/nimble/transport/include
    third_party/nimble/mynewt-nimble/porting/nimble/include
  DEFINES
    CONFIG_NIMBLE_LOG_LEVEL=0
    CONFIG_SERVICE_BLE_CENTRAL=1
    CONFIG_SERVICE_BLE_CENTRAL_LOG_LEVEL=0
    CONFIG_SERVICE_BLE_CENTRAL_QUEUE_SIZE=1024
)

pebble_unit_test(test_mic_manager
  SOURCES
    pebble/apps/common/services/mic_manager/mic_manager.c
)

pebble_unit_test(test_mic_stream
  SOURCES
    pebble/apps/common/services/mic_stream/mic_stream.c
    pebble/apps/common/services/mic_manager/mic_manager.c
)

pebble_unit_test(test_app_install_manager
  MODULES settings rand gtypes
  SOURCES
    pebble/apps/common/resource/resource.c
    pebble/apps/common/resource/resource_storage.c
    pebble/apps/common/resource/resource_storage_builtin.c
    pebble/apps/common/resource/resource_storage_file.c
    pebble/apps/common/resource/resource_storage_flash.c
    pebble/apps/common/services/process_management/app_file.c
    pebble/apps/common/services/app_cache/service.c
    pebble/apps/common/services/process_management/app_storage.c
    pebble/apps/common/process_management/app_install_manager.c
    pebble/apps/common/process_management/pebble_process_md.c
    pebble/apps/common/services/blob_db/app_db.c
    pebble/apps/common/process_management/pebble_process_info.c
    drivers/flash/crc.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
    pebble/tests/unit/support/fakes/fake_system_app_registry_apps.c
  OVERRIDES fake_app_registry
)

pebble_unit_test(test_app_menu_data_source
  MODULES settings rand gtypes
  SOURCES
    drivers/flash/crc.c
    pebble/apps/common/process_management/app_install_manager.c
    pebble/apps/common/process_management/app_menu_data_source.c
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/process_management/pebble_process_md.c
    pebble/apps/common/resource/resource.c
    pebble/apps/common/resource/resource_storage.c
    pebble/apps/common/resource/resource_storage_builtin.c
    pebble/apps/common/resource/resource_storage_file.c
    pebble/apps/common/resource/resource_storage_flash.c
    pebble/apps/common/services/app_cache/service.c
    pebble/apps/common/services/blob_db/app_db.c
    pebble/apps/common/services/process_management/app_file.c
    pebble/apps/common/services/process_management/app_order_storage.c
    pebble/apps/common/services/process_management/app_storage.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_system_app_registry_apps.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
  OVERRIDES fake_app_registry
)

pebble_unit_test(test_process_loader_storage
  SOURCES
    lib/util/build_id.c
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/process_management/pebble_process_md.c
    pebble/apps/common/services/process_management/app_storage.c
    pebble/apps/common/services/process_management/process_loader_storage.c
    pebble/apps/common/process_management/process_runtime.c
    subsys/loader/loader.c
  DEFINES
    CONFIG_LOADER_LOG_LEVEL=0
)

# A firmware of each ABI
pebble_unit_test(test_app_storage_abi
  SOURCES
    lib/util/build_id.c
    pebble/apps/common/services/process_management/app_storage.c
  DEFINES TEST_FIRMWARE_ABI=1
)

pebble_unit_test(test_app_storage_abi_rv32imc
  SOURCE test_app_storage_abi.c
  SOURCES
    lib/util/build_id.c
    pebble/apps/common/services/process_management/app_storage.c
  DEFINES CONFIG_APP_SDK_RV32IMC TEST_FIRMWARE_ABI=255
)

pebble_unit_test(test_app_fetch_endpoint
  MODULES rand
  SOURCES
    pebble/apps/common/services/app_fetch_endpoint/service.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_accel_manager
  SOURCES
    drivers/base/device.c
    drivers/timer/timer.c
    drivers/sensor/sensor.c
    pebble/apps/common/services/accel_manager/service.c
    subsys/sensing/sensing.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
    CONFIG_SENSING_LOG_LEVEL=0
    CONFIG_SENSING_SENSORS=2
    CONFIG_SENSING_BUFFER_FRAMES=200
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MIN=1000
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX=9000
  FUZZ
)

# The same, with the Getafix shake thresholds and LIS2DW12 codes.
pebble_unit_test(test_accel_manager_getafix
  SOURCE test_accel_manager.c
  SOURCES
    drivers/base/device.c
    drivers/timer/timer.c
    drivers/sensor/sensor.c
    pebble/apps/common/services/accel_manager/service.c
    subsys/sensing/sensing.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
    CONFIG_SENSING_LOG_LEVEL=0
    CONFIG_SENSING_SENSORS=2
    CONFIG_SENSING_BUFFER_FRAMES=200
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MIN=613
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX=17162
    TEST_WK_THS_CODE_MAX=28
)

# The same, with the Obelix and Asterix shake thresholds and LSM6DSO codes.
pebble_unit_test(test_accel_manager_obelix
  SOURCE test_accel_manager.c
  SOURCES
    drivers/base/device.c
    drivers/timer/timer.c
    drivers/sensor/sensor.c
    pebble/apps/common/services/accel_manager/service.c
    subsys/sensing/sensing.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
    CONFIG_SENSING_LOG_LEVEL=0
    CONFIG_SENSING_SENSORS=2
    CONFIG_SENSING_BUFFER_FRAMES=200
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MIN=613
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX=24517
    TEST_WK_THS_CODE_MAX=40
)

pebble_unit_test(test_app_file
  SOURCES
    pebble/apps/common/services/process_management/app_file.c
)

pebble_unit_test(test_do_not_disturb
  MODULES settings time
  SOURCES
    pebble/apps/common/services/notifications/alerts_preferences.c
    pebble/apps/common/services/notifications/do_not_disturb.c
    subsys/cron/cron.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  FUZZ
)

pebble_unit_test(test_weather_service
  MODULES settings time
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/weather_db.c
    pebble/apps/common/services/weather/weather_service.c
    pebble/tests/unit/services/blob_db/weather_data_shared.c
)

pebble_unit_test(test_vibe
  SOURCES
    pebble/apps/common/services/vibe_pattern/service.c
    pebble/apps/common/applib/ui/vibes.c
    subsys/haptics/player.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  FUZZ
)

pebble_unit_test(test_vibe_intensity
  SOURCES
    pebble/apps/common/services/vibes/vibe_intensity.c
)

pebble_unit_test(test_vibe_score
  SOURCES
    pebble/apps/common/services/vibes/vibe_score.c
)

pebble_unit_test(test_vibe_score_info
  SOURCES
    pebble/apps/common/services/vibes/vibe_score_info.c
)

pebble_unit_test(test_touch
  SOURCES
    pebble/apps/common/services/touch/touch.c
  FUZZ
)

pebble_unit_test(test_touch_session
  SOURCES
    pebble/apps/common/services/touch/touch_session.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_hrm_manager
  SOURCES
    pebble/apps/common/services/hrm/hrm_manager.c
    kernel/tick.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_accel_service.c
  FUZZ
)

pebble_unit_test(test_hrm_agc
  SOURCES
    pebble/apps/common/services/hrm/hrm_agc.c
  DEFINES
    CONFIG_SERVICE_HRM_LOG_LEVEL=0
)

pebble_unit_test(test_hrm_ppg
  SOURCES
    pebble/apps/common/services/hrm/hrm_agc.c
    pebble/apps/common/services/hrm/hrm_ppg.c
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/ppg/sim.c
  DEFINES
    CONFIG_HRM_HRV
    CONFIG_SERVICE_HRM_LOG_LEVEL=0
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pebble_unit_test(test_hrm_backend_sim
  SOURCES
    pebble/apps/common/services/hrm/backend_sim.c
    pebble/apps/common/services/hrm/hrm_agc.c
    pebble/apps/common/services/hrm/hrm_ppg.c
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/ppg/sim.c
  DEFINES
    CONFIG_SERVICE_HRM_LOG_LEVEL=0
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pebble_unit_test(test_stationary
  SOURCES
    pebble/apps/common/services/stationary/service.c
  DEFINES
    CONFIG_SERVICE_STATIONARY_MODE
    CONFIG_SERVICE_STATIONARY_LOG_LEVEL=0
)

pebble_unit_test(test_ecompass
  SOURCES
    pebble/apps/common/services/ecompass/service.c
  DEFINES
    CONFIG_SERVICE_ECOMPASS_LOG_LEVEL=0
  FUZZ
)

pebble_unit_test(test_app_glance_service
  SOURCES
    pebble/apps/common/services/app_glances/app_glance_service.c
    pebble/apps/common/services/blob_db/app_glance_db.c
    pebble/apps/common/services/timeline/attribute.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
  FUZZ
)

pebble_unit_test(test_clock_time
  MODULES time
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_mic_capture
  SOURCES
    pebble/apps/common/services/mic_capture/mic_capture.c
    pebble/apps/common/services/mic_manager/mic_manager.c
    pebble/apps/common/services/blob_db/app_db.c
    pebble/tests/unit/support/fakes/fake_settings.c
  DEFINES CONFIG_SERVICE_MIC_CAPTURE
)

pebble_unit_test(test_voice_speex
  SOURCES pebble/apps/common/services/voice/voice_speex.c kernel/scratch.c
  DEFINES CONFIG_SCRATCH_HEAP_SIZE=1048576
  LIBS speex
  INCLUDES third_party/speex third_party/speex/speex/include
)

pebble_unit_test(test_prf_update
  SOURCES
    pebble/apps/common/services/prf_update/service.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_spi_flash.c
  DEFINES CONFIG_SERVICE_PRF_UPDATE_LOG_LEVEL=4
)

pebble_unit_test(test_ams
  SOURCES
    pebble/apps/common/services/music/ams_util.c
    pebble/apps/common/services/music/ams.c
    subsys/bluetooth/clients/ams/ams.c
    pebble/apps/common/services/music/service.c
    tests/unit/support/fakes/fake_gattc_service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  INCLUDES third_party/nimble/mynewt-nimble/nimble/host/include
  DEFINES CONFIG_MUSIC_ALBUM_ART_RECENTS=0
)

pebble_unit_test(test_ams_util
  SOURCES
    pebble/apps/common/services/music/ams_util.c
)

pebble_unit_test(test_system_message
  SOURCES
    pebble/apps/common/services/system_message/service.c
)

pebble_unit_test(test_system_versions
  SOURCES
    pebble/apps/common/services/system_versions/service.c
  DEFINES
    CONFIG_SERVICE_ACTIVITY
    CONFIG_SERVICE_BLOB_DB
)

add_subdirectory(activity)
add_subdirectory(app_message)
add_subdirectory(battery)
add_subdirectory(blob_db)
add_subdirectory(bluetooth)
add_subdirectory(compositor)
add_subdirectory(health)
add_subdirectory(notifications)
add_subdirectory(protobuf_log)
add_subdirectory(timeline)

pebble_unit_test(test_put_bytes_storage_raw
  SOURCES
    drivers/flash/crc.c
    pebble/apps/common/services/put_bytes/put_bytes_storage_raw.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_get_bytes_storage
  SOURCES
    pebble/apps/common/services/get_bytes/get_bytes_storage.c
  DEFINES
    CONFIG_COREDUMP=1
    CONFIG_FS=1
)

pebble_unit_test(test_battery_state_store
  SOURCES
    pebble/apps/common/services/battery/battery_state_store.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_battery_state_store_settings
  SOURCE test_battery_state_store.c
  MODULES settings time
  SOURCES
    pebble/apps/common/services/battery/battery_state_store.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_SETTINGS=1
)

pebble_unit_test(test_tz_storage_flash
  SOURCES
    pebble/apps/common/services/clock/tz_storage_flash.c
    tests/unit/support/fakes/fake_rtc.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_app_order_endpoint
  SOURCES
    pebble/apps/common/services/app_order_endpoint/service.c
)

pebble_unit_test(test_health_sync_endpoint
  SOURCES
    pebble/apps/common/services/health_sync_endpoint/service.c
)

pebble_unit_test(test_app_log_endpoint
  SOURCES
    pebble/apps/common/services/app_log_endpoint/service.c
  DEFINES
    CONFIG_SERVICE_APP_LOG_ENDPOINT_PP
)

pebble_unit_test(test_log_dump_endpoint
  SOURCES
    pebble/apps/common/services/log_dump_endpoint/service.c
)

pebble_unit_test(test_poll_remote
  SOURCES
    pebble/apps/common/services/poll_remote/service.c
  DEFINES
    CONFIG_SERVICE_POLL_REMOTE_ENDPOINT
)

pebble_unit_test(test_firmware_update
  SOURCES
    pebble/apps/common/services/firmware_update/service.c
)

pebble_unit_test(test_send_text_service
  SOURCES
    pebble/apps/common/services/send_text_service/service.c
)

pebble_unit_test(test_alarm_tones
  SOURCES
    pebble/apps/common/services/alarms/alarm_tones.c
)

pebble_unit_test(test_touch_nav_service
  SOURCES
    pebble/apps/common/services/touch/touch_nav_service.c
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
  FUZZ
)

pebble_unit_test(test_mic_source
  SOURCES
    pebble/apps/common/services/mic_manager/mic_source.c
  DEFINES
    CONFIG_SERVICE_MIC_MANAGER_QUEUE_MAX_MS=320
    CONFIG_SERVICE_MIC_MANAGER_QUEUE_MIN_MS=128
)

pebble_unit_test(test_idle_watchdog
  SOURCES
    pebble/apps/common/services/idle_watchdog/service.c
  OVERRIDES nimble_ble
)

pebble_unit_test(test_rtc_sync
  SOURCES
    pebble/apps/common/services/clock/rtc_sync.c
  DEFINES CONFIG_SERVICE_CLOCK_RTC_SAVE_INTERVAL=600
)

pebble_unit_test(test_process_commands
  SOURCES
    pebble/apps/common/services/process_management/process_commands.c
    subsys/shell/shell.c
  DEFINES
    CONFIG_SHELL
    CONFIG_SHELL_ARGC_MAX=6
    CONFIG_SHELL_CMD_BUFF_SIZE=64
    CONFIG_SHELL_PRINTF_BUFF_SIZE=128
    CONFIG_SHELL_RX_BUFF_SIZE=16
)

pebble_unit_test(test_mfg_serials
  SOURCES
    pebble/apps/common/services/mfg_info/mfg_serials.c
  DEFINES CONFIG_FLASH_OTP=1
  PLATFORMS emery
)
