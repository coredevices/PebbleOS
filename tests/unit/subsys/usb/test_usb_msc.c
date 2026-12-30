/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_udc.h"

#include <stddef.h>

#include <pbl/drivers/disk.h>
#include <pbl/usb/msc.h>
#include <pbl/util/byteorder.h>

#define EP_OUT 0x01U
#define EP_IN  0x81U

#define CBW_BUF 512
#define CSW_LEN 13

#define SECTOR  512U
#define SECTORS 16U

#define CSW_PASSED      0U
#define CSW_FAILED      1U
#define CSW_PHASE_ERROR 2U

#define SENSE_NOT_READY       0x02U
#define SENSE_MEDIUM_ERROR    0x03U
#define SENSE_ILLEGAL_REQUEST 0x05U
#define SENSE_UNIT_ATTENTION  0x06U
#define SENSE_DATA_PROTECT    0x07U

static const struct pbl_disk s_disk;
static uint8_t s_data[SECTORS * SECTOR];
static uint32_t s_sector_size;
static uint32_t s_sector_count;
static bool s_disk_ro;
static int s_info_ret;
static int s_read_ret;
static int s_write_ret;
static int s_sync_ret;
static unsigned int s_sync_count;
// Runs in the middle of the next disk read or write
static void (*s_disk_hook)(void);

// A role
static const struct pbl_disk *const s_role = &s_disk;
static struct pbl_disk_listener *s_listeners[2];
static unsigned int s_num_listeners;

PBL_USB_MSC_LUN_DEFINE(a_rw, &s_disk, false);
PBL_USB_MSC_LUN_DEFINE_ROLE(b_ro, s_role, true);

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_usb_msc_lun, usb_msc_luns);

static uint8_t s_rw;
static uint8_t s_ro;
static uint32_t s_tag;

void pbl_disk_add_listener(const struct pbl_disk *disk, struct pbl_disk_listener *listener) {
  pbl_test_assert(disk == &s_disk);
  pbl_test_assert(s_num_listeners < 2U);
  s_listeners[s_num_listeners++] = listener;
}

static void prv_media(bool present) {
  pbl_test_assert_eq(s_num_listeners, 2);
  s_info_ret = present ? 0 : -ENXIO;
  for (unsigned int i = 0U; i < s_num_listeners; i++) {
    s_listeners[i]->media_changed(&s_disk, present, s_listeners[i]);
  }
}

int pbl_disk_get_info(const struct pbl_disk *disk, struct pbl_disk_info *info) {
  info->sector_size = s_sector_size;
  info->sector_count = s_sector_count;
  info->read_only = s_disk_ro;
  return s_info_ret;
}

static void prv_disk_hook(void) {
  void (*hook)(void) = s_disk_hook;

  s_disk_hook = nullptr;
  if (hook != nullptr) {
    hook();
  }
}

int pbl_disk_read(const struct pbl_disk *disk, uint32_t sector, uint32_t count, void *buf) {
  prv_disk_hook();
  if (s_read_ret != 0) {
    return s_read_ret;
  }
  pbl_test_assert((sector + count) * SECTOR <= sizeof(s_data));
  memcpy(buf, &s_data[sector * SECTOR], count * SECTOR);
  return 0;
}

int pbl_disk_write(const struct pbl_disk *disk, uint32_t sector, uint32_t count, const void *buf) {
  prv_disk_hook();
  if (s_write_ret != 0) {
    return s_write_ret;
  }
  pbl_test_assert((sector + count) * SECTOR <= sizeof(s_data));
  memcpy(&s_data[sector * SECTOR], buf, count * SECTOR);
  return 0;
}

int pbl_disk_sync(const struct pbl_disk *disk) {
  s_sync_count++;
  return s_sync_ret;
}

static uint8_t prv_pattern(size_t i) {
  return (uint8_t)(i * 7U + (i >> 9));
}

static int prv_configure(uint16_t config) {
  return prv_request(PBL_USB_TYPE_STANDARD, PBL_USB_REQ_SET_CONFIGURATION, config, 0U, 0U);
}

static int prv_class(uint8_t dir, uint8_t req, uint16_t value, uint16_t length) {
  return prv_request(dir | PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, req, value, 0U, length);
}

static int prv_clear_halt(uint8_t ep) {
  return prv_request(PBL_USB_RECIP_ENDPOINT, PBL_USB_REQ_CLEAR_FEATURE,
                     PBL_USB_FEATURE_ENDPOINT_HALT, ep, 0U);
}

static void prv_cbw_raw(const uint8_t *cbw, int len) {
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);
  memcpy(s_queued_buf[0][1], cbw, (size_t)len);
  s_queued[0][1] = -1;
  s_queued[1][1] = -1;
  s_cb->xfer_done(UDC, EP_OUT, len, nullptr);
}

static void prv_cbw(uint8_t lun, uint32_t len, bool in, const uint8_t *cb, uint8_t cb_len) {
  uint8_t cbw[31] = {0};

  pbl_put_le32(0x43425355U, &cbw[0]);
  pbl_put_le32(++s_tag, &cbw[4]);
  pbl_put_le32(len, &cbw[8]);
  cbw[12] = in ? 0x80U : 0U;
  cbw[13] = lun;
  cbw[14] = cb_len;
  memcpy(&cbw[15], cb, cb_len);
  prv_cbw_raw(cbw, sizeof(cbw));
}

// The host takes the IN transfer queued: its length
static int prv_in(uint8_t *out) {
  int len = s_queued[1][1];

  pbl_test_assert(len >= 0);
  if (out != nullptr) {
    memcpy(out, s_queued_buf[1][1], (size_t)len);
  }
  s_queued[1][1] = -1;
  s_cb->xfer_done(UDC, EP_IN, len, nullptr);
  return len;
}

// The host sends len bytes into the OUT transfer queued
static void prv_out(const uint8_t *data, int len) {
  pbl_test_assert(s_queued[0][1] >= len);
  memcpy(s_queued_buf[0][1], data, (size_t)len);
  s_queued[0][1] = -1;
  s_cb->xfer_done(UDC, EP_OUT, len, nullptr);
}

static void prv_csw(uint32_t residue, uint8_t status) {
  uint8_t csw[CSW_LEN];

  pbl_test_assert_eq(prv_in(csw), CSW_LEN);
  pbl_test_assert_eq(pbl_get_le32(&csw[0]), 0x53425355U);
  pbl_test_assert_eq(pbl_get_le32(&csw[4]), s_tag);
  pbl_test_assert_eq(pbl_get_le32(&csw[8]), residue);
  pbl_test_assert_eq(csw[12], status);
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);
}

// A command without data
static void prv_cmd(uint8_t lun, const uint8_t *cb, uint8_t cb_len, uint8_t status) {
  prv_cbw(lun, 0U, false, cb, cb_len);
  prv_csw(0U, status);
}

static void prv_assert_sense(uint8_t lun, uint8_t key, uint8_t asc, uint8_t ascq) {
  const uint8_t cb[6] = {0x03, 0, 0, 0, 18, 0};
  uint8_t out[18];

  prv_cbw(lun, sizeof(out), true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 18);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(out[0], 0x70);
  pbl_test_assert_eq(out[2], key);
  pbl_test_assert_eq(out[7], 10);
  pbl_test_assert_eq(out[12], asc);
  pbl_test_assert_eq(out[13], ascq);
}

static void prv_rw_cb(uint8_t *cb, uint8_t op, uint32_t lba, uint16_t count) {
  memset(cb, 0, 10U);
  cb[0] = op;
  pbl_put_be32(lba, &cb[2]);
  pbl_put_be16(count, &cb[7]);
}

PBL_TEST_SETUP(usb_msc) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);

  for (size_t i = 0U; i < sizeof(s_data); i++) {
    s_data[i] = prv_pattern(i);
  }
  s_sector_size = SECTOR;
  s_sector_count = SECTORS;
  s_disk_ro = false;
  s_info_ret = 0;
  s_read_ret = 0;
  s_write_ret = 0;
  s_sync_ret = 0;
  s_sync_count = 0U;
  s_disk_hook = nullptr;

  s_rw = PBL_ITERABLE_SECTION_START(usb_msc_luns)[0].read_only ? 1U : 0U;
  s_ro = s_rw ^ 1U;

  memset(s_queued, 0xff, sizeof(s_queued));
  memset(s_ep_halted, 0, sizeof(s_ep_halted));
  pbl_test_assert_eq(prv_configure(0U), 0);
  pbl_test_assert_eq(prv_configure(1U), 0);
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);
}

PBL_TEST(usb_msc, descriptor) {
  pbl_test_assert(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U) > 0);
  pbl_test_assert_eq(s_in[9 + 4], 2);
  pbl_test_assert_eq(s_in[9 + 5], 0x08);
  pbl_test_assert_eq(s_in[9 + 6], 0x06);
  pbl_test_assert_eq(s_in[9 + 7], 0x50);
  pbl_test_assert_eq(s_in[18 + 2], EP_OUT);
  pbl_test_assert_eq(s_in[18 + 3], 0x02);
  pbl_test_assert_eq(s_in[25 + 2], EP_IN);
}

PBL_TEST(usb_msc, get_max_lun) {
  pbl_test_assert_eq(prv_class(PBL_USB_DIR_IN, 0xfe, 0U, 1U), 1);
  pbl_test_assert_eq(s_in[0], 1);

  pbl_test_assert_eq(prv_class(PBL_USB_DIR_IN, 0xfe, 0U, 2U), -1);
  pbl_test_assert_eq(prv_class(0U, 0xfe, 0U, 1U), -1);
  pbl_test_assert_eq(prv_class(PBL_USB_DIR_IN, 0xfe, 1U, 1U), -1);
  pbl_test_assert_eq(prv_class(PBL_USB_DIR_IN, 0x42, 0U, 1U), -1);
  pbl_test_assert_eq(
      prv_request_in(PBL_USB_TYPE_VENDOR | PBL_USB_RECIP_INTERFACE, 0xfe, 0U, 0U, 1U), -1);

  // Not before the host configures the device
  pbl_test_assert_eq(prv_configure(0U), 0);
  pbl_test_assert_eq(prv_class(PBL_USB_DIR_IN, 0xfe, 0U, 1U), -1);
}

PBL_TEST(usb_msc, inquiry) {
  const uint8_t cb[6] = {0x12, 0, 0, 0, 36, 0};
  uint8_t out[36];

  prv_cbw(s_rw, 64U, true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 36);
  // The host asked for more: IN halted before the CSW
  pbl_test_assert(s_ep_halted[1][1]);
  prv_csw(28U, CSW_PASSED);

  pbl_test_assert_eq(out[0], 0);
  pbl_test_assert_eq(out[1], 0x80);
  pbl_test_assert_eq(out[4], 31);
  pbl_test_assert_mem_eq(&out[8], "PebbleOS", 8U);
  pbl_test_assert_mem_eq(&out[16], "Disk            ", 16U);
  pbl_test_assert_mem_eq(&out[32], "1.00", 4U);
}

PBL_TEST(usb_msc, inquiry_cut_to_allocation) {
  const uint8_t cb[6] = {0x12, 0, 0, 0, 8, 0};

  prv_cbw(s_rw, 8U, true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(nullptr), 8);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert(!s_ep_halted[1][1]);
}

PBL_TEST(usb_msc, inquiry_evpd) {
  const uint8_t cb[6] = {0x12, 0x01, 0x80, 0, 36, 0};

  prv_cbw(s_rw, 36U, true, cb, sizeof(cb));
  pbl_test_assert(s_ep_halted[1][1]);
  prv_csw(36U, CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_ILLEGAL_REQUEST, 0x24, 0);
}

PBL_TEST(usb_msc, request_sense_clears) {
  const uint8_t cb[10] = {0xff};

  prv_cmd(s_rw, cb, sizeof(cb), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_ILLEGAL_REQUEST, 0x20, 0);
  prv_assert_sense(s_rw, 0, 0, 0);
}

PBL_TEST(usb_msc, test_unit_ready) {
  const uint8_t cb[6] = {0x00};

  prv_cmd(s_rw, cb, sizeof(cb), CSW_PASSED);

  s_info_ret = -EIO;
  prv_cmd(s_rw, cb, sizeof(cb), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_NOT_READY, 0x3a, 0);

  s_info_ret = 0;
  s_sector_count = 0U;
  prv_cmd(s_rw, cb, sizeof(cb), CSW_FAILED);
}

PBL_TEST(usb_msc, read_capacity) {
  const uint8_t cb[10] = {0x25};
  uint8_t out[8];

  prv_cbw(s_rw, sizeof(out), true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 8);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(pbl_get_be32(&out[0]), SECTORS - 1U);
  pbl_test_assert_eq(pbl_get_be32(&out[4]), SECTOR);

  s_info_ret = -EIO;
  prv_cbw(s_rw, sizeof(out), true, cb, sizeof(cb));
  prv_csw(8U, CSW_FAILED);
}

PBL_TEST(usb_msc, read_format_capacities) {
  const uint8_t cb[10] = {0x23, 0, 0, 0, 0, 0, 0, 0, 12, 0};
  uint8_t out[12];

  prv_cbw(s_rw, sizeof(out), true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 12);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(out[3], 8);
  pbl_test_assert_eq(pbl_get_be32(&out[4]), SECTORS);
  pbl_test_assert_eq(out[8], 0x02);
  pbl_test_assert_eq(pbl_get_be24(&out[9]), SECTOR);

  // No medium is still an answer
  s_info_ret = -EIO;
  prv_cbw(s_rw, sizeof(out), true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 12);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(out[8], 0x03);
}

PBL_TEST(usb_msc, mode_sense_6) {
  const uint8_t cb[6] = {0x1a, 0, 0x3f, 0, 0xff, 0};
  uint8_t out[24];

  prv_cbw(s_rw, 0xffU, true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 24);
  prv_csw(0xffU - 24U, CSW_PASSED);
  pbl_test_assert_eq(out[0], 23);
  pbl_test_assert_eq(out[2], 0);
  pbl_test_assert_eq(out[4], 0x08);
  pbl_test_assert_eq(out[5], 18);

  // Write protected, for the unit or for the disk
  prv_cbw(s_ro, 24U, true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 24);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(out[2], 0x80);

  s_disk_ro = true;
  prv_cbw(s_rw, 24U, true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 24);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(out[2], 0x80);
}

PBL_TEST(usb_msc, mode_sense_10) {
  const uint8_t cb[10] = {0x5a, 0, 0x08, 0, 0, 0, 0, 0, 28, 0};
  const uint8_t bad[10] = {0x5a, 0, 0x01, 0, 0, 0, 0, 0, 28, 0};
  uint8_t out[28];

  prv_cbw(s_ro, sizeof(out), true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 28);
  prv_csw(0U, CSW_PASSED);
  pbl_test_assert_eq(pbl_get_be16(&out[0]), 26);
  pbl_test_assert_eq(out[3], 0x80);
  pbl_test_assert_eq(out[8], 0x08);

  prv_cbw(s_rw, sizeof(out), true, bad, sizeof(bad));
  prv_csw(28U, CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_ILLEGAL_REQUEST, 0x24, 0);

  s_info_ret = -ENODEV;
  prv_cbw(s_rw, sizeof(out), true, cb, sizeof(cb));
  prv_csw(28U, CSW_FAILED);
}

PBL_TEST(usb_msc, read) {
  uint8_t cb[10];
  uint8_t out[3 * SECTOR];

  // Three sectors: a full buffer, then one sector
  prv_rw_cb(cb, 0x28, 2U, 3U);
  prv_cbw(s_rw, sizeof(out), true, cb, sizeof(cb));
  pbl_test_assert_eq(prv_in(out), 1024);
  pbl_test_assert_eq(prv_in(&out[1024]), 512);
  prv_csw(0U, CSW_PASSED);

  for (size_t i = 0U; i < sizeof(out); i++) {
    pbl_test_assert_eq(out[i], prv_pattern(2U * SECTOR + i));
  }
}

PBL_TEST(usb_msc, read_errors) {
  uint8_t cb[10];

  prv_rw_cb(cb, 0x28, 15U, 2U);
  prv_cbw(s_rw, 2U * SECTOR, true, cb, sizeof(cb));
  prv_csw(2U * SECTOR, CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_ILLEGAL_REQUEST, 0x21, 0);

  prv_rw_cb(cb, 0x28, 17U, 0U);
  prv_cmd(s_rw, cb, sizeof(cb), CSW_FAILED);

  // A sector size the buffers do not take
  s_sector_size = 768U;
  prv_rw_cb(cb, 0x28, 0U, 1U);
  prv_cbw(s_rw, 768U, true, cb, sizeof(cb));
  prv_csw(768U, CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_ILLEGAL_REQUEST, 0x24, 0);
  s_sector_size = SECTOR;

  s_info_ret = -EIO;
  prv_cbw(s_rw, 768U, true, cb, sizeof(cb));
  prv_csw(768U, CSW_FAILED);
}

PBL_TEST(usb_msc, read_disk_fails) {
  uint8_t cb[10];

  s_read_ret = -EIO;
  prv_rw_cb(cb, 0x28, 0U, 4U);
  prv_cbw(s_rw, 4U * SECTOR, true, cb, sizeof(cb));
  pbl_test_assert(s_ep_halted[1][1]);
  prv_csw(4U * SECTOR, CSW_FAILED);
  s_read_ret = 0;
  prv_assert_sense(s_rw, SENSE_MEDIUM_ERROR, 0x11, 0);
}

PBL_TEST(usb_msc, read_fails_after_first_buffer) {
  uint8_t cb[10];

  prv_rw_cb(cb, 0x28, 0U, 6U);
  prv_cbw(s_rw, 6U * SECTOR, true, cb, sizeof(cb));
  // Both buffers are read ahead; the third read fails
  s_read_ret = -EIO;
  pbl_test_assert_eq(prv_in(nullptr), 1024);
  pbl_test_assert_eq(prv_in(nullptr), 1024);
  prv_csw(1024U, CSW_FAILED);
}

PBL_TEST(usb_msc, write) {
  uint8_t cb[10];
  uint8_t in[3 * SECTOR];

  for (size_t i = 0U; i < sizeof(in); i++) {
    in[i] = (uint8_t)(0xa5U ^ i);
  }

  prv_rw_cb(cb, 0x2a, 5U, 3U);
  prv_cbw(s_rw, sizeof(in), false, cb, sizeof(cb));
  pbl_test_assert_eq(s_queued[0][1], 1024);
  prv_out(in, 1024);
  pbl_test_assert_eq(s_queued[0][1], 512);
  prv_out(&in[1024], 512);
  prv_csw(0U, CSW_PASSED);

  pbl_test_assert_mem_eq(&s_data[5U * SECTOR], in, sizeof(in));
  pbl_test_assert_eq(s_data[8U * SECTOR], prv_pattern(8U * SECTOR));
}

PBL_TEST(usb_msc, write_protected) {
  uint8_t cb[10];
  uint8_t in[SECTOR] = {0};

  prv_rw_cb(cb, 0x2a, 0U, 1U);
  prv_cbw(s_ro, sizeof(in), false, cb, sizeof(cb));
  // The data the host sends anyway is dropped
  prv_out(in, sizeof(in));
  prv_csw(SECTOR, CSW_FAILED);
  prv_assert_sense(s_ro, SENSE_DATA_PROTECT, 0x27, 0);
  pbl_test_assert_eq(s_data[0], prv_pattern(0U));
}

PBL_TEST(usb_msc, drain_short_packet) {
  uint8_t cb[10];
  uint8_t in[CBW_BUF] = {0};

  // The host sends less than it announced
  prv_rw_cb(cb, 0x2a, 0U, 1U);
  prv_cbw(s_ro, 2U * CBW_BUF, false, cb, sizeof(cb));
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);
  prv_out(in, 100);
  prv_csw(2U * CBW_BUF, CSW_FAILED);
}

PBL_TEST(usb_msc, write_disk_fails) {
  uint8_t cb[10];
  uint8_t in[4 * SECTOR] = {0};

  s_write_ret = -EIO;
  prv_rw_cb(cb, 0x2a, 0U, 4U);
  prv_cbw(s_rw, sizeof(in), false, cb, sizeof(cb));
  prv_out(in, 1024);
  // The rest is received and dropped
  prv_out(&in[1024], 1024);
  prv_csw(0U, CSW_FAILED);
  s_write_ret = 0;
  prv_assert_sense(s_rw, SENSE_MEDIUM_ERROR, 0x0c, 0);
}

PBL_TEST(usb_msc, write_short_packet) {
  uint8_t cb[10];
  uint8_t in[2 * SECTOR] = {0};

  prv_rw_cb(cb, 0x2a, 0U, 2U);
  prv_cbw(s_rw, sizeof(in), false, cb, sizeof(cb));
  // Not a whole sector: the write fails
  prv_out(in, 100);
  prv_csw(2U * SECTOR - 100U, CSW_FAILED);
  pbl_test_assert_eq(s_data[0], prv_pattern(0U));
}

PBL_TEST(usb_msc, phase_errors) {
  const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
  uint8_t cb[10];
  uint8_t in[CBW_BUF] = {0};

  // The host sends data for a command that returns some
  prv_cbw(s_rw, 36U, false, inquiry, sizeof(inquiry));
  prv_out(in, 36);
  prv_csw(36U, CSW_PHASE_ERROR);

  // The host expects less than the command moves
  prv_rw_cb(cb, 0x28, 0U, 2U);
  prv_cbw(s_rw, SECTOR, true, cb, sizeof(cb));
  pbl_test_assert(s_ep_halted[1][1]);
  prv_csw(SECTOR, CSW_PHASE_ERROR);
}

PBL_TEST(usb_msc, out_data_for_empty_in_command) {
  const uint8_t inquiry[6] = {0x12, 0, 0, 0, 0, 0};
  const uint8_t tur[6] = {0x00};
  uint8_t in[CBW_BUF] = {0};

  // Nothing to return: the data the host sends is dropped
  prv_cbw(s_rw, 36U, false, inquiry, sizeof(inquiry));
  prv_out(in, 36);
  prv_csw(36U, CSW_PASSED);

  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, start_stop) {
  const uint8_t tur[6] = {0x00};
  const uint8_t eject[6] = {0x1b, 0, 0, 0, 0x02, 0};
  const uint8_t load[6] = {0x1b, 0, 0, 0, 0x03, 0};
  const uint8_t stop[6] = {0x1b, 0, 0, 0, 0x00, 0};
  const uint8_t prevent[6] = {0x1e, 0, 0, 0, 0x01, 0};
  const uint8_t allow[6] = {0x1e, 0, 0, 0, 0x00, 0};

  prv_cmd(s_rw, stop, sizeof(stop), CSW_PASSED);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);

  prv_cmd(s_rw, prevent, sizeof(prevent), CSW_PASSED);
  prv_cmd(s_rw, eject, sizeof(eject), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_ILLEGAL_REQUEST, 0x53, 0x02);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);

  prv_cmd(s_rw, allow, sizeof(allow), CSW_PASSED);
  prv_cmd(s_rw, eject, sizeof(eject), CSW_PASSED);
  pbl_test_assert_eq(s_sync_count, 1);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_NOT_READY, 0x3a, 0);
  // The other unit stays
  prv_cmd(s_ro, tur, sizeof(tur), CSW_PASSED);

  prv_cmd(s_rw, load, sizeof(load), CSW_PASSED);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);

  // A new configuration brings the medium back
  prv_cmd(s_rw, eject, sizeof(eject), CSW_PASSED);
  pbl_test_assert_eq(prv_configure(0U), 0);
  pbl_test_assert_eq(prv_configure(1U), 0);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, new_medium_is_a_unit_attention) {
  const uint8_t tur[6] = {0x00};
  const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
  const uint8_t eject[6] = {0x1b, 0, 0, 0, 0x02, 0};
  uint8_t cb[10];
  uint8_t out[36];

  prv_media(false);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_NOT_READY, 0x3a, 0);

  // An inquiry leaves the unit attention for the next command, of each unit
  prv_media(true);
  prv_cbw(s_rw, sizeof(out), true, inquiry, sizeof(inquiry));
  pbl_test_assert_eq(prv_in(out), 36);
  prv_csw(0U, CSW_PASSED);
  prv_rw_cb(cb, 0x28, 0U, 1U);
  prv_cbw(s_rw, SECTOR, true, cb, sizeof(cb));
  prv_csw(SECTOR, CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_UNIT_ATTENTION, 0x28, 0);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
  prv_cmd(s_ro, tur, sizeof(tur), CSW_FAILED);
  prv_cmd(s_ro, tur, sizeof(tur), CSW_PASSED);

  // A request for the sense data takes it, once
  prv_media(true);
  prv_assert_sense(s_rw, SENSE_UNIT_ATTENTION, 0x28, 0);
  prv_assert_sense(s_rw, 0, 0, 0);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);

  // A medium that went again is only missing
  prv_media(true);
  prv_media(false);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_NOT_READY, 0x3a, 0);

  // A new medium is loaded, whatever the host ejected
  prv_media(true);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_FAILED);
  prv_cmd(s_rw, eject, sizeof(eject), CSW_PASSED);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_FAILED);
  prv_media(true);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_UNIT_ATTENTION, 0x28, 0);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);

  // A new configuration starts without one
  prv_media(true);
  pbl_test_assert_eq(prv_configure(0U), 0);
  pbl_test_assert_eq(prv_configure(1U), 0);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, synchronize_cache) {
  const uint8_t cb[10] = {0x35};

  prv_cmd(s_rw, cb, sizeof(cb), CSW_PASSED);
  pbl_test_assert_eq(s_sync_count, 1);

  s_sync_ret = -EIO;
  prv_cmd(s_rw, cb, sizeof(cb), CSW_FAILED);
  prv_assert_sense(s_rw, SENSE_MEDIUM_ERROR, 0x0c, 0);

  s_info_ret = -EIO;
  prv_cmd(s_rw, cb, sizeof(cb), CSW_FAILED);
  pbl_test_assert_eq(s_sync_count, 2);
}

PBL_TEST(usb_msc, invalid_cbw) {
  const uint8_t tur[6] = {0x00};
  uint8_t cbw[31] = {0};

  // Wrong signature: both endpoints halt until a reset
  pbl_put_le32(0x12345678U, &cbw[0]);
  cbw[14] = 6U;
  prv_cbw_raw(cbw, sizeof(cbw));
  pbl_test_assert(s_ep_halted[0][1]);
  pbl_test_assert(s_ep_halted[1][1]);
  pbl_test_assert_eq(s_queued[1][1], -1);

  // The host cannot clear them
  pbl_test_assert_eq(prv_clear_halt(EP_IN), 0);
  pbl_test_assert(s_ep_halted[1][1]);

  // A reset requeues the CBW, the halts stay until cleared
  pbl_test_assert_eq(prv_class(PBL_USB_DIR_IN, 0xff, 0U, 0U), -1);
  pbl_test_assert_eq(prv_class(0U, 0xff, 0U, 1U), -1);
  pbl_test_assert_eq(prv_class(0U, 0xff, 0U, 0U), 0);
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);
  pbl_test_assert(s_ep_halted[0][1]);
  pbl_test_assert(s_ep_halted[1][1]);
  pbl_test_assert_eq(prv_clear_halt(EP_IN), 0);
  pbl_test_assert_eq(prv_clear_halt(EP_OUT), 0);
  pbl_test_assert(!s_ep_halted[0][1]);
  pbl_test_assert(!s_ep_halted[1][1]);

  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, invalid_cbw_fields) {
  const uint8_t tur[6] = {0x00};
  // Short, reserved flags, no such unit, no command block, too long a command block
  const struct {
    int len;
    uint8_t flags;
    uint8_t lun;
    uint8_t cb_len;
  } cases[] = {
    {30, 0U, 0U, 6U}, {31, 0x40U, 0U, 6U}, {31, 0U, 2U, 6U}, {31, 0U, 0U, 0U}, {31, 0U, 0U, 17U},
  };

  for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); i++) {
    uint8_t cbw[31] = {0};

    pbl_put_le32(0x43425355U, &cbw[0]);
    cbw[12] = cases[i].flags;
    cbw[13] = cases[i].lun;
    cbw[14] = cases[i].cb_len;
    prv_cbw_raw(cbw, cases[i].len);
    pbl_test_assert(s_ep_halted[0][1]);
    pbl_test_assert_eq(prv_class(0U, 0xff, 0U, 0U), 0);
    pbl_test_assert_eq(prv_clear_halt(EP_IN), 0);
    pbl_test_assert_eq(prv_clear_halt(EP_OUT), 0);
  }

  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

static void prv_reset_now(void) {
  pbl_test_assert_eq(prv_class(0U, 0xff, 0U, 0U), 0);
}

PBL_TEST(usb_msc, reset_during_read) {
  const uint8_t tur[6] = {0x00};
  uint8_t cb[10];

  // A reset while the disk reads: what it read is dropped
  s_disk_hook = prv_reset_now;
  prv_rw_cb(cb, 0x28, 0U, 1U);
  prv_cbw(s_rw, SECTOR, true, cb, sizeof(cb));
  pbl_test_assert_eq(s_queued[1][1], -1);
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);

  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, reset_during_write) {
  const uint8_t tur[6] = {0x00};
  uint8_t cb[10];
  uint8_t in[SECTOR] = {0};

  s_disk_hook = prv_reset_now;
  prv_rw_cb(cb, 0x2a, 0U, 1U);
  prv_cbw(s_rw, SECTOR, false, cb, sizeof(cb));
  prv_out(in, SECTOR);
  pbl_test_assert_eq(s_queued[1][1], -1);
  pbl_test_assert_eq(s_queued[0][1], CBW_BUF);

  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, failed_transfers_ignored) {
  const uint8_t tur[6] = {0x00};

  s_cb->xfer_done(UDC, EP_OUT, -ECONNABORTED, nullptr);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);

  // Stray completions while waiting for a CBW
  s_cb->xfer_done(UDC, EP_IN, 13, nullptr);
  prv_cmd(s_rw, tur, sizeof(tur), CSW_PASSED);
}

PBL_TEST(usb_msc, prevent_cleared_by_configuration) {
  const uint8_t eject[6] = {0x1b, 0, 0, 0, 0x02, 0};
  const uint8_t prevent[6] = {0x1e, 0, 0, 0, 0x01, 0};

  prv_cmd(s_rw, prevent, sizeof(prevent), CSW_PASSED);
  pbl_test_assert_eq(prv_configure(0U), 0);
  pbl_test_assert_eq(prv_configure(1U), 0);
  prv_cmd(s_rw, eject, sizeof(eject), CSW_PASSED);
}
