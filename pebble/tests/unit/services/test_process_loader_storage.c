/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <pbl/crc/crc.h>
#include <pbl/fs/fs.h>
#include <pbl/util/math.h>
#include <pbl/util/memory_segment.h>

#include <pbl_test.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_loader.h>
#include <pebble/resource/resource.h>
#include <pebble/resource/resource_storage.h>
#include <pebble/services/process_management/app_file.h>
#include <pebble/services/process_management/app_storage.h>
#include <sys/stat.h>

// An image over 64 KiB, laid out the way the SDK lays one out: the header, then code and data,
// then the relocation table past load_size.
#define WIDE_LOAD_SIZE    0x12c00
#define WIDE_VIRTUAL_SIZE 0x18000
#define WIDE_ENTRY        0x84
#define WIDE_JUMP_TABLE   0x88
#define WIDE_RELOC_SLOT   0x10010
#define WIDE_RELOC_VALUE  0x17f00

#define BIG_TIME_FIXTURE "app_registry/big_time"

// Larger than any image here, so the tests reach the loader's own checks
#define RAM_SIZE (160 * 1024)

static uint8_t s_image[RAM_SIZE];
static size_t s_image_len;
static size_t s_read_offset;
static char s_opened_name[APP_FILENAME_MAX_LENGTH];
// The loader splits the segment on max_align_t boundaries, so the RAM starts on one
alignas(max_align_t) static uint8_t s_ram[RAM_SIZE];

// Fakes
////////////////////////////////////

int pbl_fs_open(struct pbl_fs_file *file, const char *path, uint32_t flags) {
  s_read_offset = 0;
  snprintf(s_opened_name, sizeof(s_opened_name), "%s", path);
  return 0;
}

ssize_t pbl_fs_read(struct pbl_fs_file *file, void *buf, size_t len) {
  len = PBL_MIN(len, s_image_len - s_read_offset);
  memcpy(buf, &s_image[s_read_offset], len);
  s_read_offset += len;
  return (ssize_t)len;
}

off_t pbl_fs_seek(struct pbl_fs_file *file, off_t offset, int whence) {
  if ((whence != PBL_FS_SEEK_SET) || (offset < 0) || ((size_t)offset > s_image_len)) {
    return -EINVAL;
  }
  s_read_offset = (size_t)offset;
  return offset;
}

int pbl_fs_close(struct pbl_fs_file *file) {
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

size_t resource_load_byte_range_system(ResAppNum app_num, uint32_t resource_id,
                                       uint32_t start_offset, uint8_t *data, size_t num_bytes) {
  if (start_offset > s_image_len) {
    return 0;
  }
  const size_t len = PBL_MIN(num_bytes, s_image_len - start_offset);
  memcpy(data, &s_image[start_offset], len);
  return len;
}

// Helpers
////////////////////////////////////

static PebbleProcessInfo *prv_header(void) {
  return (PebbleProcessInfo *)s_image;
}

static void prv_set_crc(void) {
  PebbleProcessInfo *info = prv_header();
  const uint32_t load_size = process_info_get_load_size(info);
  info->crc = pbl_crc32_legacy(&s_image[PROCESS_INFO_CRC_START_OFFSET],
                               load_size - PROCESS_INFO_CRC_START_OFFSET);
}

static void prv_build_wide_image(void) {
  memset(s_image, 0, sizeof(s_image));
  PebbleProcessInfo *info = prv_header();
  *info = (PebbleProcessInfo){
    .header = "PBLAPP",
    .struct_version = {0x10, 0x01},
    .sdk_version = {PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR, PROCESS_INFO_CURRENT_SDK_VERSION_MINOR},
    .load_size = WIDE_LOAD_SIZE & 0xffff,
    .load_size_hi = WIDE_LOAD_SIZE >> 16,
    .offset = WIDE_ENTRY,
    .sym_table_addr = WIDE_JUMP_TABLE,
    .num_reloc_entries = 1,
    .virtual_size = WIDE_VIRTUAL_SIZE & 0xffff,
    .virtual_size_hi = WIDE_VIRTUAL_SIZE >> 16,
  };

  // The one relocated pointer sits past 64 KiB and points further past it
  const uint32_t app_relative_value = WIDE_RELOC_VALUE;
  memcpy(&s_image[WIDE_RELOC_SLOT], &app_relative_value, sizeof(app_relative_value));

  const uint32_t reloc_entry = WIDE_RELOC_SLOT;
  memcpy(&s_image[WIDE_LOAD_SIZE], &reloc_entry, sizeof(reloc_entry));
  s_image_len = WIDE_LOAD_SIZE + sizeof(reloc_entry);

  prv_set_crc();
}

//! Where the build ID note and the platform info sit in an image
#define BUILD_ID_NOTE_OFFSET 0x84
#define PLATFORM_INFO_OFFSET 0xa8

static void prv_set_build_id(const uint8_t *build_id) {
  ElfExternalNote *note = (ElfExternalNote *)&s_image[BUILD_ID_NOTE_OFFSET];
  note->name_length = BUILD_ID_NAME_EXPECTED_LEN;
  note->data_length = BUILD_ID_EXPECTED_LEN;
  note->type = 3;
  memcpy(note->data, "GNU", BUILD_ID_NAME_EXPECTED_LEN);
  memcpy(note->data + BUILD_ID_NAME_EXPECTED_LEN, build_id, BUILD_ID_EXPECTED_LEN);
}

static const PebblePlatformInfo s_platform_info = {
  .version = PROCESS_PLATFORM_INFO_VERSION,
  .length = sizeof(PebblePlatformInfo),
  .abi = PLATFORM_ABI_ARMV7M,
  .display_shape = PLATFORM_DISPLAY_SHAPE_RECT,
  .display_width = 200,
  .display_height = 228,
  .features = PLATFORM_FEATURE_MICROPHONE | PLATFORM_FEATURE_TOUCH,
  .app_memory_kib = 128,
  .display_color_depth = PLATFORM_DISPLAY_COLOR_DEPTH_64_COLORS,
};

//! A wide image with a build ID and a platform info
static void prv_build_image_with_platform_info(const PebblePlatformInfo *platform_info) {
  const uint8_t build_id[BUILD_ID_EXPECTED_LEN] = {};
  prv_build_wide_image();
  prv_set_build_id(build_id);
  prv_header()->flags |= PROCESS_INFO_HAS_PLATFORM_INFO;
  memcpy(&s_image[PLATFORM_INFO_OFFSET], platform_info, sizeof(*platform_info));
}

static void prv_load_fixture(const char *name) {
  char path[256];
  snprintf(path, sizeof(path), "%s/%s", PBL_TEST_FIXTURE_PATH, name);
  struct stat st;
  pbl_test_assert(stat(path, &st) == 0);
  pbl_test_assert((size_t)st.st_size <= sizeof(s_image));

  FILE *file = fopen(path, "rb");
  pbl_test_assert(file);
  memset(s_image, 0, sizeof(s_image));
  s_image_len = fread(s_image, 1, st.st_size, file);
  fclose(file);
  pbl_test_assert_eq(s_image_len, st.st_size);
}

static void *prv_load_from_resource(PebbleProcessMdResource *md,
                                    struct pbl_memory_segment *segment) {
  process_metadata_init_with_resource_header(md, prv_header(), 1, PebbleTask_App);
  *segment = (struct pbl_memory_segment){s_ram, s_ram + sizeof(s_ram)};
  return process_loader_load(&md->common, PebbleTask_App, segment);
}

static void *prv_load_from_flash(PebbleProcessMdFlash *md, struct pbl_memory_segment *segment) {
  process_metadata_init_with_flash_header(md, prv_header(), 1, PebbleTask_App, nullptr, nullptr);
  *segment = (struct pbl_memory_segment){s_ram, s_ram + sizeof(s_ram)};
  return process_loader_load(&md->common, PebbleTask_App, segment);
}

// Tests
////////////////////////////////////

PBL_TEST_SETUP(process_loader_storage) {
  memset(s_ram, 0, sizeof(s_ram));
  s_image_len = 0;
  s_read_offset = 0;
}

PBL_TEST_TEARDOWN(process_loader_storage) {
}

PBL_TEST(process_loader_storage, app_info_accepts_an_image_over_64k) {
  prv_build_wide_image();

  PebbleProcessInfo info;
  const AppStorageGetAppInfoResult result =
      app_storage_get_process_info(&info, nullptr, nullptr, 1, PebbleTask_App);

  pbl_test_assert_eq(result, GET_APP_INFO_SUCCESS);
  pbl_test_assert_eq(process_info_get_virtual_size(&info), WIDE_VIRTUAL_SIZE);
}

PBL_TEST(process_loader_storage, loads_an_image_over_64k) {
  prv_build_wide_image();

  PebbleProcessMdResource md;
  struct pbl_memory_segment segment;
  void *entry = prv_load_from_resource(&md, &segment);

  pbl_test_assert_ptr_eq(entry, (void *)((uintptr_t)&s_ram[WIDE_ENTRY] | 1));

  uint32_t relocated;
  memcpy(&relocated, &s_ram[WIDE_RELOC_SLOT], sizeof(relocated));
  pbl_test_assert_eq(relocated, (uint32_t)(uintptr_t)&s_ram[WIDE_RELOC_VALUE]);

  // The relocation table sat over the start of .bss and has to be zero again
  uint32_t reloc_slot;
  memcpy(&reloc_slot, &s_ram[WIDE_LOAD_SIZE], sizeof(reloc_slot));
  pbl_test_assert_eq(reloc_slot, 0);

  // The heap starts past the whole static size, not past its low 16 bits
  pbl_test_assert_ptr_eq(segment.start, &s_ram[WIDE_VIRTUAL_SIZE]);
}

PBL_TEST(process_loader_storage, loads_an_image_over_64k_from_flash) {
  prv_build_wide_image();

  PebbleProcessMdFlash md;
  struct pbl_memory_segment segment;
  void *entry = prv_load_from_flash(&md, &segment);

  pbl_test_assert_ptr_eq(entry, (void *)((uintptr_t)&s_ram[WIDE_ENTRY] | 1));
  pbl_test_assert_ptr_eq(segment.start, &s_ram[WIDE_VIRTUAL_SIZE]);
}

PBL_TEST(process_loader_storage, refuses_a_virtual_size_past_the_segment) {
  prv_build_wide_image();
  prv_header()->virtual_size_hi = 0x03;
  prv_set_crc();

  PebbleProcessMdResource md;
  struct pbl_memory_segment segment;
  void *entry = prv_load_from_resource(&md, &segment);

  pbl_test_assert_ptr_eq(entry, nullptr);
}

PBL_TEST(process_loader_storage, loads_an_existing_sdk_app) {
  // Built long before struct version 0x10.0x01. Its CRC starts at 0x82 and its code at 0x84.
  prv_load_fixture(BIG_TIME_FIXTURE);
  pbl_test_assert_eq(prv_header()->struct_version.minor, 0x00);

  PebbleProcessMdResource md;
  struct pbl_memory_segment segment;
  void *entry = prv_load_from_resource(&md, &segment);

  pbl_test_assert(entry != nullptr);
  // The heap starts on the first boundary at or past the static size
  const uint8_t *heap_start = segment.start;
  pbl_test_assert(heap_start >= &s_ram[prv_header()->virtual_size]);
  pbl_test_assert(heap_start < &s_ram[prv_header()->virtual_size + alignof(max_align_t)]);
}

PBL_TEST(process_loader_storage, ignores_the_high_bytes_in_a_0x10_00_image) {
  // Only 0x10.0x01 headers carry sizes at 0x82 and 0x83. The CRC still covers the two bytes.
  prv_load_fixture(BIG_TIME_FIXTURE);
  prv_header()->load_size_hi = 0xaa;
  prv_header()->virtual_size_hi = 0x55;
  prv_set_crc();

  PebbleProcessMdResource md;
  struct pbl_memory_segment segment;
  void *entry = prv_load_from_resource(&md, &segment);

  pbl_test_assert(entry != nullptr);
  pbl_test_assert((uint8_t *)segment.start < &s_ram[0x10000]);
}

PBL_TEST(process_loader_storage, loads_legacy_app_and_worker_from_flash) {
  prv_load_fixture(BIG_TIME_FIXTURE);
  const PebbleTask tasks[] = {PebbleTask_App, PebbleTask_Worker};
  for (size_t i = 0; i < sizeof(tasks) / sizeof(tasks[0]); ++i) {
    const PebbleTask task = tasks[i];
    PebbleProcessMdFlash md;
    process_metadata_init_with_flash_header(&md, prv_header(), 1, task, nullptr, nullptr);
    struct pbl_memory_segment segment = {s_ram, s_ram + sizeof(s_ram)};
    pbl_test_assert(process_loader_load(&md.common, task, &segment) != nullptr);
    char expected_name[APP_FILENAME_MAX_LENGTH];
    app_storage_get_file_name(expected_name, sizeof(expected_name), 1, task);
    pbl_test_assert_str_eq(s_opened_name, expected_name);
  }
}

PBL_TEST(process_loader_storage, accepts_legacy_entry_at_0x82) {
  prv_load_fixture(BIG_TIME_FIXTURE);
  prv_header()->offset = 0x82;
  s_image[0x82] = 0x70; // bx lr
  s_image[0x83] = 0x47;
  prv_set_crc();
  PebbleProcessMdFlash md;
  struct pbl_memory_segment segment;
  pbl_test_assert(prv_load_from_flash(&md, &segment) != nullptr);
}

PBL_TEST(process_loader_storage, accepts_legacy_relocation_at_0x82) {
  prv_load_fixture(BIG_TIME_FIXTURE);
  const uint32_t value = 0x100;
  memcpy(&s_image[0x82], &value, sizeof(value));
  const uint32_t slot = 0x82;
  const uint32_t load_size = process_info_get_load_size(prv_header());
  memcpy(&s_image[load_size], &slot, sizeof(slot));
  prv_header()->num_reloc_entries = 1;
  s_image_len = load_size + sizeof(slot);
  prv_set_crc();
  PebbleProcessMdFlash md;
  struct pbl_memory_segment segment;
  pbl_test_assert(prv_load_from_flash(&md, &segment) != nullptr);
  uint32_t relocated;
  memcpy(&relocated, &s_ram[0x82], sizeof(relocated));
  pbl_test_assert_eq(relocated, (uint32_t)(uintptr_t)&s_ram[value]);
}

PBL_TEST(process_loader_storage, refuses_entry_in_wide_header) {
  prv_build_wide_image();
  prv_header()->offset = 0x82;
  PebbleProcessMdFlash md;
  struct pbl_memory_segment segment;
  pbl_test_assert_ptr_eq(prv_load_from_flash(&md, &segment), nullptr);
}

PBL_TEST(process_loader_storage, refuses_relocation_in_wide_header) {
  prv_build_wide_image();
  const uint32_t slot = 0x82;
  memcpy(&s_image[WIDE_LOAD_SIZE], &slot, sizeof(slot));
  PebbleProcessMdFlash md;
  struct pbl_memory_segment segment;
  pbl_test_assert_ptr_eq(prv_load_from_flash(&md, &segment), nullptr);
}

PBL_TEST(process_loader_storage, loads_small_image_with_large_bss) {
  prv_load_fixture(BIG_TIME_FIXTURE);
  prv_header()->struct_version = (Version){0x10, 0x01};
  prv_header()->load_size_hi = 0;
  prv_header()->virtual_size = WIDE_VIRTUAL_SIZE & 0xffff;
  prv_header()->virtual_size_hi = WIDE_VIRTUAL_SIZE >> 16;
  prv_set_crc();
  PebbleProcessMdFlash md;
  struct pbl_memory_segment segment;
  pbl_test_assert(prv_load_from_flash(&md, &segment) != nullptr);
  pbl_test_assert_ptr_eq(segment.start, &s_ram[WIDE_VIRTUAL_SIZE]);
}

PBL_TEST(process_loader_storage, reads_build_id_for_both_header_versions) {
  const uint8_t expected[BUILD_ID_EXPECTED_LEN] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
  };
  for (uint8_t minor = 0; minor <= 1; ++minor) {
    prv_build_wide_image();
    prv_header()->struct_version.minor = minor;
    prv_set_build_id(expected);
    uint8_t actual[BUILD_ID_EXPECTED_LEN];
    PebbleProcessInfo info;
    pbl_test_assert_eq(app_storage_get_process_info(&info, actual, nullptr, 1, PebbleTask_App),
                       GET_APP_INFO_SUCCESS);
    pbl_test_assert_eq(memcmp(actual, expected, sizeof(expected)), 0);
  }
}

PBL_TEST(process_loader_storage, reads_platform_info) {
  prv_build_image_with_platform_info(&s_platform_info);

  PebbleProcessInfo info;
  PebblePlatformInfo platform_info;
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App),
      GET_APP_INFO_SUCCESS);
  pbl_test_assert_mem_eq(&platform_info, &s_platform_info, sizeof(platform_info));

  PebbleProcessMdFlash md;
  process_metadata_init_with_flash_header(&md, &info, 1, PebbleTask_App, nullptr, &platform_info);
  const PebblePlatformInfo *md_platform_info = process_metadata_get_platform_info(&md.common);
  pbl_test_assert(md_platform_info != nullptr);
  pbl_test_assert_eq(md_platform_info->display_width, 200);
  pbl_test_assert_eq(md_platform_info->display_height, 228);
}

PBL_TEST(process_loader_storage, refuses_another_abi) {
  PebblePlatformInfo other = s_platform_info;
  other.abi = PROCESS_PLATFORM_ABI + 1;
  prv_build_image_with_platform_info(&other);

  PebbleProcessInfo info;
  PebblePlatformInfo platform_info;
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App),
      GET_APP_INFO_INCOMPATIBLE_ABI);
}

PBL_TEST(process_loader_storage, reads_longer_platform_info) {
  // A later SDK may add fields at the end
  PebblePlatformInfo longer = s_platform_info;
  longer.length = sizeof(PebblePlatformInfo) + 8;
  prv_build_image_with_platform_info(&longer);

  PebbleProcessInfo info;
  PebblePlatformInfo platform_info;
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App),
      GET_APP_INFO_SUCCESS);
  pbl_test_assert_eq(platform_info.version, PROCESS_PLATFORM_INFO_VERSION);
  pbl_test_assert_eq(platform_info.display_width, 200);
}

static void prv_assert_no_platform_info(void) {
  PebbleProcessInfo info;
  PebblePlatformInfo platform_info;
  memset(&platform_info, 0xff, sizeof(platform_info));
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App),
      GET_APP_INFO_SUCCESS);
  pbl_test_assert_eq(platform_info.version, 0);

  PebbleProcessMdFlash md;
  process_metadata_init_with_flash_header(&md, &info, 1, PebbleTask_App, nullptr, &platform_info);
  pbl_test_assert(process_metadata_get_platform_info(&md.common) == nullptr);
}

PBL_TEST(process_loader_storage, no_platform_info_without_flag) {
  prv_build_image_with_platform_info(&s_platform_info);
  prv_header()->flags &= ~PROCESS_INFO_HAS_PLATFORM_INFO;
  prv_assert_no_platform_info();
}

//! A binary that says it has a platform info this firmware cannot read is not taken: what it
//! is compiled for is in there
static void prv_assert_refused(void) {
  PebbleProcessInfo info;
  PebblePlatformInfo platform_info;
  memset(&platform_info, 0xff, sizeof(platform_info));
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App),
      GET_APP_INFO_COULD_NOT_READ_FORMAT);
  pbl_test_assert_eq(platform_info.version, 0);
}

PBL_TEST(process_loader_storage, refuses_platform_info_without_build_id) {
  prv_build_image_with_platform_info(&s_platform_info);
  memset(&s_image[BUILD_ID_NOTE_OFFSET], 0, BUILD_ID_TOTAL_EXPECTED_LEN);
  prv_assert_refused();
}

//! A binary for every display of a class: no display size, and the features it needs
static PebblePlatformInfo prv_flexible_platform_info(uint32_t features) {
  PebblePlatformInfo platform_info = s_platform_info;
  platform_info.display_width = 0;
  platform_info.display_height = 0;
  platform_info.features = features;
  platform_info.app_memory_kib = 64;
  platform_info.flags = PROCESS_PLATFORM_INFO_FLAG_FLEXIBLE;
  return platform_info;
}

PBL_TEST(process_loader_storage, reads_flexible_platform_info) {
  const PebblePlatformInfo flexible = prv_flexible_platform_info(PLATFORM_FEATURE_MICROPHONE);
  prv_build_image_with_platform_info(&flexible);

  PebbleProcessInfo info;
  PebblePlatformInfo platform_info;
  pbl_test_assert_eq(
      app_storage_get_process_info(&info, nullptr, &platform_info, 1, PebbleTask_App),
      GET_APP_INFO_SUCCESS);
  pbl_test_assert_mem_eq(&platform_info, &flexible, sizeof(platform_info));
}

PBL_TEST(process_loader_storage, refuses_platform_info_it_cannot_read) {
  PebblePlatformInfo platform_info = s_platform_info;
  platform_info.version = PROCESS_PLATFORM_INFO_VERSION + 1;
  prv_build_image_with_platform_info(&platform_info);
  prv_assert_refused();

  platform_info = s_platform_info;
  platform_info.length = sizeof(PebblePlatformInfo) - 1;
  prv_build_image_with_platform_info(&platform_info);
  prv_assert_refused();

  platform_info = s_platform_info;
  platform_info.display_width = 0;
  prv_build_image_with_platform_info(&platform_info);
  prv_assert_refused();
}

PBL_TEST(process_loader_storage, platform_info_layout) {
  pbl_test_assert_eq(sizeof(PebblePlatformInfo), 16);
  pbl_test_assert_eq(
      sizeof(PebbleProcessInfo) + sizeof(PebbleProcessInfo) % 4 + BUILD_ID_TOTAL_EXPECTED_LEN,
      PLATFORM_INFO_OFFSET);
}

PBL_TEST(process_loader_storage, no_platform_info_for_other_storage) {
  prv_build_wide_image();
  PebbleProcessMdResource md;
  process_metadata_init_with_resource_header(&md, prv_header(), 1, PebbleTask_App);
  pbl_test_assert(process_metadata_get_platform_info(&md.common) == nullptr);
}
