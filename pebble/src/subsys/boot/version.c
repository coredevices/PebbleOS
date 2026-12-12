/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/nvmem.h>
#include <pbl/kernel/compiler.h>

#include <pebble/boot/version.h>

#ifdef CONFIG_BOOT_PBLBOOT
#define PB_VERSION_MAGIC 0x50425652UL

struct pb_version {
  uint32_t magic;
  uint8_t major;
  uint8_t minor;
  uint8_t patch;
  uint8_t tweak;
} PBL_PACKED;

static_assert(sizeof(struct pb_version) == 8U);

int boot_version_get(uint32_t *version) {
  struct pb_version footer;
  int ret;

  ret = pbl_flash_partition_read(PART_BOOTLOADER, PART_BOOTLOADER_SIZE - sizeof(footer), &footer,
                                 sizeof(footer));
  if (ret != 0) {
    return ret;
  }

  if (footer.magic != PB_VERSION_MAGIC) {
    *version = 0U;
    return 0;
  }

  *version = ((uint32_t)footer.major << 24) | ((uint32_t)footer.minor << 16) |
             ((uint32_t)footer.patch << 8) | (uint32_t)footer.tweak;

  return 0;
}
#elif defined(CONFIG_BOOT_ASTERIX)
int boot_version_get(uint32_t *version) {
  return pbl_nvmem_device_read(RETAINED, CONFIG_BOOT_VERSION_OFFSET, sizeof(*version), version);
}
#else
int boot_version_get(uint32_t *version) {
  return -ENODEV;
}
#endif
