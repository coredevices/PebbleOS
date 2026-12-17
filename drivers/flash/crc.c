/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdint.h>

#include <pbl/crc/crc.h>
#include <pbl/drivers/flash/driver.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>

PBL_LOG_MODULE_DECLARE(driver_flash, CONFIG_DRIVER_FLASH_LOG_LEVEL);

#define CRC_CHUNK       1024U
#define CRC_SMALL_CHUNK 128U

struct crc_buf {
  uint8_t small[CRC_SMALL_CHUNK];
  uint8_t *data;
  size_t size;
};

static void prv_buf_alloc(struct crc_buf *buf) {
  buf->data = pbl_malloc(CRC_CHUNK);
  buf->size = CRC_CHUNK;
  if (buf->data == nullptr) {
    PBL_LOG_WRN("Insufficient memory for a large CRC buffer, going slow");
    buf->data = buf->small;
    buf->size = sizeof(buf->small);
  }
}

static void prv_buf_free(struct crc_buf *buf) {
  if (buf->data != buf->small) {
    pbl_free(buf->data);
  }
}

static int prv_read(const struct pbl_flash *flash, uint32_t addr, struct crc_buf *buf, size_t len) {
  int ret;

  ret = pbl_flash_read(flash, addr, buf->data, len);
  if (ret != 0) {
    PBL_LOG_ERR("CRC of 0x%" PRIx32 " failed: %d", addr, ret);
  }

  return ret;
}

int pbl_flash_crc32(const struct pbl_flash *flash, uint32_t flash_addr, size_t num_bytes,
                    uint32_t *crc) {
  struct crc_buf buf;
  uint32_t val = 0;
  int ret = 0;

  prv_buf_alloc(&buf);

  while (num_bytes > 0U) {
    size_t chunk = PBL_MIN(buf.size, num_bytes);

    ret = prv_read(flash, flash_addr, &buf, chunk);
    if (ret != 0) {
      goto out;
    }
    val = pbl_crc32(val, buf.data, chunk);

    num_bytes -= chunk;
    flash_addr += chunk;
  }

  *crc = val;

out:
  prv_buf_free(&buf);

  return ret;
}

int pbl_flash_crc32_legacy(const struct pbl_flash *flash, uint32_t flash_addr, size_t num_bytes,
                           uint32_t *crc) {
  struct crc_buf buf;
  struct pbl_crc32_legacy checksum;
  int ret = 0;

  prv_buf_alloc(&buf);
  pbl_crc32_legacy_init(&checksum);

  while (num_bytes > 0U) {
    size_t chunk = PBL_MIN(buf.size, num_bytes);

    ret = prv_read(flash, flash_addr, &buf, chunk);
    if (ret != 0) {
      goto out;
    }
    pbl_crc32_legacy_update(&checksum, buf.data, chunk);

    num_bytes -= chunk;
    flash_addr += chunk;
  }

  *crc = pbl_crc32_legacy_finish(&checksum);

out:
  prv_buf_free(&buf);

  return ret;
}
