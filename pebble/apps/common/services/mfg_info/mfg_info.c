/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/drivers/haptics.h>

#include <pebble/services/mfg_info.h>
#include <pebble/services/mfg_serials.h>

void mfg_info_get_serialnumber(char *serial_number, size_t serial_number_size) {
  strncpy(serial_number, mfg_get_serial_number(), serial_number_size);
  if (serial_number_size > MFG_SERIAL_NUMBER_SIZE) {
    // FIXME: manually adding a null-terminator if there is space
    // strncpy should pad the end of strings with nulls if there is space, but
    // everywhere that seems to use OTP or registry strings seems to pad the end
    // with a null-term.
    // Note: making an assumption here that the serial number is always going to the
    // MFG_SERIAL_NUMBER_SIZE characters
    serial_number[MFG_SERIAL_NUMBER_SIZE] = '\0';
  }
}

void mfg_info_get_hw_version(char *hw_version, size_t hw_version_size) {
  strncpy(hw_version, mfg_get_hw_version(), hw_version_size);
  if (hw_version_size > MFG_HW_VERSION_SIZE) {
    // same assumption as in mfg_info_get_serialnumber
    hw_version[MFG_HW_VERSION_SIZE] = '\0';
  }
}

#define CURRENT_DATA_VERSION 0

#define HAPTICS_CALI_UNSET 0xFF

typedef struct {
  uint32_t data_version;

  uint32_t color;
  char model[MFG_INFO_MODEL_STRING_LENGTH]; //!< Null terminated model string
  uint8_t haptics_cali_legacy; //!< One byte haptics calibration, HAPTICS_CALI_UNSET if unset
  uint8_t reserved[3];         //!< Was padding, of unknown content
  uint8_t haptics_cali_len;    //!< Size of haptics_cali, HAPTICS_CALI_UNSET if unset
  uint8_t haptics_cali[PBL_HAPTICS_CALIBRATION_SIZE_MAX]; //!< Haptics calibration
} MfgData;

static void prv_update_struct(const MfgData *data) {
  if (pbl_flash_partition_erase(PART_MFG_INFO, 0U, PART_MFG_INFO_SIZE) != 0) {
    return;
  }
  (void)pbl_flash_partition_write(PART_MFG_INFO, 0U, data, sizeof(*data));
}

// The fallback data is returned along with a read error, which must not be written back
static int prv_read_struct(MfgData *data) {
  MfgData result;
  int ret;

  ret = pbl_flash_partition_read(PART_MFG_INFO, 0U, &result, sizeof(result));

  // Fallback data if not available
  if (ret != 0 || result.data_version != CURRENT_DATA_VERSION) {
    result.data_version = CURRENT_DATA_VERSION;
#if defined(CONFIG_MFG_INFO_COLOR_PR2_BLACK_20)
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_BLACK_20;
#elifdef CONFIG_MFG_INFO_COLOR_PR2_SILVER_14
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_SILVER_14;
#elifdef CONFIG_MFG_INFO_COLOR_PR2_SILVER_20
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_SILVER_20;
#elifdef CONFIG_MFG_INFO_COLOR_PR2_GOLD_14
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_GOLD_14;
#elifdef CONFIG_MFG_INFO_COLOR_PT2_BLACK_GREY
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_BLACK_GREY;
#elifdef CONFIG_MFG_INFO_COLOR_PT2_BLACK_RED
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_BLACK_RED;
#elifdef CONFIG_MFG_INFO_COLOR_PT2_SILVER_BLUE
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_SILVER_BLUE;
#elifdef CONFIG_MFG_INFO_COLOR_PT2_SILVER_GREY
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_SILVER_GREY;
#elifdef CONFIG_MFG_INFO_COLOR_P2D_BLACK
    result.color = WATCH_INFO_COLOR_COREDEVICES_P2D_BLACK;
#elifdef CONFIG_MFG_INFO_COLOR_P2D_WHITE
    result.color = WATCH_INFO_COLOR_COREDEVICES_P2D_WHITE;
#else
    result.color = WATCH_INFO_COLOR_UNKNOWN;
#endif
    strncpy(result.model, CONFIG_MFG_INFO_MODEL, sizeof(result.model));
    result.model[MFG_INFO_MODEL_STRING_LENGTH - 1] = '\0';
    result.haptics_cali_legacy = HAPTICS_CALI_UNSET;
    result.haptics_cali_len = HAPTICS_CALI_UNSET;
  }

  *data = result;

  return ret;
}

static MfgData prv_fetch_struct(void) {
  MfgData data;

  (void)prv_read_struct(&data);

  return data;
}

WatchInfoColor mfg_info_get_watch_color(void) {
  return prv_fetch_struct().color;
}

void mfg_info_set_watch_color(WatchInfoColor color) {
  MfgData data;

  if (prv_read_struct(&data) != 0) {
    return;
  }
  data.color = color;
  prv_update_struct(&data);
}

void mfg_info_get_model(char *buffer) {
  MfgData data = prv_fetch_struct();
  strcpy(buffer, data.model);
}

void mfg_info_set_model(const char *model) {
  MfgData data;

  if (prv_read_struct(&data) != 0) {
    return;
  }
  strncpy(data.model, model, sizeof(data.model));
  data.model[MFG_INFO_MODEL_STRING_LENGTH - 1] = '\0';
  prv_update_struct(&data);
}

size_t mfg_info_get_haptics_cali(uint8_t *cali) {
  MfgData data = prv_fetch_struct();

  if (data.haptics_cali_len != 0U && data.haptics_cali_len <= sizeof(data.haptics_cali)) {
    memcpy(cali, data.haptics_cali, data.haptics_cali_len);
    return data.haptics_cali_len;
  }

  // Units calibrated when the calibration was a single byte
  if (data.haptics_cali_legacy != HAPTICS_CALI_UNSET) {
    cali[0] = data.haptics_cali_legacy;
    return 1U;
  }

  return 0U;
}

void mfg_info_set_haptics_cali(const uint8_t *cali, size_t len) {
  MfgData data;

  if (prv_read_struct(&data) != 0) {
    return;
  }

  data.haptics_cali_legacy = HAPTICS_CALI_UNSET;
  data.haptics_cali_len = HAPTICS_CALI_UNSET;
  if (len != 0U && len <= sizeof(data.haptics_cali)) {
    data.haptics_cali_len = (uint8_t)len;
    memcpy(data.haptics_cali, cali, len);
    // Where the firmware that knew a single byte looks for it
    if (len == 1U) {
      data.haptics_cali_legacy = cali[0];
    }
  }

  prv_update_struct(&data);
}
