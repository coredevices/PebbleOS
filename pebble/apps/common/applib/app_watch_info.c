/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>
#include <pbl/version.h>

#include <pebble/applib/app_watch_info.h>
#include <pebble/services/mfg_info.h>
#include <pebble/syscalls.h>
#include <pebble/system/version.h>

PBL_SYSCALL(WatchInfoColor, sys_watch_info_get_color) {
  return mfg_info_get_watch_color();
}

WatchInfoModel watch_info_get_model() {
  // Pull the model for pebble time steel from the factory set model color bits.
  switch (sys_watch_info_get_color()) {
    // Pebble Original Colors
    case WATCH_INFO_COLOR_BLACK:
    case WATCH_INFO_COLOR_WHITE:
    case WATCH_INFO_COLOR_RED:
    case WATCH_INFO_COLOR_ORANGE:
    case WATCH_INFO_COLOR_GRAY:
    case WATCH_INFO_COLOR_BLUE:
    case WATCH_INFO_COLOR_GREEN:
    case WATCH_INFO_COLOR_PINK:
      return WATCH_INFO_MODEL_PEBBLE_ORIGINAL;
    // Pebble Steel Colors
    case WATCH_INFO_COLOR_STAINLESS_STEEL:
    case WATCH_INFO_COLOR_MATTE_BLACK:
      return WATCH_INFO_MODEL_PEBBLE_STEEL;
    // Pebble Time Colors
    case WATCH_INFO_COLOR_TIME_WHITE:
    case WATCH_INFO_COLOR_TIME_BLACK:
    case WATCH_INFO_COLOR_TIME_RED:
      return WATCH_INFO_MODEL_PEBBLE_TIME;
    // Pebble Time Steel Colors
    case WATCH_INFO_COLOR_TIME_STEEL_SILVER:
    case WATCH_INFO_COLOR_TIME_STEEL_BLACK:
    case WATCH_INFO_COLOR_TIME_STEEL_GOLD:
      return WATCH_INFO_MODEL_PEBBLE_TIME_STEEL;
    case WATCH_INFO_COLOR_TIME_ROUND_BLACK_14:
    case WATCH_INFO_COLOR_TIME_ROUND_SILVER_14:
    case WATCH_INFO_COLOR_TIME_ROUND_ROSE_GOLD_14:
      return WATCH_INFO_MODEL_PEBBLE_TIME_ROUND_14;
    case WATCH_INFO_COLOR_TIME_ROUND_BLACK_20:
    case WATCH_INFO_COLOR_TIME_ROUND_SILVER_20:
      return WATCH_INFO_MODEL_PEBBLE_TIME_ROUND_20;
    case WATCH_INFO_COLOR_PEBBLE_2_HR_BLACK:
    case WATCH_INFO_COLOR_PEBBLE_2_HR_LIME:
    case WATCH_INFO_COLOR_PEBBLE_2_HR_FLAME:
    case WATCH_INFO_COLOR_PEBBLE_2_HR_WHITE:
    case WATCH_INFO_COLOR_PEBBLE_2_HR_AQUA:
      return WATCH_INFO_MODEL_PEBBLE_2_HR;
    case WATCH_INFO_COLOR_PEBBLE_2_SE_BLACK:
    case WATCH_INFO_COLOR_PEBBLE_2_SE_WHITE:
      return WATCH_INFO_MODEL_PEBBLE_2_SE;
    case WATCH_INFO_COLOR_PEBBLE_TIME_2_BLACK:
    case WATCH_INFO_COLOR_PEBBLE_TIME_2_SILVER:
    case WATCH_INFO_COLOR_PEBBLE_TIME_2_GOLD:
      return WATCH_INFO_MODEL_PEBBLE_TIME_2;
    case WATCH_INFO_COLOR_COREDEVICES_P2D_BLACK:
    case WATCH_INFO_COLOR_COREDEVICES_P2D_WHITE:
      return WATCH_INFO_MODEL_COREDEVICES_P2D;
    case WATCH_INFO_COLOR_COREDEVICES_PT2_BLACK_GREY:
    case WATCH_INFO_COLOR_COREDEVICES_PT2_BLACK_RED:
    case WATCH_INFO_COLOR_COREDEVICES_PT2_SILVER_BLUE:
    case WATCH_INFO_COLOR_COREDEVICES_PT2_SILVER_GREY:
      return WATCH_INFO_MODEL_COREDEVICES_PT2;
    case WATCH_INFO_COLOR_COREDEVICES_PR2_BLACK_20:
    case WATCH_INFO_COLOR_COREDEVICES_PR2_SILVER_14:
    case WATCH_INFO_COLOR_COREDEVICES_PR2_SILVER_20:
    case WATCH_INFO_COLOR_COREDEVICES_PR2_GOLD_14:
      return WATCH_INFO_MODEL_COREDEVICES_PR2;
    case WATCH_INFO_COLOR_UNKNOWN:
    case WATCH_INFO_COLOR__MAX:
      return WATCH_INFO_MODEL_UNKNOWN;
  }
  // Should never be reached
  return WATCH_INFO_MODEL_UNKNOWN;
}

WatchInfoVersion watch_info_get_firmware_version(void) {
  return (WatchInfoVersion){
    .major = PBL_VERSION_MAJOR,
    .minor = PBL_VERSION_MINOR,
    .patch = PBL_VERSION_PATCH
  };
}
