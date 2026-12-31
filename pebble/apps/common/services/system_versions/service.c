/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/drivers/socinfo.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/compiler.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>

#include <pebble/boot/version.h>
#include <pebble/services/activity/insights_settings.h>
#ifdef CONFIG_SERVICE_BLOB_DB
#include <pebble/services/blob_db/faithful.h>
#endif
#include <pbl/util/byteorder.h>
#include <pbl/util/string.h>

#include <pebble/applib/platform.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/resource/resource.h>
#include <pebble/resource/system_resource.h>
#include <pebble/services/bluetooth/local_id.h>
#include <pebble/services/mfg_info.h>
#include <pebble/services/mfg_serials.h>
#include <pebble/services/notifications/notification_image.h>
#include <pebble/system/version.h>
#include <shell/system_app_ids.auto.h>

#ifdef CONFIG_SHELL
#include <pbl/shell/shell.h>
#endif

#define VERSION_REQUEST  0x00
#define VERSION_RESPONSE 0x01

#define VERSIONS_PLATFORM_NAME_SIZE 16

struct PBL_PACKED VersionsMessage {
  const uint8_t command;
  FirmwareMetadata running_fw_metadata;
  FirmwareMetadata recovery_fw_metadata;
  uint32_t boot_version;
  char hw_version[MFG_HW_VERSION_SIZE];
  char serial_number[MFG_SERIAL_NUMBER_SIZE];
  uint8_t device_address[6];
  ResourceVersion system_resources_version;
  char iso_locale[PBL_I18N_LOCALE_LEN];
  uint16_t lang_version;
  // Use this padding string for additional bit flags passed by
  // >= 2.X versions of the mobile applications.  ISO + locale
  // on 1.X mobile application versions.
  struct pbl_pp_capabilities capabilities;
  bool is_unfaithful;
  pbl_be16_t activity_insights_version;
  pbl_be16_t javascript_bytecode_version;
  //! What the watch is: the fields of a PebblePlatformInfo, and the platform's name. The length
  //! lets a reader skip what is added later.
  struct PBL_PACKED {
    uint8_t version;
    uint8_t length;
    uint8_t abi;
    uint8_t display_shape;
    pbl_be16_t display_width;
    pbl_be16_t display_height;
    uint32_t features;
    pbl_be16_t app_memory_kib;
    uint8_t display_color_depth;
    uint8_t reserved;
    char name[VERSIONS_PLATFORM_NAME_SIZE]; //!< Padded with zeros, not terminated if full
  } platform_info;
};

static_assert(sizeof(((struct VersionsMessage *)0)->platform_info) == 32, "");

static void fixup_string(char *str, unsigned int length) {
  if (memchr(str, 0, length) == nullptr) {
    memset(str, 0, length);
  }
}

static void prv_fixup_firmware_metadata(FirmwareMetadata *fw_metadata) {
  fw_metadata->version_timestamp = pbl_cpu_to_be32(fw_metadata->version_timestamp);
  fixup_string(fw_metadata->version_tag, sizeof(fw_metadata->version_tag));
  fixup_string(fw_metadata->version_short, sizeof(fw_metadata->version_short));
}

static void resource_version_to_network_endian(ResourceVersion *resources_version) {
  resources_version->crc = pbl_cpu_to_be32(resources_version->crc);
  resources_version->timestamp = pbl_cpu_to_be32(resources_version->timestamp);
}

static void prv_send_watch_versions(struct pbl_pp_session *session) {
  uint32_t boot_version = 0U;

  (void)boot_version_get(&boot_version);

  struct VersionsMessage versions_msg = {
    .command = VERSION_RESPONSE,
    .boot_version = pbl_cpu_to_be32(boot_version),
  };

  static_assert(sizeof(struct VersionsMessage) >=
                    126 /* pre-v1.5 version info */ +
                        24 /* v1.5 version info or later, added system_resources_version */,
                "");

  version_copy_running_fw_metadata(&versions_msg.running_fw_metadata);
  prv_fixup_firmware_metadata(&versions_msg.running_fw_metadata);

  version_copy_recovery_fw_metadata(&versions_msg.recovery_fw_metadata);
  prv_fixup_firmware_metadata(&versions_msg.recovery_fw_metadata);

  // Note: Don't worry about the null terminator if it doesn't fit, the other side should deal with
  // it.
  mfg_info_get_hw_version(versions_msg.hw_version, sizeof(versions_msg.hw_version));
  mfg_info_get_serialnumber(versions_msg.serial_number, sizeof(versions_msg.serial_number));

  strncpy(versions_msg.iso_locale, pbl_i18n_get_locale(), PBL_I18N_LOCALE_LEN - 1);
  versions_msg.iso_locale[PBL_I18N_LOCALE_LEN - 1] = '\0';
  versions_msg.lang_version = pbl_cpu_to_be16(pbl_i18n_get_version());
  PBL_LOG_DBG("Sending lang version: %d", versions_msg.lang_version);

  // Set the capabilities as zero, effectively saying that we don't support anything.
  versions_msg.capabilities.flags = 0;
  // Assign the individual bits for the capabilities that we support.
  versions_msg.capabilities.run_state_support = 1;
  versions_msg.capabilities.infinite_log_dumping_support = 1;
  versions_msg.capabilities.extended_music_service = 1;
  versions_msg.capabilities.extended_notification_service = 1;
  versions_msg.capabilities.lang_pack_support = 1;
  versions_msg.capabilities.app_message_8k_support = 1;
  versions_msg.capabilities.activity_insights_support = 1;
  versions_msg.capabilities.voice_api_support = 1;
  versions_msg.capabilities.unread_coredump_support = 1;
#ifdef APP_ID_SEND_TEXT
#if defined(CONFIG_SERVICE_SEND_TEXT_SERVICE) && defined(CONFIG_SERVICE_IMAGING_ENDPOINT)
  versions_msg.capabilities.chat_history_support = APP_ID_SEND_TEXT != INSTALL_ID_INVALID;
#endif
  versions_msg.capabilities.send_text_support = (APP_ID_SEND_TEXT != INSTALL_ID_INVALID) ? 1 : 0;
#endif
  versions_msg.capabilities.notification_filtering_support = 1;
#ifdef APP_ID_WEATHER
  versions_msg.capabilities.weather_app_support = (APP_ID_WEATHER != INSTALL_ID_INVALID) ? 1 : 0;
#endif
#ifdef APP_ID_REMINDERS
  versions_msg.capabilities.reminders_app_support =
      (APP_ID_REMINDERS != INSTALL_ID_INVALID) ? 1 : 0;
#endif
#ifdef APP_ID_WORKOUT
  versions_msg.capabilities.workout_app_support = (APP_ID_WORKOUT != INSTALL_ID_INVALID) ? 1 : 0;
#endif
  versions_msg.capabilities.continue_fw_install_across_disconnect_support = 1;
  versions_msg.capabilities.smooth_fw_install_progress_support = 1;
  versions_msg.capabilities.custom_vibe_pattern_support = 1;
  versions_msg.capabilities.blob_db_version_support = 1;
#ifdef CONFIG_SERVICE_WEATHER
  versions_msg.capabilities.weather_db_v4_support = 1;
  versions_msg.capabilities.weather_db_sized_records_support = 1;
#endif
  versions_msg.capabilities.unknown_attributes_support = 1;
  versions_msg.capabilities.notification_image_support = NOTIFICATION_IMAGE_SUPPORTED;
  versions_msg.capabilities.notification_window_state_support = 1;
#ifdef CONFIG_SERVICE_MIC_CAPTURE
  versions_msg.capabilities.app_permissions_support = 1;
#endif
#ifdef CONFIG_SERVICE_LANGUAGE_PACK
  versions_msg.capabilities.multiple_language_packs_support = 1;
#endif
  versions_msg.capabilities.time64_support = 1;
  bt_local_id_copy_address(versions_msg.device_address);

  versions_msg.system_resources_version = resource_get_system_version();
  resource_version_to_network_endian(&versions_msg.system_resources_version);

#ifdef CONFIG_SERVICE_BLOB_DB
  versions_msg.is_unfaithful = !blob_db_is_faithful();
#else
  versions_msg.is_unfaithful = true;
#endif
#ifdef CONFIG_SERVICE_ACTIVITY
  versions_msg.activity_insights_version = pbl_be16_make(activity_insights_settings_get_version());
#endif

  versions_msg.capabilities.platform_info_appended = 1;
  versions_msg.platform_info.version = PROCESS_PLATFORM_INFO_VERSION;
  versions_msg.platform_info.length = sizeof(versions_msg.platform_info);
  versions_msg.platform_info.abi = PROCESS_PLATFORM_ABI;
#ifdef CONFIG_PLATFORM_ROUND
  versions_msg.platform_info.display_shape = PLATFORM_DISPLAY_SHAPE_ROUND;
#else
  versions_msg.platform_info.display_shape = PLATFORM_DISPLAY_SHAPE_RECT;
#endif
  versions_msg.platform_info.display_width = pbl_be16_make(CONFIG_PLATFORM_DISPLAY_WIDTH);
  versions_msg.platform_info.display_height = pbl_be16_make(CONFIG_PLATFORM_DISPLAY_HEIGHT);
  versions_msg.platform_info.features = pbl_cpu_to_be32(platform_get_features());
  versions_msg.platform_info.app_memory_kib =
      pbl_be16_make(CONFIG_PLATFORM_MAX_APP_MEMORY_SIZE / 1024);
#ifdef CONFIG_PLATFORM_COLOR
  versions_msg.platform_info.display_color_depth = PLATFORM_DISPLAY_COLOR_DEPTH_64_COLORS;
#else
  versions_msg.platform_info.display_color_depth = PLATFORM_DISPLAY_COLOR_DEPTH_BW;
#endif
  strncpy(versions_msg.platform_info.name, CONFIG_PLATFORM_NAME, VERSIONS_PLATFORM_NAME_SIZE);

  pbl_pp_send(session, PBL_PP_ENDPOINT_SYSTEM_VERSION, (uint8_t *)&versions_msg,
              sizeof(versions_msg), PBL_PP_DEFAULT_TIMEOUT_MS);
}

void system_version_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t length) {
  switch (data[0]) {
    case VERSION_REQUEST: {
      prv_send_watch_versions(session);
      break;
    }
    default:
      PBL_LOG_ERR("Invalid message received. First byte is %u", data[0]);
      break;
  }
}

PBL_PP_ENDPOINT_DEFINE_MAIN(PBL_PP_ENDPOINT_SYSTEM_VERSION, system_version_protocol_msg_callback);

#ifdef CONFIG_SHELL
static int prv_cmd_version(const struct pbl_shell *sh, size_t argc, char **argv) {
#ifdef CONFIG_FIRMWARE_MFG
  pbl_shell_print(sh, "MANUFACTURING FW");
#endif

  bool (*fun_ptr[2])(
      FirmwareMetadata *) = {version_copy_running_fw_metadata, version_copy_recovery_fw_metadata};
  const char *label[2] = {"Running", "Recovery"};

  FirmwareMetadata fw_metadata;
  for (int i = 0; i < 2; ++i) {
    bool success = fun_ptr[i](&fw_metadata);
    if (success) {
      pbl_shell_print(sh, "%s FW:", label[i]);
      pbl_shell_print(sh, "  ts:%" PRIu32, fw_metadata.version_timestamp);
      pbl_shell_print(sh, "  tag:%s", fw_metadata.version_tag);
      pbl_shell_print(sh, "  short:%s", fw_metadata.version_short);
      pbl_shell_print(sh, "  recov:%u", fw_metadata.is_recovery_firmware);
      pbl_shell_print(sh, "  platform:%u", fw_metadata.hw_platform);

      if ((i == 0) && fw_metadata.is_dual_slot) {
        pbl_shell_print(sh, "  dual slot");
        if (!fw_metadata.is_recovery_firmware) {
          pbl_shell_print(sh, "  current slot:%s", fw_metadata.is_slot_0 ? "0" : "1");
        }
      }
    } else {
      pbl_shell_print(sh, "%s FW: no version info or lookup failed", label[i]);
    }
  }

  char build_id_string[64];
  version_copy_current_build_id_hex_string(build_id_string, sizeof(build_id_string));
  pbl_shell_print(sh, "Build Id:%s", build_id_string);

  char serial_number[MFG_SERIAL_NUMBER_SIZE + 1];
  mfg_info_get_serialnumber(serial_number, sizeof(serial_number));

  char hw_version[MFG_HW_VERSION_SIZE + 1];
  mfg_info_get_hw_version(hw_version, sizeof(hw_version));

#if defined(CONFIG_SOCINFO)
  uint8_t mcu_serial[32];
  int err = pbl_socinfo_get_unique_id(SOCINFO, mcu_serial, sizeof(mcu_serial));
  if (err != 0) {
    pbl_shell_print(sh, "MCU Serial: N/A (%d)", err);
  } else {
    char serial_str[sizeof(mcu_serial) * 2 + 1];
    byte_stream_to_hex_string(serial_str, sizeof(serial_str), mcu_serial,
                              pbl_socinfo_get_unique_id_size(SOCINFO), false);
    pbl_shell_print(sh, "MCU Serial: %s", serial_str);
  }
#else
  pbl_shell_print(sh, "MCU Serial: N/A");
#endif

  uint32_t boot_version = 0U;
  (void)boot_version_get(&boot_version);
  pbl_shell_print(sh, "Boot:0x%08" PRIx32, boot_version);
  pbl_shell_print(sh, "HW:%s", hw_version);
  pbl_shell_print(sh, "SN:%s", serial_number);

  ResourceVersion system_resources_version = resource_get_system_version();
  pbl_shell_print(sh, "System Resources:");
  pbl_shell_print(sh, "  CRC:0x%" PRIx32, system_resources_version.crc);
  pbl_shell_print(sh, "  Valid:%s", bool_to_str(system_resource_is_valid()));
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_pebble, version, nullptr, "Show firmware and hardware versions",
                     prv_cmd_version, 0, 0);
#endif
