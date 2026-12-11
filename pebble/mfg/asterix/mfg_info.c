/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>

#include <mfg/mfg_info.h>

#define CURRENT_DATA_VERSION 0

#define HAPTICS_CALI_SIZE 3U

typedef struct {
  uint32_t data_version;

  uint32_t color;
  char model[MFG_INFO_MODEL_STRING_LENGTH]; //!< Null terminated model string
  uint8_t haptics_cali_len;                 //!< Size of haptics_cali, any other if unset
  uint8_t haptics_cali[HAPTICS_CALI_SIZE];  //!< Haptics calibration
} MfgData;

static void prv_update_struct(const MfgData *data) {
  pbl_flash_partition_erase(PART_MFG_INFO, 0U, PART_MFG_INFO_SIZE);
  pbl_flash_partition_write(PART_MFG_INFO, 0U, data, sizeof(*data));
}

static MfgData prv_fetch_struct(void) {
  MfgData result;

  pbl_flash_partition_read(PART_MFG_INFO, 0U, &result, sizeof(result));

  // Fallback data if not available
  if (result.data_version != CURRENT_DATA_VERSION) {
    result.data_version = CURRENT_DATA_VERSION;
    result.color = WATCH_INFO_COLOR_COREDEVICES_P2D_BLACK;
    strncpy(result.model, "asterix", sizeof(result.model));
    result.model[MFG_INFO_MODEL_STRING_LENGTH - 1] = '\0';
    result.haptics_cali_len = 0U;
  }

  return result;
}

WatchInfoColor mfg_info_get_watch_color(void) {
  return prv_fetch_struct().color;
}

void mfg_info_set_watch_color(WatchInfoColor color) {
  MfgData data = prv_fetch_struct();
  data.color = color;
  prv_update_struct(&data);
}

void mfg_info_get_model(char *buffer) {
  MfgData data = prv_fetch_struct();
  strcpy(buffer, data.model);
}

void mfg_info_set_model(const char *model) {
  MfgData data = prv_fetch_struct();
  strncpy(data.model, model, sizeof(data.model));
  data.model[MFG_INFO_MODEL_STRING_LENGTH - 1] = '\0';
  prv_update_struct(&data);
}

size_t mfg_info_get_haptics_cali(uint8_t *cali) {
  MfgData data = prv_fetch_struct();

  if (data.haptics_cali_len != HAPTICS_CALI_SIZE) {
    return 0U;
  }

  memcpy(cali, data.haptics_cali, HAPTICS_CALI_SIZE);

  return HAPTICS_CALI_SIZE;
}

void mfg_info_set_haptics_cali(const uint8_t *cali, size_t len) {
  MfgData data = prv_fetch_struct();

  if (len == HAPTICS_CALI_SIZE) {
    data.haptics_cali_len = HAPTICS_CALI_SIZE;
    memcpy(data.haptics_cali, cali, HAPTICS_CALI_SIZE);
  } else {
    data.haptics_cali_len = 0U;
  }

  prv_update_struct(&data);
}

uint32_t mfg_info_get_rtc_freq(void) {
  // Not implemented.
  return 0U;
}

void mfg_info_set_rtc_freq(uint32_t rtc_freq) {
  // Not implemented.
}

void mfg_info_update_constant_data(void) {
  // Not implemented
}
