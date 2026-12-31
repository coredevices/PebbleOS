# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_app_message
  MODULES rand
  SOURCES
    pebble/apps/common/applib/app_message/app_message.c
    pebble/apps/common/applib/app_message/app_message_outbox.c
    pebble/apps/common/applib/app_message/app_message_inbox.c
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/applib/dict.c
)

pebble_unit_test(test_app_inbox
  SOURCES
    pebble/apps/common/applib/app_inbox.c
    pebble/apps/common/services/app_inbox_service/service.c
  FUZZ
)

pebble_unit_test(test_app_outbox
  SOURCES
    pebble/apps/common/applib/app_outbox.c
    pebble/apps/common/services/app_outbox_service/service.c
  FUZZ
)

pebble_unit_test(test_cpu_cache
  SOURCES
    pebble/apps/common/applib/cpu_cache.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_persist
  MODULES settings rand
  SOURCES
    pebble/apps/common/applib/dict.c
    pebble/apps/common/applib/persist.c
    pebble/apps/common/services/process_management/app_file.c
    pebble/apps/common/services/persist/service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
  FUZZ
)

pebble_unit_test(test_pbl_std
  SOURCES
    pebble/apps/common/applib/pbl_std/pbl_std.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_spi_flash.c
  FUZZ
)

pebble_unit_test(test_strftime
  SOURCES
    pebble/apps/common/applib/pbl_std/pbl_std.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pebble_unit_test(test_text_render
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/draw/gbitmap.c
    pebble/apps/common/applib/graphics/gbitmap_sdk.c
    pebble/subsys/graphics/text/render.c
    pebble/subsys/graphics/fonts/codepoint.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
)

pebble_unit_test(test_text_resources
  MODULES resources
  SOURCES
    subsys/logging/hexdump.c
    pebble/subsys/graphics/fonts/codepoint.c
    pebble/subsys/graphics/fonts/fonts.c
    pebble/apps/common/applib/graphics/fonts.c
    pebble/subsys/graphics/text/resources.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/applib/test_text_resources_font_stub.c
  PLATFORMS default flint
)

pebble_unit_test(test_freeink_text
  MODULES resources
  SOURCES
    subsys/logging/hexdump.c
    pebble/subsys/graphics/fonts/codepoint.c
    pebble/subsys/graphics/fonts/fonts.c
    pebble/apps/common/applib/graphics/fonts.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/text/freeink.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/applib/test_text_resources_font_stub.c
  INCLUDES pebble/tests/unit/applib/freeink pebble/subsys/graphics/text
  DEFINES PEBBLE_FREEINK=1 RESOURCE_ID_FREEINK_SYSTEM=RESOURCE_ID_GOTHIC_18
  PLATFORMS default flint
)

pebble_unit_test(test_system_resource_language_fonts
  SOURCES
    subsys/logging/hexdump.c
    pebble/subsys/graphics/fonts/codepoint.c
    pebble/subsys/graphics/fonts/fonts.c
    pebble/apps/common/applib/graphics/fonts.c
    pebble/subsys/graphics/text/resources.c
    pebble/apps/common/resource/resource.c
    pebble/apps/common/resource/resource_storage.c
    pebble/apps/common/resource/resource_storage_builtin.c
    pebble/apps/common/resource/resource_storage_file.c
    pebble/apps/common/resource/resource_storage_flash.c
    pebble/apps/common/resource/system_resource.c
    subsys/fs/pfs/flash_translation.c
    subsys/fs/pfs/pfs.c
    subsys/fs/fs.c
    subsys/fs/pfs/pfs_fs.c
    tests/unit/support/fakes/fake_pfs.c
    pebble/apps/common/services/process_management/app_file.c
    drivers/flash/crc.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    tests/unit/support/fakes/fake_spi_flash.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
    pebble/tests/unit/support/fixtures/resources/pfs_resource_table.c
  OVERRIDES language_fonts
  FUZZ
)

pebble_unit_test(test_bitmap_layer
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/ui/bitmap_layer.c
    pebble/subsys/graphics/ui/layer.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
)

pebble_unit_test(test_unobstructed_area_service
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/ui/layer.c
    pebble/apps/common/applib/ui/layer_sdk.c
    pebble/apps/common/applib/unobstructed_area_service.c
  FUZZ
)

pebble_unit_test(test_touch_service
  SOURCES
    pebble/apps/common/applib/touch_service.c
)

pebble_unit_test(test_dark_mode_service
  SOURCES
    pebble/apps/common/applib/dark_mode_service.c
)

pebble_unit_test(test_moddable_syscalls
  SOURCES
    pebble/apps/common/applib/moddable/moddable_syscalls.c
    pebble/apps/common/services/process_management/app_file.c
    lib/util/uuid.c
  DEFINES
    UNITTEST_WITH_SYSCALL_PRIVILEGES=1
    CONFIG_MODDABLE_XS=1
  FUZZ
)

pebble_unit_test(test_notification_service
  SOURCES
    pebble/apps/common/applib/notification_service.c
)

pebble_unit_test(test_accel_service
  SOURCES
    pebble/apps/common/applib/accel_service.c
)

pebble_unit_test(test_tick_timer_service
  SOURCES
    pebble/apps/common/applib/tick_timer_service.c
)

pebble_unit_test(test_app_glance
  SOURCES
    pebble/apps/common/applib/app_glance.c
    pebble/apps/common/applib/template_string.c
    pebble/apps/common/services/app_glances/app_glance_service.c
    pebble/apps/common/services/blob_db/app_glance_db.c
    pebble/apps/common/services/timeline/attribute.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_template_string
  SOURCES
    pebble/apps/common/applib/template_string.c
)

pebble_unit_test(test_platform
  SOURCES
    pebble/apps/common/applib/platform.c
  PLATFORMS emery flint gabbro
)

pebble_unit_test(test_dict
  SOURCES
    pebble/apps/common/applib/dict.c
)

pebble_unit_test(test_qr_code
  MODULES graphics
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/apps/common/applib/graphics/8_bit/framebuffer.c
    pebble/subsys/graphics/ui/layer.c
    pebble/apps/common/ui/qr_code.c
    pebble/subsys/graphics/draw/8_bit/bitblt_private.c
    third_party/qr_code_generator/QR-Code-generator/c/qrcodegen.c
    third_party/qr_code_generator/qrcodegen_ext.c
  INCLUDES
    pebble/tests/unit/graphics
    third_party/qr_code_generator/include
    third_party/qr_code_generator/QR-Code-generator/c
  DEFINES QRCODEGEN_TEST
  PLATFORMS emery
  TEST_IMAGES
)
