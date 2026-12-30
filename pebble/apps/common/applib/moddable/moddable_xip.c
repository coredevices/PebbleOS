/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/moddable/moddable_xip.h>

#ifdef CONFIG_MODDABLE_XIP
#include <inttypes.h>
#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/crc/crc.h>
#include <pbl/drivers/flash.h>
#include <pbl/drivers/flash/partition.h>
#ifdef CONFIG_WATCHDOG
#include <pbl/drivers/watchdog.h>
#endif
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_regions.h>
#include <pebble/resource/resource.h>
#include <uzlib.h>

// Keep in sync with tools/cmake/alloy.py.
#define ALLOY_CHUNK_SIZE   32768U
#define ALLOY_ENCODED_SIZE (ALLOY_CHUNK_SIZE + 64U)

typedef struct {
  char magic[8];
  uint32_t length;
  uint32_t crc;
  uint32_t chunk_size;
  uint32_t count;
} AlloyHeader;

typedef struct {
  uint32_t encoded_size;
  uint32_t raw_size;
  uint32_t crc;
} AlloyFrame;

static_assert(sizeof(AlloyHeader) == 24 && sizeof(AlloyFrame) == 12, "Alloy payload layout");
static_assert(CONFIG_MODDABLE_XIP_SIZE == PART_ALLOY_SIZE, "Alloy XIP size mismatch");
#ifdef CONFIG_SOC_NRF52
static_assert(CONFIG_MODDABLE_XIP_BASE == 0x12000000U + PART_ALLOY_OFFSET,
              "Alloy XIP base must match nRF52 QSPI mapping");
#elifdef CONFIG_SOC_QEMU_PEBBLE
static_assert(CONFIG_MODDABLE_XIP_BASE == 0x10000000U + PART_ALLOY_OFFSET,
              "Alloy XIP base must match QEMU extflash mapping");
#endif

extern const uint8_t __alloy_start__[], __alloy_end__[];
extern const volatile uint32_t __alloy_crc__, __alloy_resource_id__;

static bool s_checked;
static bool s_valid;

static void prv_feed_watchdog(void) {
#ifdef CONFIG_WATCHDOG
  (void)pbl_watchdog_feed(WATCHDOG);
#endif
}

bool moddable_xip_is_valid(void) {
  return s_valid;
}

static bool prv_validate_flash(void) {
  const size_t size = (size_t)(__alloy_end__ - __alloy_start__);
  uint32_t crc = 0U;

  if (size == 0U || size > PART_ALLOY_SIZE) {
    return false;
  }

  prv_feed_watchdog();
  if (pbl_flash_crc32(FLASH, PART_ALLOY_OFFSET, size, &crc) != 0) {
    return false;
  }
  prv_feed_watchdog();
  return crc == __alloy_crc__;
}

static bool prv_validate_mapping(void) {
  uint8_t buffer[256];
  const volatile uint8_t *mapped = __alloy_start__;
  const size_t size = (size_t)(__alloy_end__ - __alloy_start__);

  for (size_t offset = 0U; offset < size; offset += sizeof(buffer)) {
    const size_t count = PBL_MIN(sizeof(buffer), size - offset);
    if (pbl_flash_partition_read(PART_ALLOY, offset, buffer, count) != 0) {
      return false;
    }
    for (size_t i = 0U; i < count; ++i) {
      const uint8_t actual = mapped[offset + i];
      if (actual != buffer[i]) {
        PBL_LOG_ERR("Alloy XIP read mismatch at %p: expected %02x, got %02x",
                    (const void *)(mapped + offset + i), buffer[i], actual);
        return false;
      }
    }
    if ((offset & 0x7FFFU) == 0U) {
      prv_feed_watchdog();
    }
  }
  return true;
}

static bool prv_read(uint32_t offset, void *buffer, size_t length) {
  return resource_load_byte_range_system(SYSTEM_APP, __alloy_resource_id__, offset, buffer,
                                         length) == length;
}

static bool prv_frame(uint32_t offset, uint32_t remaining, size_t size, AlloyFrame *frame) {
  if (offset > size || sizeof(*frame) > size - offset || !prv_read(offset, frame, sizeof(*frame))) {
    return false;
  }
  const uint32_t raw_size = remaining < ALLOY_CHUNK_SIZE ? remaining : ALLOY_CHUNK_SIZE;
  return frame->raw_size == raw_size && frame->encoded_size > 0U &&
         frame->encoded_size <= ALLOY_ENCODED_SIZE &&
         frame->encoded_size <= size - offset - sizeof(*frame);
}

static bool prv_install(uint8_t *raw, uint8_t *encoded, struct uzlib_uncomp *decomp) {
  AlloyHeader header;
  const size_t size = resource_size(SYSTEM_APP, __alloy_resource_id__);
  const size_t expected_len = (size_t)(__alloy_end__ - __alloy_start__);

  if (size < sizeof(header) || !resource_is_valid(SYSTEM_APP, __alloy_resource_id__) ||
      !prv_read(0U, &header, sizeof(header)) || memcmp(header.magic, "ALLOY01", 8) != 0 ||
      header.length != expected_len || header.length == 0U || (header.length % 4U) != 0U ||
      header.length > PART_ALLOY_SIZE || header.crc != __alloy_crc__ ||
      header.chunk_size != ALLOY_CHUNK_SIZE ||
      header.count != (header.length + ALLOY_CHUNK_SIZE - 1U) / ALLOY_CHUNK_SIZE) {
    return false;
  }

  // Validate framing before erasing flash.
  uint32_t offset = sizeof(header);
  uint32_t remaining = header.length;
  for (uint32_t i = 0U; i < header.count; ++i) {
    AlloyFrame frame;
    if (!prv_frame(offset, remaining, size, &frame)) {
      return false;
    }
    offset += sizeof(frame) + frame.encoded_size;
    remaining -= frame.raw_size;
  }
  if (offset != size) {
    return false;
  }

  PBL_LOG_INFO("Installing Alloy runtime (%" PRIu32 " bytes)", header.length);
  uzlib_init();

  offset = sizeof(header);
  remaining = header.length;
  uint32_t write_offset = 0U;
  for (uint32_t i = 0U; i < header.count; ++i) {
    AlloyFrame frame;
    if (!prv_frame(offset, remaining, size, &frame) ||
        !prv_read(offset + sizeof(frame), encoded, frame.encoded_size)) {
      return false;
    }

    uzlib_uncompress_init(decomp, nullptr, 0);
    decomp->source = encoded;
    decomp->source_limit = encoded + frame.encoded_size;
    decomp->source_read_cb = nullptr;
    decomp->dest_start = raw;
    decomp->dest = raw;
    decomp->dest_limit = raw + frame.raw_size;
    const int res = uzlib_uncompress(decomp);
    if (res < 0 || decomp->dest != decomp->dest_limit ||
        pbl_crc32(0U, raw, frame.raw_size) != frame.crc) {
      PBL_LOG_ERR("Alloy frame %" PRIu32 " decode failed (res=%d)", i, res);
      return false;
    }

    prv_feed_watchdog();
    if (pbl_flash_partition_erase(PART_ALLOY, write_offset, frame.raw_size) != 0) {
      return false;
    }
    prv_feed_watchdog();
    if (pbl_flash_partition_write(PART_ALLOY, write_offset, raw, frame.raw_size) != 0) {
      return false;
    }

    write_offset += frame.raw_size;
    remaining -= frame.raw_size;
    offset += sizeof(frame) + frame.encoded_size;
    prv_feed_watchdog();
  }

  return prv_validate_flash();
}

void moddable_xip_boot_install(void) {
  PBL_ASSERTN(!s_checked && pebble_task_get_current() == PebbleTask_Main);
  s_checked = true;

  s_valid = prv_validate_flash();
  if (s_valid) {
    s_valid = prv_validate_mapping();
    if (s_valid && pbl_flash_partition_lock(PART_ALLOY) != 0) {
      PBL_LOG_ERR("Failed to lock Alloy partition");
      s_valid = false;
    }
    if (s_valid) {
      PBL_LOG_DBG("Alloy runtime already valid");
    }
    return;
  }

  // Borrow unused App RAM for temporary decompression before app_manager_init() owns it.
  const struct pbl_mpu_region *app = process_region_app();
  const size_t decomp_offset =
      PBL_DIV_ROUND_UP(ALLOY_CHUNK_SIZE + ALLOY_ENCODED_SIZE, alignof(struct uzlib_uncomp)) *
      alignof(struct uzlib_uncomp);
  const size_t scratch_size = decomp_offset + sizeof(struct uzlib_uncomp);
  PBL_ASSERTN(app->size >= scratch_size);

  uint8_t *scratch = (uint8_t *)(app->base + app->size - scratch_size);
  s_valid = prv_install(scratch, scratch + ALLOY_CHUNK_SIZE,
                        (struct uzlib_uncomp *)(scratch + decomp_offset));
  if (s_valid) {
    s_valid = prv_validate_mapping();
  }
  if (s_valid && pbl_flash_partition_lock(PART_ALLOY) != 0) {
    PBL_LOG_ERR("Failed to lock Alloy partition");
    s_valid = false;
  }

  if (s_valid) {
    PBL_LOG_INFO("Alloy runtime installed and verified");
  } else {
    PBL_LOG_ERR("Alloy runtime installation failed; retry on next boot");
  }
}
#endif
