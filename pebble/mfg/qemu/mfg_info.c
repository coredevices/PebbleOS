/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>

#include <mfg/mfg_info.h>

#define CURRENT_DATA_VERSION 0

#define HAPTICS_CALI_UNSET 0xFF

typedef struct {
  uint32_t data_version;

  uint32_t color;
  char model[MFG_INFO_MODEL_STRING_LENGTH]; //!< Null terminated model string
  uint8_t haptics_cali; //!< One byte haptics calibration, HAPTICS_CALI_UNSET if unset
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
#if defined(CONFIG_QEMU_WATCH_COLOR_PR2_BLACK_20)
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_BLACK_20;
#elifdef CONFIG_QEMU_WATCH_COLOR_PR2_SILVER_14
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_SILVER_14;
#elifdef CONFIG_QEMU_WATCH_COLOR_PR2_SILVER_20
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_SILVER_20;
#elifdef CONFIG_QEMU_WATCH_COLOR_PR2_GOLD_14
    result.color = WATCH_INFO_COLOR_COREDEVICES_PR2_GOLD_14;
#elifdef CONFIG_QEMU_WATCH_COLOR_PT2_BLACK_GREY
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_BLACK_GREY;
#elifdef CONFIG_QEMU_WATCH_COLOR_PT2_BLACK_RED
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_BLACK_RED;
#elifdef CONFIG_QEMU_WATCH_COLOR_PT2_SILVER_BLUE
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_SILVER_BLUE;
#elifdef CONFIG_QEMU_WATCH_COLOR_PT2_SILVER_GREY
    result.color = WATCH_INFO_COLOR_COREDEVICES_PT2_SILVER_GREY;
#elifdef CONFIG_QEMU_WATCH_COLOR_P2D_BLACK
    result.color = WATCH_INFO_COLOR_COREDEVICES_P2D_BLACK;
#elifdef CONFIG_QEMU_WATCH_COLOR_P2D_WHITE
    result.color = WATCH_INFO_COLOR_COREDEVICES_P2D_WHITE;
#else
    result.color = WATCH_INFO_COLOR_UNKNOWN;
#endif
    strncpy(result.model, "qemu", sizeof(result.model));
    result.model[MFG_INFO_MODEL_STRING_LENGTH - 1] = '\0';
    result.haptics_cali = HAPTICS_CALI_UNSET;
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
  cali[0] = prv_fetch_struct().haptics_cali;

  return (cali[0] != HAPTICS_CALI_UNSET) ? 1U : 0U;
}

void mfg_info_set_haptics_cali(const uint8_t *cali, size_t len) {
  MfgData data = prv_fetch_struct();
  data.haptics_cali = (len == 1U) ? cali[0] : HAPTICS_CALI_UNSET;
  prv_update_struct(&data);
}

uint32_t mfg_info_get_rtc_freq(void) {
  return 0U;
}

void mfg_info_set_rtc_freq(uint32_t rtc_freq) {
  (void)rtc_freq;
}

void mfg_info_update_constant_data(void) {
}
