/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/dis.h>

#include <pebble/process_management/pebble_process_info.h>
#include <pebble/services/bluetooth/dis.h>
#include <pebble/services/mfg_info.h>
#include <pebble/services/mfg_serials.h>
#include <pebble/system/version.h>

static_assert(PBL_BT_DIS_MODEL_NUMBER_LEN >= MFG_HW_VERSION_SIZE + 1, "Size mismatch");
static_assert(PBL_BT_DIS_MANUFACTURER_LEN >= sizeof(CONFIG_SERVICE_BLUETOOTH_VENDOR_NAME),
              "Size mismatch");
static_assert(PBL_BT_DIS_SERIAL_NUMBER_LEN >= MFG_SERIAL_NUMBER_SIZE + 1, "Size mismatch");
static_assert(PBL_BT_DIS_FW_REVISION_LEN >= sizeof(TINTIN_METADATA.version_tag), "Size mismatch");

static void prv_set_model_number(struct pbl_bt_dis_info *info) {
  mfg_info_get_hw_version(info->model_number, PBL_BT_DIS_MODEL_NUMBER_LEN);
}

static void prv_set_manufacturer_name(struct pbl_bt_dis_info *info) {
  strncpy(info->manufacturer, CONFIG_SERVICE_BLUETOOTH_VENDOR_NAME, PBL_BT_DIS_MANUFACTURER_LEN);
}

static void prv_set_serial_number(struct pbl_bt_dis_info *info) {
  mfg_info_get_serialnumber(info->serial_number, PBL_BT_DIS_SERIAL_NUMBER_LEN);
}

static void prv_set_firmware_revision(struct pbl_bt_dis_info *info) {
  strncpy(info->fw_revision, (char *)TINTIN_METADATA.version_tag, PBL_BT_DIS_FW_REVISION_LEN);
}

static void prv_set_software_revision(struct pbl_bt_dis_info *info) {
  // Fmt: xx.xx\0
  char sdk_version[PBL_BT_DIS_SW_REVISION_LEN];
  snprintf(sdk_version, PBL_BT_DIS_SW_REVISION_LEN, "%2u.%02u",
           PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR, PROCESS_INFO_CURRENT_SDK_VERSION_MINOR);
  strncpy(info->sw_revision, sdk_version, PBL_BT_DIS_SW_REVISION_LEN);
}

void bt_dis_init(void) {
  static struct pbl_bt_dis_info s_info;

  prv_set_model_number(&s_info);
  prv_set_manufacturer_name(&s_info);
  prv_set_serial_number(&s_info);
  prv_set_firmware_revision(&s_info);
  prv_set_software_revision(&s_info);

  pbl_bt_dis_set_info(&s_info);
}
