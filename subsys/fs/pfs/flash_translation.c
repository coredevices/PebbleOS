/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "flash_translation.h"

#include "pfs.h"

#include <errno.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(fs, CONFIG_FS_LOG_LEVEL);

//! Flash translation operation
typedef enum {
  FTLRead,
  FTLWrite,
  FTLEraseSector,
  FTLEraseSubsector
} FTLOperation;

// The filesystem only performs sector erases
static_assert((PART_FILESYSTEM_OFFSET % SECTOR_SIZE_BYTES) == 0,
              "Filesystem region start not sector aligned");
static_assert(((PART_FILESYSTEM_OFFSET + PART_FILESYSTEM_SIZE) % SECTOR_SIZE_BYTES) == 0,
              "Filesystem end region not sector aligned");

struct pbl_ftl__region {
  uint32_t start;
  uint32_t end;
};

static const struct pbl_ftl__region s_region_list[] = {
  {.start = PART_FILESYSTEM_OFFSET, .end = PART_FILESYSTEM_OFFSET + PART_FILESYSTEM_SIZE},
};

//! Total number of regions listed in s_region_list
static const unsigned int TOTAL_NUM_FLASH_REGIONS = PBL_ARRAY_SIZE(s_region_list);

//! Keeps track of the current total size of our filesystem in bytes.
static uint32_t s_ftl_size;

//! Keeps track of which regions are included in the filesystem.
static unsigned int s_next_region_idx = 0;

//! returns the size of the region at idx in s_region_list
static uint32_t prv_region_size(int idx) {
  return (s_region_list[idx].end - s_region_list[idx].start);
}

//! add all regions temporarily so that PFS can test on these regions
static void prv_layout_version_add_all_regions(bool revert) {
  static unsigned int original_idx;

  if (!revert) {
    original_idx = s_next_region_idx;
    s_next_region_idx = TOTAL_NUM_FLASH_REGIONS;
  } else {
    s_next_region_idx = original_idx;
  }

  s_ftl_size = 0;

  for (unsigned int i = 0; i < s_next_region_idx; i++) {
    s_ftl_size += prv_region_size(i);
  }

  PBL_LOG_DBG("Filesystem: Temporary size - %" PRId32 " Kb", (s_ftl_size / 1024));
  pfs_set_size(s_ftl_size, false /* don't erase regions */);
}

//! return a layout version that associates with the labels from above
static uint8_t prv_ftl_get_layout_version(void) {
  // add all regions so PFS can know about them temporarily
  prv_layout_version_add_all_regions(false);

  uint8_t flash_version = 0;
  uint32_t known_size = 0;

  // iterate through all regions idx > 0 and see if PFS is active in the regions. If yes, increment
  // flash version.
  for (uint8_t i = flash_version; i < TOTAL_NUM_FLASH_REGIONS; i++) {
    if ((prv_region_size(i) == 0) ||
        pfs_active_in_region(known_size, known_size + prv_region_size(i))) {
      // if active, increment known flash version and increase size to check next region
      flash_version = i + 1;
      known_size += prv_region_size(i);
    } else {
      // if not active, break and return known flash version
      break;
    }
  }

  // go back to the state we were in before the function
  prv_layout_version_add_all_regions(true);

  return flash_version;
}

int ftl_add_region(uint32_t region_start, uint32_t region_end, bool erase_new_region) {
  int ret;

  // check if this region equals the next region, if so, then add next region
  // (bounds check first: the array reads below are only valid when idx is in range)
  if ((s_next_region_idx >= TOTAL_NUM_FLASH_REGIONS) ||
      (region_start != s_region_list[s_next_region_idx].start) ||
      (region_end != s_region_list[s_next_region_idx].end)) {
    PBL_LOG_WRN("Filesystem: Uh oh, we somehow added regions in the wrong order, %" PRIu32
                " %" PRIu32,
                region_start, region_end);
    return -EINVAL;
  }

  if (erase_new_region) {
    ret = pbl_flash_erase(FLASH, region_start, region_end - region_start);
    if (ret != 0) {
      PBL_LOG_ERR("Filesystem: region 0x%" PRIx32 " not added, erase failed: %d", region_start,
                  ret);
      return ret;
    }
  }

  s_next_region_idx++;
  s_ftl_size += (region_end - region_start);

  // call back to PFS to make sure it realizes there is more space to place files.
  pfs_set_size(s_ftl_size, erase_new_region);

  return 0;
}

int ftl_populate_region_list(void) {
  uint8_t flash_layout_version = prv_ftl_get_layout_version();
  int ret;

  PBL_LOG_DBG("Flash Layout Version: %u", flash_layout_version);

  for (unsigned int i = s_next_region_idx; i < flash_layout_version; i++) {
    ret = ftl_add_region(s_region_list[i].start, s_region_list[i].end, false);
    if (ret != 0) {
      return ret;
    }
  }

  // at this point we have found all the regions that already exist on the flash
  // so run our cleanup logic in case we rebooted during a filesystem operation
  pfs_reboot_cleanup();

  for (unsigned int i = s_next_region_idx; i < TOTAL_NUM_FLASH_REGIONS; i++) {
    ret = ftl_add_region(s_region_list[i].start, s_region_list[i].end, true);
    if (ret != 0) {
      return ret;
    }
  }

  PBL_LOG_DBG("Filesystem: New size - %" PRId32 " Kb", (s_ftl_size / 1024));

  return 0;
}

uint32_t ftl_get_size(void) {
  return s_ftl_size;
}

static int prv_ftl_operation(uint8_t *buffer, uint32_t size, uint32_t offset,
                             FTLOperation operation) {
  uint32_t curr_virt_offset_begin = 0;
  uint32_t curr_virt_offset_end = 0;
  int ret = 0;

  // iterate through all regions and perform read, write, or erase
  for (unsigned int idx = 0; (idx < s_next_region_idx) && (size != 0); idx++) {
    curr_virt_offset_end += prv_region_size(idx);
    if (offset < curr_virt_offset_end) {
      uint32_t bytes = PBL_MIN(curr_virt_offset_end - offset, size);
      uint32_t addr = s_region_list[idx].start + offset - curr_virt_offset_begin;

      if (operation == FTLRead) {
        ret = pbl_flash_read(FLASH, addr, buffer, bytes);
      } else if (operation == FTLWrite) {
        ret = pbl_flash_write(FLASH, addr, buffer, bytes);
      } else if (operation == FTLEraseSubsector) {
        PBL_ASSERTN(size == SUBSECTOR_SIZE_BYTES);
        ret = pbl_flash_erase(FLASH, addr, SUBSECTOR_SIZE_BYTES);
      } else if (operation == FTLEraseSector) {
        PBL_ASSERTN(size == SECTOR_SIZE_BYTES);
        ret = pbl_flash_erase(FLASH, addr, SECTOR_SIZE_BYTES);
      }

      if (ret != 0) {
        return ret;
      }

      size -= bytes;
      offset += bytes;
      if (buffer != nullptr) {
        buffer += bytes;
      }
    }
    curr_virt_offset_begin = curr_virt_offset_end;
  }

  return (size == 0) ? 0 : -EINVAL;
}

int ftl_read(void *buffer, size_t size, uint32_t offset) {
  return prv_ftl_operation(buffer, size, offset, FTLRead);
}

int ftl_write(const void *buffer, size_t size, uint32_t offset) {
  return prv_ftl_operation((void *)buffer, size, offset, FTLWrite);
}

int ftl_erase_sector(uint32_t size, uint32_t offset) {
  return prv_ftl_operation(nullptr /* not needed for erase */, size, offset, FTLEraseSector);
}

int ftl_erase_subsector(uint32_t size, uint32_t offset) {
  return prv_ftl_operation(nullptr /* not needed for erase */, size, offset, FTLEraseSubsector);
}

void ftl_format(void) {
}

//! Only used for tests.
void ftl_force_version(int version_idx) {
  s_next_region_idx = version_idx;
  s_ftl_size = 0;
  for (int i = 0; i < version_idx; i++) {
    s_ftl_size += prv_region_size(i);
  }

  pfs_set_size(s_ftl_size, false);
  extern void test_force_recalc_of_gc_region(void);
  test_force_recalc_of_gc_region();
}
