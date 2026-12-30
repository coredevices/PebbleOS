/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/util/byteorder.h>

#include <pbl_test.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/resource/resource.h>
#include <pebble/services/mfg_info.h>
#include <pebble/services/mfg_serials.h>
#include <pebble/system/firmware_metadata.h>

void system_version_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t length);

// The response as the phone reads it.
struct PBL_PACKED versions_response {
  uint8_t command;
  FirmwareMetadata running_fw_metadata;
  FirmwareMetadata recovery_fw_metadata;
  uint32_t boot_version;
  char hw_version[MFG_HW_VERSION_SIZE];
  char serial_number[MFG_SERIAL_NUMBER_SIZE];
  uint8_t device_address[6];
  ResourceVersion system_resources_version;
  char iso_locale[PBL_I18N_LOCALE_LEN];
  uint16_t lang_version;
  struct pbl_pp_capabilities capabilities;
  bool is_unfaithful;
  uint16_t activity_insights_version;
  uint16_t javascript_bytecode_version;
  struct PBL_PACKED {
    uint8_t version;
    uint8_t length;
    uint8_t abi;
    uint8_t display_shape;
    uint16_t display_width;
    uint16_t display_height;
    uint32_t features;
    uint16_t app_memory_kib;
    uint8_t display_color_depth;
    uint8_t reserved;
    char name[16];
  } platform_info;
};

static struct versions_response s_response;
static size_t s_response_length;
static struct pbl_pp_session *s_response_session;

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                size_t length, uint32_t timeout) {
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_SYSTEM_VERSION);
  pbl_test_assert_eq(length, sizeof(s_response));
  memcpy(&s_response, data, length);
  s_response_length = length;
  s_response_session = session;
  return 0;
}

int boot_version_get(uint32_t *version) {
  *version = 0x01020304;
  return 0;
}

static bool s_recovery_tag_unterminated;

bool version_copy_running_fw_metadata(FirmwareMetadata *out) {
  *out = (FirmwareMetadata){.version_timestamp = 0x11223344};
  strcpy(out->version_tag, "v4.9.0");
  strcpy(out->version_short, "abcdef1");
  return true;
}

bool version_copy_recovery_fw_metadata(FirmwareMetadata *out) {
  *out = (FirmwareMetadata){.version_timestamp = 1, .is_recovery_firmware = true};
  if (s_recovery_tag_unterminated) {
    memset(out->version_tag, 'x', sizeof(out->version_tag));
  } else {
    strcpy(out->version_tag, "v4.0-prf");
  }
  strcpy(out->version_short, "1234567");
  return true;
}

void mfg_info_get_hw_version(char *out, size_t size) {
  strncpy(out, "DVT2", size);
}

void mfg_info_get_serialnumber(char *out, size_t size) {
  strncpy(out, "Q123456789AB", size);
}

static char s_locale[PBL_I18N_LOCALE_LEN] = "fr_FR";

char *pbl_i18n_get_locale(void) {
  return s_locale;
}

uint16_t pbl_i18n_get_version(void) {
  return 0x0a0b;
}

void bt_local_id_copy_address(uint8_t addr_out[6]) {
  const uint8_t addr[6] = {1, 2, 3, 4, 5, 6};
  memcpy(addr_out, addr, sizeof(addr));
}

ResourceVersion resource_get_system_version(void) {
  return (ResourceVersion){.crc = 0xcafef00d, .timestamp = 0x5a5a1234};
}

static bool s_faithful;

bool blob_db_is_faithful(void) {
  return s_faithful;
}

uint16_t activity_insights_settings_get_version(void) {
  return 7;
}

uint32_t platform_get_features(void) {
  return 0x00010203;
}

static void prv_request(void) {
  const uint8_t request[] = {0x00};
  system_version_protocol_msg_callback((struct pbl_pp_session *)0x1234, request, sizeof(request));
}

PBL_TEST_SETUP(system_versions) {
  memset(&s_response, 0, sizeof(s_response));
  s_response_length = 0;
  s_response_session = nullptr;
  s_recovery_tag_unterminated = false;
  s_faithful = true;
}

PBL_TEST(system_versions, response) {
  prv_request();
  pbl_test_assert_eq(s_response_length, sizeof(s_response));
  pbl_test_assert_ptr_eq(s_response_session, (struct pbl_pp_session *)0x1234);
  pbl_test_assert_eq(s_response.command, 0x01);

  pbl_test_assert_eq(pbl_be32_to_cpu(s_response.running_fw_metadata.version_timestamp), 0x11223344);
  pbl_test_assert_str_eq(s_response.running_fw_metadata.version_tag, "v4.9.0");
  pbl_test_assert_str_eq(s_response.running_fw_metadata.version_short, "abcdef1");
  pbl_test_assert_str_eq(s_response.recovery_fw_metadata.version_tag, "v4.0-prf");
  pbl_test_assert(s_response.recovery_fw_metadata.is_recovery_firmware);

  pbl_test_assert_eq(pbl_be32_to_cpu(s_response.boot_version), 0x01020304);
  pbl_test_assert_mem_eq(s_response.hw_version, "DVT2", 4);
  pbl_test_assert_mem_eq(s_response.serial_number, "Q123456789AB", 12);
  const uint8_t addr[6] = {1, 2, 3, 4, 5, 6};
  pbl_test_assert_mem_eq(s_response.device_address, addr, sizeof(addr));
  pbl_test_assert_eq(pbl_be32_to_cpu(s_response.system_resources_version.crc), 0xcafef00d);
  pbl_test_assert_eq(pbl_be32_to_cpu(s_response.system_resources_version.timestamp), 0x5a5a1234);
  pbl_test_assert_str_eq(s_response.iso_locale, "fr_FR");
  pbl_test_assert_eq(pbl_be16_to_cpu(s_response.lang_version), 0x0a0b);
  pbl_test_assert(!s_response.is_unfaithful);
  pbl_test_assert_eq(pbl_be16_to_cpu(s_response.activity_insights_version), 7);
}

PBL_TEST(system_versions, capabilities) {
  prv_request();
  const struct pbl_pp_capabilities caps = s_response.capabilities;
  pbl_test_assert(caps.run_state_support);
  pbl_test_assert(caps.infinite_log_dumping_support);
  pbl_test_assert(caps.extended_music_service);
  pbl_test_assert(caps.lang_pack_support);
  pbl_test_assert(caps.app_message_8k_support);
  pbl_test_assert(caps.voice_api_support);
  pbl_test_assert(caps.unread_coredump_support);
  pbl_test_assert(caps.smooth_fw_install_progress_support);
  pbl_test_assert(caps.continue_fw_install_across_disconnect_support);
  pbl_test_assert(caps.weather_db_v4_support);
  pbl_test_assert(caps.weather_db_sized_records_support);
  pbl_test_assert(caps.multiple_language_packs_support);
  pbl_test_assert(caps.platform_info_appended);
  pbl_test_assert(!caps.settings_sync_support);
  pbl_test_assert(!caps.imaging_support);
}

PBL_TEST(system_versions, platform_info) {
  prv_request();
  pbl_test_assert_eq(s_response.platform_info.version, PROCESS_PLATFORM_INFO_VERSION);
  pbl_test_assert_eq(s_response.platform_info.length, sizeof(s_response.platform_info));
  pbl_test_assert_eq(s_response.platform_info.abi, PLATFORM_ABI_ARMV7M);
  pbl_test_assert_eq(s_response.platform_info.display_shape, PLATFORM_DISPLAY_SHAPE_RECT);
  pbl_test_assert_eq(pbl_be16_to_cpu(s_response.platform_info.display_width),
                     CONFIG_PLATFORM_DISPLAY_WIDTH);
  pbl_test_assert_eq(pbl_be16_to_cpu(s_response.platform_info.display_height),
                     CONFIG_PLATFORM_DISPLAY_HEIGHT);
  pbl_test_assert_eq(pbl_be32_to_cpu(s_response.platform_info.features), 0x00010203);
  pbl_test_assert_eq(pbl_be16_to_cpu(s_response.platform_info.app_memory_kib),
                     CONFIG_PLATFORM_MAX_APP_MEMORY_SIZE / 1024);
  pbl_test_assert_eq(s_response.platform_info.display_color_depth,
                     PLATFORM_DISPLAY_COLOR_DEPTH_64_COLORS);
  pbl_test_assert_str_eq(s_response.platform_info.name, CONFIG_PLATFORM_NAME);
}

PBL_TEST(system_versions, unterminated_strings_cleared) {
  s_recovery_tag_unterminated = true;
  prv_request();
  const char zeros[FW_METADATA_VERSION_TAG_BYTES] = {};
  pbl_test_assert_mem_eq(s_response.recovery_fw_metadata.version_tag, zeros, sizeof(zeros));
  pbl_test_assert_str_eq(s_response.recovery_fw_metadata.version_short, "1234567");
}

PBL_TEST(system_versions, unfaithful) {
  s_faithful = false;
  prv_request();
  pbl_test_assert(s_response.is_unfaithful);
}

PBL_TEST(system_versions, long_locale_truncated) {
  memset(s_locale, 'z', sizeof(s_locale));
  prv_request();
  pbl_test_assert_eq(strlen(s_response.iso_locale), PBL_I18N_LOCALE_LEN - 1);
  strcpy(s_locale, "fr_FR");
}

PBL_TEST(system_versions, invalid_request) {
  const uint8_t request[] = {0x7f};
  system_version_protocol_msg_callback(nullptr, request, sizeof(request));
  pbl_test_assert_eq(s_response_length, 0);
}
