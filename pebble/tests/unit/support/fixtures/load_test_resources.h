/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl_test.h>
#include <pebble/resource/resource.h>
#include <resource/resource_version.auto.h>
#include <pbl/fs/fs.h>
#include <pbl/board/partitions.h>

#include <string.h>
#include <stdio.h>
#include <sys/stat.h>

#include <fake_pfs.h>
#include <fake_spi_flash.h>

#define RESOURCES_FIXTURE_PATH "resources"
#define APP_RESOURCES_FIXTURE_NAME "app_resources.pbpack"
#define PUG_FIXTURE_NAME "pug.pbpack"
#define FRENCH_FIXTURE_NAME "fr_FR.pbpack"
#define CHINESE_FIXTURE_NAME "zh_CN.pbpack"

#define SYSTEM_RESOURCES_FIXTURE_NAME "system_resources_"PLATFORM_NAME".pbpack"

void load_resource_fixture_in_flash(const char *fixture_path, const char *name, bool is_next) {
  char res_path[strlen(PBL_TEST_FIXTURE_PATH) + strlen(fixture_path) + strlen(name) + 3];
  snprintf(res_path, sizeof(res_path), "%s/%s/%s", PBL_TEST_FIXTURE_PATH, fixture_path, name);
  uint32_t address = is_next ? PART_SYSTEM_RESOURCES_BANK_1_OFFSET : PART_SYSTEM_RESOURCES_BANK_0_OFFSET;
  fake_spi_flash_populate_from_file(res_path, address);
  resource_init_app(0, &SYSTEM_RESOURCE_VERSION);
}

void load_resource_fixture_on_pfs(const char *fixture_path, const char *name, const char *pfs_name) {
  char res_path[strlen(PBL_TEST_FIXTURE_PATH) + strlen(fixture_path) + strlen(name) + 3];
  snprintf(res_path, sizeof(res_path), "%s/%s/%s", PBL_TEST_FIXTURE_PATH, fixture_path, name);
  // check that file exists and fits in buffer
  struct stat st;
  pbl_test_assert(stat(res_path, &st) == 0);

  FILE *file = fopen(res_path, "r");
  pbl_test_assert(file);

  uint8_t buf[st.st_size];
  // copy file to fake flash storage
  pbl_test_assert(fread(buf, 1, st.st_size, file) > 0);

  struct pbl_fs_file pfs_file;
  pbl_test_assert_eq(fake_pfs_create(&pfs_file, pfs_name, st.st_size), 0);
  int bytes_written = pbl_fs_write(&pfs_file, buf, st.st_size);
  pbl_test_assert(st.st_size == bytes_written);
  pbl_fs_close(&pfs_file);
}

void load_system_resources_fixture(void) {
  fake_spi_flash_init(0 /* offset */, 0x1000000 /* length */);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();
}
