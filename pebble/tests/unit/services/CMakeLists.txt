# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The timezone database the tests check against, as a C array. The
# firmware bakes the same bytes into a resource.
set(timezone_fixture ${CMAKE_CURRENT_BINARY_DIR}/timezone_fixture.auto.h)
set(timezones_olson ${PBL_BASE}/pebble/resources/normal/base/tzdata/timezones_olson.txt)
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
    pebble/src/services/data_logging/analytics.c
)

pebble_unit_test(test_language_pack_protocol
  SOURCES pebble/src/services/language_pack/protocol.c
)

pebble_unit_test(test_put_bytes
  SOURCES
    pebble/src/services/put_bytes/put_bytes.c
    pebble/src/services/put_bytes/put_bytes_storage.c
    tests/unit/support/fakes/fake_session.c
    pebble/tests/unit/support/fakes/fake_events.c
    pebble/tests/unit/support/fakes/fake_put_bytes_storage_mem.c
    pebble/tests/unit/support/fakes/fake_resource_storage.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_spi_flash.c
  PLATFORMS emery gabbro flint
)

pebble_unit_test(test_get_bytes
  SOURCES
    pebble/src/services/get_bytes/get_bytes.c
    tests/unit/support/fakes/fake_session.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_SOC_POSIX
)

pebble_unit_test(test_language_pack
  MODULES resources
  SOURCES
    subsys/i18n/i18n.c
    pebble/tests/unit/support/fakes/fake_wire.c
    pebble/src/services/language_pack/language_pack.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_language_pack_storage
  SOURCES
    pebble/src/services/put_bytes/put_bytes_storage_file.c
    subsys/i18n/i18n.c
    pebble/tests/unit/support/fakes/fake_wire.c
    pebble/src/services/language_pack/language_pack.c
    pebble/src/resource/resource.c
    pebble/src/resource/resource_storage.c
    pebble/src/resource/resource_storage_builtin.c
    pebble/src/resource/resource_storage_file.c
    pebble/src/resource/resource_storage_flash.c
    subsys/fs/pfs/flash_translation.c
    subsys/fs/pfs/pfs.c
    subsys/fs/fs.c
    subsys/fs/pfs/pfs_fs.c
    tests/unit/support/fakes/fake_pfs.c
    pebble/src/services/process_management/app_file.c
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
    pebble/src/services/tick_timer/service.c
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
    pebble/src/services/contacts/attributes_address.c
    pebble/src/services/contacts/contacts.c
    pebble/src/services/blob_db/contacts_db.c
)

pebble_unit_test(test_evented_timer
  SOURCES
    pebble/src/services/evented_timer/service.c
)

pebble_unit_test(test_music_endpoint
  SOURCES
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_session.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/src/services/music/endpoint.c
    pebble/src/services/music/service.c
  DEFINES CONFIG_MUSIC_ALBUM_ART_RECENTS=2
)

pebble_unit_test(test_ping
  SOURCES
    pebble/src/services/ping/service.c
)

pebble_unit_test(test_plugin_service
  SOURCES
    pebble/src/services/plugin_service/service.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_remote_input
  SOURCES
    pebble/src/services/remote_input/service.c
    pebble/src/core/input_buttons.c
    subsys/input/input.c
  DEFINES
    CONFIG_SERVICE_TOUCH
)

pebble_unit_test(test_imaging
  SOURCES
    tests/unit/support/fakes/fake_session.c
    pebble/src/services/imaging/imaging.c
    kernel/scratch.c
  DEFINES CONFIG_SCRATCH_HEAP_SHARED
)

pebble_unit_test(test_notification_image
  SOURCES
    pebble/src/services/notifications/notification_image.c
  DEFINES CONFIG_NOTIFICATION_IMAGE_RECENTS=2
)

pebble_unit_test(test_compass_cal
  SOURCES
    pebble/src/services/ecompass/correction.c
)

pebble_unit_test(test_light
  SOURCES
    pebble/src/services/light/service.c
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
)

pebble_unit_test(test_als_screen_compensation
  SOURCES
    pebble/src/services/light/als_screen_compensation_math.c
    pebble/src/services/light/als_screen_compensation_region.c
  DEFINES CONFIG_ALS_SCREEN_COMPENSATION CONFIG_ALS_BITS=16
)

pebble_unit_test(test_phone_pp
  SOURCES
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_session.c
    pebble/src/services/phone_call/util.c
    pebble/src/services/phone_pp/service.c
)

pebble_unit_test(test_phone_call
  SOURCES
    pebble/src/services/phone_call/service.c
)

pebble_unit_test(test_phone_call_handsfree
  SOURCES
    pebble/src/services/phone_call/service.c
  DEFINES
    CONFIG_SERVICE_BLUETOOTH_HANDSFREE=1
)

pebble_unit_test(test_debounced_connection_service
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_session.c
    pebble/tests/unit/support/fakes/fake_app_session.c
    pebble/src/services/debounced_connection_service/service.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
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
    pebble/src/services/timezone_database/service.c
    pebble/src/services/clock/service.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  DEFINES
    CONFIG_BACKLIGHT_HAS_COLOR
    CONFIG_SERVICE_SERVICES_NORMAL
)

pebble_unit_test(test_timezone_database
  SOURCES
    tests/unit/support/fakes/fake_spi_flash.c
    pebble/src/services/timezone_database/service.c
  INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
  DEPENDS pbl_timezone_fixture
)

pebble_unit_test(test_wakeup
  MODULES resources settings rand
  SOURCES
    pebble/src/process_management/pebble_process_info.c
    pebble/src/services/wakeup/service.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_migrate_wakeup
  MODULES resources settings rand
  SOURCES
    pebble/src/process_management/pebble_process_info.c
    pebble/src/services/wakeup/service.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_registry_endpoint
  SOURCES
    pebble/src/services/registry_endpoint/service.c
)

pebble_unit_test(test_audio_endpoint
  SOURCES
    pebble/src/services/audio_endpoint/service.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_speaker_service
  SOURCES
    pebble/src/services/speaker/speaker_service.c
    pebble/src/services/speaker/note_sequence.c
    pebble/src/services/speaker/pcm_stream.c
    pebble/src/services/speaker/track_player.c
    pebble/tests/unit/support/fakes/fake_events.c
  DEFINES CONFIG_SPEAKER=1 CONFIG_SERVICE_SPEAKER_STANDBY_MS=0 CONFIG_CHARGER_HIGH_LOAD=1
)

pebble_unit_test(test_transcription
  SOURCES
    pebble/src/services/voice/transcription.c
)

pebble_unit_test(test_voice
  SOURCES
    pebble/src/services/voice/transcription.c
    pebble/src/services/voice/voice.c
    pebble/tests/unit/support/fakes/fake_events.c
  DEFINES CONFIG_MIC
)

pebble_unit_test(test_voice_endpoint
  MODULES rand
  SOURCES
    pebble/src/services/voice/transcription.c
    pebble/src/services/voice_endpoint/service.c
    tests/unit/support/fakes/fake_session.c
  DEFINES CONFIG_MIC
)

pebble_unit_test(test_app_cache
  MODULES settings
  SOURCES
    pebble/src/services/process_management/app_file.c
    pebble/src/services/app_cache/service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_unit_test(test_mic_manager
  SOURCES
    pebble/src/services/mic_manager/mic_manager.c
)

pebble_unit_test(test_mic_stream
  SOURCES
    pebble/src/services/mic_stream/mic_stream.c
    pebble/src/services/mic_manager/mic_manager.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_unit_test(test_app_install_manager
  MODULES settings rand gtypes
  SOURCES
    pebble/src/resource/resource.c
    pebble/src/resource/resource_storage.c
    pebble/src/resource/resource_storage_builtin.c
    pebble/src/resource/resource_storage_file.c
    pebble/src/resource/resource_storage_flash.c
    pebble/src/services/process_management/app_file.c
    pebble/src/services/app_cache/service.c
    pebble/src/services/process_management/app_storage.c
    pebble/src/process_management/app_install_manager.c
    pebble/src/process_management/pebble_process_md.c
    pebble/src/services/blob_db/app_db.c
    pebble/src/process_management/pebble_process_info.c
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
    pebble/src/process_management/app_install_manager.c
    pebble/src/process_management/app_menu_data_source.c
    pebble/src/process_management/pebble_process_info.c
    pebble/src/process_management/pebble_process_md.c
    pebble/src/resource/resource.c
    pebble/src/resource/resource_storage.c
    pebble/src/resource/resource_storage_builtin.c
    pebble/src/resource/resource_storage_file.c
    pebble/src/resource/resource_storage_flash.c
    pebble/src/services/app_cache/service.c
    pebble/src/services/blob_db/app_db.c
    pebble/src/services/process_management/app_file.c
    pebble/src/services/process_management/app_order_storage.c
    pebble/src/services/process_management/app_storage.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_system_app_registry_apps.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
  OVERRIDES fake_app_registry
)

pebble_unit_test(test_process_loader_storage
  SOURCES
    lib/util/build_id.c
    pebble/src/process_management/pebble_process_info.c
    pebble/src/process_management/pebble_process_md.c
    pebble/src/services/process_management/app_storage.c
    pebble/src/services/process_management/process_loader_storage.c
    pebble/src/process_management/process_runtime.c
    subsys/loader/loader.c
  DEFINES
    CONFIG_LOADER_LOG_LEVEL=0
)

pebble_unit_test(test_app_fetch_endpoint
  MODULES rand
  SOURCES
    pebble/src/services/app_fetch_endpoint/service.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_accel_manager
  SOURCES
    drivers/base/device.c
    drivers/timer/timer.c
    drivers/sensor/sensor.c
    pebble/src/services/accel_manager/service.c
    subsys/sensing/sensing.c
    pebble/tests/unit/support/fakes/fake_events.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
    CONFIG_SENSING_LOG_LEVEL=0
    CONFIG_SENSING_SENSORS=2
    CONFIG_SENSING_BUFFER_FRAMES=200
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MIN=1000
    CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX=9000
)

# The same, with the Getafix shake thresholds and LIS2DW12 codes.
pebble_unit_test(test_accel_manager_getafix
  SOURCE test_accel_manager.c
  SOURCES
    drivers/base/device.c
    drivers/timer/timer.c
    drivers/sensor/sensor.c
    pebble/src/services/accel_manager/service.c
    subsys/sensing/sensing.c
    pebble/tests/unit/support/fakes/fake_events.c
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
    pebble/src/services/accel_manager/service.c
    subsys/sensing/sensing.c
    pebble/tests/unit/support/fakes/fake_events.c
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
    pebble/src/services/process_management/app_file.c
)

pebble_unit_test(test_do_not_disturb
  MODULES settings time
  SOURCES
    pebble/src/services/notifications/alerts_preferences.c
    pebble/src/services/notifications/do_not_disturb.c
    subsys/cron/cron.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_weather_service
  MODULES settings time
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/src/services/blob_db/weather_db.c
    pebble/src/services/weather/weather_service.c
    pebble/tests/unit/services/blob_db/weather_data_shared.c
)

pebble_unit_test(test_vibe
  SOURCES
    pebble/src/services/vibe_pattern/service.c
    pebble/src/applib/ui/vibes.c
    subsys/haptics/player.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_vibe_intensity
  SOURCES
    pebble/src/services/vibes/vibe_intensity.c
)

pebble_unit_test(test_vibe_score
  SOURCES
    pebble/src/services/vibes/vibe_score.c
)

pebble_unit_test(test_vibe_score_info
  SOURCES
    pebble/src/services/vibes/vibe_score_info.c
)

pebble_unit_test(test_touch
  SOURCES
    pebble/src/services/touch/touch.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_unit_test(test_touch_session
  SOURCES
    pebble/src/services/touch/touch_session.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_hrm_manager
  SOURCES
    pebble/src/services/hrm/hrm_manager.c
    kernel/tick.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_accel_service.c
)

pebble_unit_test(test_hrm_agc
  SOURCES
    pebble/src/services/hrm/hrm_agc.c
  DEFINES
    CONFIG_SERVICE_HRM_LOG_LEVEL=0
)

pebble_unit_test(test_hrm_ppg
  SOURCES
    pebble/src/services/hrm/hrm_agc.c
    pebble/src/services/hrm/hrm_ppg.c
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
    pebble/src/services/hrm/backend_sim.c
    pebble/src/services/hrm/hrm_agc.c
    pebble/src/services/hrm/hrm_ppg.c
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
    pebble/src/services/stationary/service.c
  DEFINES
    CONFIG_SERVICE_STATIONARY_MODE
    CONFIG_SERVICE_STATIONARY_LOG_LEVEL=0
)

pebble_unit_test(test_ecompass
  SOURCES
    pebble/src/services/ecompass/service.c
    pebble/tests/unit/support/fakes/fake_events.c
  DEFINES
    CONFIG_SERVICE_ECOMPASS_LOG_LEVEL=0
)

pebble_unit_test(test_app_glance_service
  SOURCES
    pebble/src/services/app_glances/app_glance_service.c
    pebble/src/services/blob_db/app_glance_db.c
    pebble/src/services/timeline/attribute.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_clock_time
  MODULES time
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_mic_capture
  SOURCES
    pebble/src/services/mic_capture/mic_capture.c
    pebble/src/services/mic_manager/mic_manager.c
    pebble/src/services/blob_db/app_db.c
    pebble/tests/unit/support/fakes/fake_events.c
    pebble/tests/unit/support/fakes/fake_settings.c
  DEFINES CONFIG_SERVICE_MIC_CAPTURE
)

pebble_unit_test(test_voice_speex
  SOURCES pebble/src/services/voice/voice_speex.c kernel/scratch.c
  DEFINES CONFIG_SCRATCH_HEAP_SIZE=1048576
  LIBS speex
  INCLUDES third_party/speex third_party/speex/speex/include
)

pebble_unit_test(test_prf_update
  SOURCES
    pebble/src/services/prf_update/service.c
    pebble/tests/unit/support/fakes/fake_bootbit.c
    tests/unit/support/fakes/fake_spi_flash.c
  DEFINES CONFIG_SERVICE_PRF_UPDATE_LOG_LEVEL=4
)

pebble_unit_test(test_ams
  SOURCES
    pebble/src/services/music/ams_util.c
    pebble/src/services/music/ams.c
    subsys/bluetooth/clients/ams/ams.c
    pebble/src/services/music/service.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_gattc_service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  INCLUDES third_party/nimble/mynewt-nimble/nimble/host/include
  DEFINES CONFIG_MUSIC_ALBUM_ART_RECENTS=0
)

pebble_unit_test(test_ams_util
  SOURCES
    pebble/src/services/music/ams_util.c
)

pebble_unit_test(test_system_message
  SOURCES
    pebble/src/services/system_message/service.c
)

pebble_unit_test(test_system_versions
  SOURCES
    pebble/src/services/system_versions/service.c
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
    pebble/src/services/put_bytes/put_bytes_storage_raw.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_get_bytes_storage
  SOURCES
    pebble/src/services/get_bytes/get_bytes_storage.c
  DEFINES
    CONFIG_COREDUMP=1
    CONFIG_FS=1
)

pebble_unit_test(test_battery_state_store
  SOURCES
    pebble/src/services/battery/battery_state_store.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_battery_state_store_settings
  SOURCE test_battery_state_store.c
  MODULES settings time
  SOURCES
    pebble/src/services/battery/battery_state_store.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_SETTINGS=1
)

pebble_unit_test(test_tz_storage_flash
  SOURCES
    pebble/src/services/clock/tz_storage_flash.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_app_order_endpoint
  SOURCES
    pebble/src/services/app_order_endpoint/service.c
)

pebble_unit_test(test_health_sync_endpoint
  SOURCES
    pebble/src/services/health_sync_endpoint/service.c
)

pebble_unit_test(test_app_log_endpoint
  SOURCES
    pebble/src/services/app_log_endpoint/service.c
  DEFINES
    CONFIG_SERVICE_APP_LOG_ENDPOINT_PP
)

pebble_unit_test(test_log_dump_endpoint
  SOURCES
    pebble/src/services/log_dump_endpoint/service.c
)

pebble_unit_test(test_poll_remote
  SOURCES
    pebble/src/services/poll_remote/service.c
  DEFINES
    CONFIG_SERVICE_POLL_REMOTE_ENDPOINT
)

pebble_unit_test(test_firmware_update
  SOURCES
    pebble/src/services/firmware_update/service.c
)

pebble_unit_test(test_send_text_service
  SOURCES
    pebble/src/services/send_text_service/service.c
)

pebble_unit_test(test_alarm_tones
  SOURCES
    pebble/src/services/alarms/alarm_tones.c
)

pebble_unit_test(test_touch_nav_service
  SOURCES
    pebble/src/services/touch/touch_nav_service.c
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
)

pebble_unit_test(test_mic_source
  SOURCES
    pebble/src/services/mic_manager/mic_source.c
  DEFINES
    CONFIG_SERVICE_MIC_MANAGER_QUEUE_MAX_MS=320
    CONFIG_SERVICE_MIC_MANAGER_QUEUE_MIN_MS=128
)

pebble_unit_test(test_event_service
  SOURCES
    pebble/src/services/event_service/service.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_idle_watchdog
  SOURCES
    pebble/src/services/idle_watchdog/service.c
  OVERRIDES nimble_ble
)

pebble_unit_test(test_rtc_sync
  SOURCES
    pebble/src/services/clock/rtc_sync.c
  DEFINES CONFIG_SERVICE_CLOCK_RTC_SAVE_INTERVAL=600
)

pebble_unit_test(test_process_commands
  SOURCES
    pebble/src/services/process_management/process_commands.c
    subsys/shell/shell.c
  DEFINES
    CONFIG_SHELL
    CONFIG_SHELL_ARGC_MAX=6
    CONFIG_SHELL_CMD_BUFF_SIZE=64
    CONFIG_SHELL_PRINTF_BUFF_SIZE=128
    CONFIG_SHELL_RX_BUFF_SIZE=16
)
