# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_fs
  MODULES pfs
  SOURCES
    tests/fakes/fake_rtc.c
  PLATFORMS emery
  DEFINES DUMA_DISABLED
  OVERRIDES dummy_board
)

pbl_clar_test(test_pfs
  MODULES pfs
  SOURCES
    subsys/logging/hexdump.c
    tests/fakes/fake_rtc.c
  PLATFORMS emery
  DEFINES DUMA_DISABLED
  OVERRIDES dummy_board
)

pbl_clar_test(test_fat
  SOURCES
    drivers/base/device.c
    drivers/disk/disk.c
    subsys/fs/fs.c
    subsys/fs/fat/fat.c
    third_party/fatfs/fatfs/source/ff.c
    third_party/fatfs/fatfs/source/ffunicode.c
  INCLUDES
    third_party/fatfs/include
    third_party/fatfs/fatfs/source
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_FATFS_VOLUMES=2
    CONFIG_FATFS_OPEN_OBJECTS=8
    CONFIG_FATFS_MAX_SECTOR_SIZE=512
    CONFIG_FATFS_LFN=1
    CONFIG_FATFS_MKFS=1
)
