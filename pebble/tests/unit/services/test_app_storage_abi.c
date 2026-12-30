/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Built once as a firmware of each ABI: which binaries each takes.

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/util/build_id.h>
#include <pbl/util/math.h>

#include <pbl_test.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/resource/resource_storage.h>
#include <pebble/services/process_management/app_file.h>
#include <pebble/services/process_management/app_storage.h>

//! Where the build ID note and the platform info sit in an image
#define BUILD_ID_NOTE_OFFSET 0x84
#define PLATFORM_INFO_OFFSET 0xa8

static uint8_t s_image[PLATFORM_INFO_OFFSET + sizeof(PebblePlatformInfo)];
static size_t s_read_offset;
//! How much of the image the file holds
static size_t s_file_size;
static int s_opened;
static int s_closed;

// Fakes
////////////////////////////////////

int pbl_fs_open(struct pbl_fs_file *file, const char *path, uint32_t flags) {
  s_read_offset = 0;
  s_opened++;
  return 0;
}

ssize_t pbl_fs_read(struct pbl_fs_file *file, void *buf, size_t len) {
  len = PBL_MIN(len, s_file_size - s_read_offset);
  memcpy(buf, &s_image[s_read_offset], len);
  s_read_offset += len;
  return (ssize_t)len;
}

int pbl_fs_close(struct pbl_fs_file *file) {
  s_closed++;
  return 0;
}

int pbl_fs_unlink(const char *path) {
  return 0;
}

void app_file_path_make(char *restrict buffer, size_t buffer_len, AppInstallId app_id,
                        const char *restrict suffix, size_t suffix_len) {
  snprintf(buffer, buffer_len, "/@%08" PRIx32 "/%s", (uint32_t)app_id, suffix);
}

void resource_storage_clear(ResAppNum app_num) {
}

bool resource_storage_check(ResAppNum app_num, uint32_t resource_id,
                            const ResourceVersion *expected_version) {
  return true;
}

// Helpers
////////////////////////////////////

// The ABI of the firmware this is built as is TEST_FIRMWARE_ABI, which the build gives: not what
// the code under test makes of its configuration.
_Static_assert(PROCESS_PLATFORM_ABI == TEST_FIRMWARE_ABI, "the firmware is of another ABI");
_Static_assert(PLATFORM_ABI_ARMV7M == 1 && PLATFORM_ABI_UNASSIGNED == 255, "the ABIs' numbers");
#define OTHER_ABI ((TEST_FIRMWARE_ABI == 1) ? 255 : 1)

//! An image as the SDK lays one out, with a build ID
static void prv_build_image(void) {
  memset(s_image, 0, sizeof(s_image));
  s_file_size = sizeof(s_image);
  *(PebbleProcessInfo *)s_image = (PebbleProcessInfo){
    .header = "PBLAPP",
    .struct_version = {0x10, 0x01},
    .sdk_version = {PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR, PROCESS_INFO_CURRENT_SDK_VERSION_MINOR},
  };
  ElfExternalNote *note = (ElfExternalNote *)&s_image[BUILD_ID_NOTE_OFFSET];
  note->name_length = BUILD_ID_NAME_EXPECTED_LEN;
  note->data_length = BUILD_ID_EXPECTED_LEN;
  note->type = 3;
  memcpy(note->data, "GNU", BUILD_ID_NAME_EXPECTED_LEN);
}

static void prv_set_abi(uint8_t abi) {
  const PebblePlatformInfo platform_info = {
    .version = PROCESS_PLATFORM_INFO_VERSION,
    .length = sizeof(PebblePlatformInfo),
    .abi = abi,
    .flags = PROCESS_PLATFORM_INFO_FLAG_FLEXIBLE,
  };
  memcpy(&s_image[PLATFORM_INFO_OFFSET], &platform_info, sizeof(platform_info));
  ((PebbleProcessInfo *)s_image)->flags |= PROCESS_INFO_HAS_PLATFORM_INFO;
}

//! Whatever the caller asks for besides, the answer has to be the same
static void prv_assert_result(AppStorageGetAppInfoResult expected) {
  PebbleProcessInfo info;
  uint8_t build_id[BUILD_ID_EXPECTED_LEN];
  PebblePlatformInfo platform_info;
  pbl_test_assert_eq(app_storage_get_process_info(&info, nullptr, nullptr, 1, PebbleTask_App),
                     expected);
  pbl_test_assert_eq(app_storage_get_process_info(&info, build_id, nullptr, 1, PebbleTask_App),
                     expected);
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App), expected);
  memset(&platform_info, 0xa5, sizeof(platform_info));
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, build_id, &platform_info, 1, PebbleTask_App), expected);
  pbl_test_assert_eq(s_opened, s_closed);
  // What it read is what it gives
  if (expected == GET_APP_INFO_SUCCESS) {
    pbl_test_assert(memcmp(info.header, "PBLAPP", 6) == 0);
    // A platform info it did not take is given as none
    pbl_test_assert((platform_info.version == 0) || (platform_info.abi == TEST_FIRMWARE_ABI));
  }
}

// Tests
////////////////////////////////////

PBL_TEST(app_storage_abi, takes_its_own_abi) {
  prv_build_image();
  prv_set_abi(TEST_FIRMWARE_ABI);
  prv_assert_result(GET_APP_INFO_SUCCESS);
}

PBL_TEST(app_storage_abi, refuses_another_abi) {
  prv_build_image();
  prv_set_abi(OTHER_ABI);
  prv_assert_result(GET_APP_INFO_INCOMPATIBLE_ABI);
}

PBL_TEST(app_storage_abi, a_binary_without_platform_info_is_armv7m) {
  const AppStorageGetAppInfoResult expected =
      (TEST_FIRMWARE_ABI == 1) ? GET_APP_INFO_SUCCESS : GET_APP_INFO_INCOMPATIBLE_ABI;
  // Built before there was a platform info, or for a frozen platform
  prv_build_image();
  prv_assert_result(expected);

  // What sits where the platform info would be is not one without the flag
  prv_set_abi(OTHER_ABI);
  ((PebbleProcessInfo *)s_image)->flags &= ~PROCESS_INFO_HAS_PLATFORM_INFO;
  prv_assert_result(expected);
}

PBL_TEST(app_storage_abi, refuses_a_platform_info_it_cannot_read) {
  // Of a version it does not know, whatever ABI it says
  for (int i = 0; i < 2; i++) {
    prv_build_image();
    prv_set_abi((i == 0) ? TEST_FIRMWARE_ABI : OTHER_ABI);
    ((PebblePlatformInfo *)&s_image[PLATFORM_INFO_OFFSET])->version++;
    prv_assert_result(GET_APP_INFO_COULD_NOT_READ_FORMAT);
  }

  // Cut short
  prv_build_image();
  prv_set_abi(TEST_FIRMWARE_ABI);
  s_file_size = sizeof(s_image) - 1;
  prv_assert_result(GET_APP_INFO_COULD_NOT_READ_FORMAT);

  // Without the build ID it follows
  prv_build_image();
  prv_set_abi(TEST_FIRMWARE_ABI);
  memset(&s_image[BUILD_ID_NOTE_OFFSET], 0, BUILD_ID_TOTAL_EXPECTED_LEN);
  prv_assert_result(GET_APP_INFO_COULD_NOT_READ_FORMAT);
}
