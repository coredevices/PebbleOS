# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_fs
  MODULES pfs
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
)

pbl_unit_test(test_pfs
  MODULES pfs
  SOURCES
    subsys/logging/hexdump.c
    tests/unit/support/fakes/fake_rtc.c
)

pbl_unit_test(test_fat
  SOURCES
    drivers/base/device.c
    drivers/disk/disk.c
    subsys/fs/fs.c
    subsys/fs/fat/fat.c
    ${PBL_MODULES_DIR}/fatfs/source/ff.c
    ${PBL_MODULES_DIR}/fatfs/source/ffunicode.c
  INCLUDES
    third_party/fatfs/include
    ${PBL_MODULES_DIR}/fatfs/source
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_FATFS_VOLUMES=2
    CONFIG_FATFS_OPEN_OBJECTS=8
    CONFIG_FATFS_MAX_SECTOR_SIZE=512
    CONFIG_FATFS_LFN=1
    CONFIG_FATFS_MKFS=1
)
