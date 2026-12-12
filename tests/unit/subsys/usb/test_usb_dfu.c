/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_udc.h"

#include <pbl/drivers/flash/driver.h>
#include <pbl/usb/dfu.h>
#include <pbl/util/byteorder.h>

#define XFER 2048U

#define PART_OFFSET 0x10000U
#define PART_SIZE   10000U
#define SUBSECTOR   4096U

#define DNLOAD    0x01U
#define UPLOAD    0x02U
#define GETSTATUS 0x03U
#define CLRSTATUS 0x04U
#define GETSTATE  0x05U
#define ABORT     0x06U

#define ST_IDLE          2U
#define ST_DNBUSY        4U
#define ST_DNLOAD_IDLE   5U
#define ST_MANIFEST_SYNC 6U
#define ST_UPLOAD_IDLE   9U
#define ST_ERROR         10U

#define ERR_WRITE      0x03U
#define ERR_ERASE      0x04U
#define ERR_ADDRESS    0x08U
#define ERR_NOTDONE    0x09U
#define ERR_UNKNOWN    0x0eU
#define ERR_STALLEDPKT 0x0fU

#define CLASS_OUT (PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE)

PBL_USB_DFU_REGION_DEFINE(fw, PART);

static struct pbl_flash_geometry s_geometry = {
  .page_size = 256U,
  .subsector_size = SUBSECTOR,
  .subsector_erase_ms = 50U,
};

static const struct pbl_flash s_flash = {
  .geometry = &s_geometry,
};

const struct pbl_flash *const FLASH = &s_flash;

// The partition and the subsector past it
static uint8_t s_storage[3U * SUBSECTOR];
static unsigned int s_erases;
static int s_write_ret;
static int s_erase_ret;

const struct pbl_flash_geometry *pbl_flash_get_geometry(const struct pbl_flash *flash) {
  return flash->geometry;
}

bool pbl_flash_needs_erase(const struct pbl_flash *flash) {
  return (flash->geometry->flags & PBL_FLASH_NO_ERASE) == 0U;
}

static uint8_t *prv_at(uint32_t addr, size_t len) {
  pbl_test_assert(addr >= PART_OFFSET);
  pbl_test_assert(addr - PART_OFFSET + len <= sizeof(s_storage));
  return &s_storage[addr - PART_OFFSET];
}

int pbl_flash_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len) {
  memcpy(buf, prv_at(addr, len), len);
  return 0;
}

int pbl_flash_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len) {
  uint8_t *dst = prv_at(addr, len);
  const uint8_t *src = buf;

  if (s_write_ret != 0) {
    return s_write_ret;
  }
  for (size_t i = 0U; i < len; i++) {
    dst[i] &= src[i];
  }
  return 0;
}

int pbl_flash_erase(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  if (s_erase_ret != 0) {
    return s_erase_ret;
  }
  pbl_test_assert_eq((addr - PART_OFFSET) % SUBSECTOR, 0);
  memset(prv_at(addr, len), 0xff, len);
  s_erases++;
  return 0;
}

static uint8_t prv_pattern(size_t i) {
  return (uint8_t)(i * 13U + (i >> 8));
}

static int prv_dnload(uint16_t block, size_t off, uint16_t len) {
  static uint8_t data[XFER];

  for (uint16_t i = 0U; i < len; i++) {
    data[i] = prv_pattern(off + i);
  }
  if (len == 0U) {
    return prv_request(CLASS_OUT, DNLOAD, block, 0U, 0U);
  }
  return prv_request_out(CLASS_OUT, DNLOAD, block, 0U, data, len);
}

static int prv_upload(uint16_t block, uint16_t len) {
  return prv_request_in(CLASS_OUT, UPLOAD, block, 0U, len);
}

// The state GETSTATUS returns, checking its status and poll timeout
static uint8_t prv_getstatus(uint8_t status, uint32_t poll_ms) {
  pbl_test_assert_eq(prv_request_in(CLASS_OUT, GETSTATUS, 0U, 0U, 6U), 6);
  pbl_test_assert_eq(s_in[0], status);
  pbl_test_assert_eq(pbl_get_le24(&s_in[1]), poll_ms);
  pbl_test_assert_eq(s_in[5], 0);
  return s_in[4];
}

static uint8_t prv_getstate(void) {
  pbl_test_assert_eq(prv_request_in(CLASS_OUT, GETSTATE, 0U, 0U, 1U), 1);
  return s_in[0];
}

static int prv_simple(uint8_t req) {
  return prv_request(CLASS_OUT, req, 0U, 0U, 0U);
}

static void prv_configure(void) {
  pbl_test_assert_eq(prv_request(PBL_USB_TYPE_STANDARD, PBL_USB_REQ_SET_CONFIGURATION, 0U, 0U, 0U),
                     0);
  pbl_test_assert_eq(prv_request(PBL_USB_TYPE_STANDARD, PBL_USB_REQ_SET_CONFIGURATION, 1U, 0U, 0U),
                     0);
}

// Downloads len bytes of the pattern, in blocks of XFER
static void prv_download(size_t len) {
  uint16_t block = 0U;

  for (size_t off = 0U; off < len; off += XFER) {
    uint16_t n = (uint16_t)(len - off < XFER ? len - off : XFER);

    pbl_test_assert_eq(prv_dnload(block++, off, n), 0);
    pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);
  }
  pbl_test_assert_eq(prv_dnload(block, len, 0U), 0);
  pbl_test_assert_eq(prv_getstate(), ST_MANIFEST_SYNC);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_IDLE);
}

PBL_TEST_SETUP(usb_dfu) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);

  s_defer_sys_workq = false;
  prv_run_deferred();
  memset(s_storage, 0x00, sizeof(s_storage));
  s_geometry.flags = 0U;
  s_erases = 0U;
  s_write_ret = 0;
  s_erase_ret = 0;
  prv_configure();
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);
}

PBL_TEST(usb_dfu, descriptor) {
  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U), 9 + 9 + 9);
  pbl_test_assert_eq(s_in[9 + 4], 0);
  pbl_test_assert_eq(s_in[9 + 5], 0xfe);
  pbl_test_assert_eq(s_in[9 + 6], 0x01);
  pbl_test_assert_eq(s_in[9 + 7], 0x02);
  pbl_test_assert_eq(s_in[18], 9);
  pbl_test_assert_eq(s_in[18 + 1], 0x21);
  pbl_test_assert_eq(s_in[18 + 2], 0x07);
  pbl_test_assert_eq(prv_le16(18U + 5U), XFER);
  pbl_test_assert_eq(prv_le16(18U + 7U), 0x0110);
}

PBL_TEST(usb_dfu, download_upload) {
  uint16_t block = 0U;
  size_t off = 0U;
  int len;

  prv_download(5000U);
  // Erased up to the subsector the image ends in, then written
  pbl_test_assert_eq(s_erases, 2);
  for (size_t i = 0U; i < 5000U; i++) {
    pbl_test_assert_eq(s_storage[i], prv_pattern(i));
  }
  pbl_test_assert_eq(s_storage[5000], 0xff);
  pbl_test_assert_eq(s_storage[2U * SUBSECTOR], 0x00);

  // The upload is the whole partition, its last block short
  do {
    len = prv_upload(block++, XFER);
    pbl_test_assert(len >= 0);
    for (int i = 0; i < len; i++) {
      pbl_test_assert_eq(s_in[i], s_storage[off + (size_t)i]);
    }
    off += (size_t)len;
    if (len == XFER) {
      pbl_test_assert_eq(prv_getstate(), ST_UPLOAD_IDLE);
    }
  } while (len == XFER);
  pbl_test_assert_eq(off, PART_SIZE);
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);
}

PBL_TEST(usb_dfu, download_whole_partition) {
  prv_download(PART_SIZE);
  // The last erase stops at the end of the partition
  pbl_test_assert_eq(s_erases, 3);
  pbl_test_assert_eq(s_storage[PART_SIZE - 1U], prv_pattern(PART_SIZE - 1U));
  pbl_test_assert_eq(s_storage[PART_SIZE], 0x00);
}

PBL_TEST(usb_dfu, download_without_erase) {
  s_geometry.flags = PBL_FLASH_NO_ERASE;
  memset(s_storage, 0xff, sizeof(s_storage));
  prv_download(3000U);
  pbl_test_assert_eq(s_erases, 0);
  pbl_test_assert_eq(s_storage[2999], prv_pattern(2999U));
}

PBL_TEST(usb_dfu, download_busy) {
  s_defer_sys_workq = true;
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);

  // Eight pages to program and a subsector to erase
  pbl_test_assert_eq(prv_getstatus(0U, 8U + 50U), ST_DNBUSY);
  pbl_test_assert_eq(prv_getstatus(0U, 8U + 50U), ST_DNBUSY);

  // A new configuration leaves the write alone
  prv_configure();

  prv_run_deferred();
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);

  // The next block of the same subsector needs no erase
  pbl_test_assert_eq(prv_dnload(1U, XFER, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 8U), ST_DNBUSY);
  prv_run_deferred();
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);
  pbl_test_assert_eq(s_storage[XFER], prv_pattern(XFER));
}

PBL_TEST(usb_dfu, requests_while_busy) {
  s_defer_sys_workq = true;
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 8U + 50U), ST_DNBUSY);

  pbl_test_assert_eq(prv_simple(ABORT), -1);
  pbl_test_assert_eq(prv_getstate(), ST_ERROR);
  pbl_test_assert_eq(prv_dnload(1U, XFER, XFER), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_STALLEDPKT, 0U), ST_ERROR);

  prv_run_deferred();
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_IDLE);
}

PBL_TEST(usb_dfu, write_fails) {
  s_write_ret = -EIO;
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(ERR_WRITE, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_IDLE);
}

PBL_TEST(usb_dfu, erase_fails) {
  s_erase_ret = -EIO;
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(ERR_ERASE, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(ABORT), -1);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);
}

PBL_TEST(usb_dfu, download_errors) {
  // A zero-length download before any block
  pbl_test_assert_eq(prv_dnload(0U, 0U, 0U), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_NOTDONE, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // A block larger than the transfer size
  pbl_test_assert_eq(prv_request(CLASS_OUT, DNLOAD, 0U, 0U, XFER + 1U), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_STALLEDPKT, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // Past the end of the partition
  for (uint16_t i = 0U; i < 4U; i++) {
    pbl_test_assert_eq(prv_dnload(i, i * XFER, XFER), 0);
    pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);
  }
  pbl_test_assert_eq(prv_dnload(4U, 4U * XFER, XFER), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_ADDRESS, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // Not in the middle of an upload
  pbl_test_assert_eq(prv_upload(0U, XFER), XFER);
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), -1);
  pbl_test_assert_eq(prv_getstate(), ST_ERROR);
}

PBL_TEST(usb_dfu, upload_errors) {
  pbl_test_assert_eq(prv_upload(0U, XFER + 1U), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_STALLEDPKT, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // Not in the middle of a download
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);
  pbl_test_assert_eq(prv_upload(0U, XFER), -1);
  pbl_test_assert_eq(prv_getstate(), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // The block read ahead is not there yet
  pbl_test_assert_eq(prv_upload(0U, XFER), XFER);
  s_defer_sys_workq = true;
  pbl_test_assert_eq(prv_upload(1U, XFER), XFER);
  pbl_test_assert_eq(prv_upload(2U, XFER), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_UNKNOWN, 0U), ST_ERROR);
}

PBL_TEST(usb_dfu, upload_empty_block) {
  // Nothing asked: the upload goes on from where it is
  pbl_test_assert_eq(prv_upload(0U, XFER), XFER);
  pbl_test_assert_eq(prv_request_in(CLASS_OUT, UPLOAD, 1U, 0U, 0U), 0);
  pbl_test_assert_eq(prv_getstate(), ST_UPLOAD_IDLE);
  pbl_test_assert_eq(prv_upload(2U, XFER), XFER);
}

PBL_TEST(usb_dfu, abort) {
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);
  pbl_test_assert_eq(prv_simple(ABORT), 0);
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);

  // A new download starts over from the start of the partition
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);

  pbl_test_assert_eq(prv_upload(0U, XFER), -1);
  pbl_test_assert_eq(prv_simple(ABORT), -1);
}

PBL_TEST(usb_dfu, other_requests) {
  // Not in the error state
  pbl_test_assert_eq(prv_simple(CLRSTATUS), -1);
  pbl_test_assert_eq(prv_getstatus(ERR_STALLEDPKT, 0U), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // DETACH is for run-time mode only
  pbl_test_assert_eq(prv_simple(0x00U), -1);
  pbl_test_assert_eq(prv_getstate(), ST_ERROR);
  pbl_test_assert_eq(prv_simple(CLRSTATUS), 0);

  // Not a class request: the state stays
  pbl_test_assert_eq(prv_request(PBL_USB_TYPE_VENDOR | PBL_USB_RECIP_INTERFACE, ABORT, 0U, 0U, 0U),
                     -1);
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);
}

PBL_TEST(usb_dfu, bus_reset) {
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);

  s_cb->event(UDC, PBL_UDC_EVENT_RESET, nullptr, nullptr);
  prv_configure();
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);

  // Other events leave the transfer alone
  pbl_test_assert_eq(prv_dnload(0U, 0U, XFER), 0);
  pbl_test_assert_eq(prv_getstatus(0U, 0U), ST_DNLOAD_IDLE);
  s_cb->event(UDC, PBL_UDC_EVENT_SUSPEND, nullptr, nullptr);
  s_cb->event(UDC, PBL_UDC_EVENT_RESUME, nullptr, nullptr);
  pbl_test_assert_eq(prv_getstate(), ST_DNLOAD_IDLE);
}

PBL_TEST(usb_dfu, upload_exact_end) {
  for (uint16_t i = 0U; i < 4U; i++) {
    pbl_test_assert_eq(prv_upload(i, XFER), XFER);
  }
  // A block that ends the partition is not short: an empty one follows
  pbl_test_assert_eq(prv_upload(4U, PART_SIZE - 4U * XFER), PART_SIZE - 4U * XFER);
  pbl_test_assert_eq(prv_getstate(), ST_UPLOAD_IDLE);
  pbl_test_assert_eq(prv_upload(5U, XFER), 0);
  pbl_test_assert_eq(prv_getstate(), ST_IDLE);
}
