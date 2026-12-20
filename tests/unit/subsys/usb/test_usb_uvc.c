/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_udc.h"

#include <setjmp.h>
#include <stddef.h>

#include <pbl/drivers/camera.h>
#include <pbl/kernel/sem.h>
#include <pbl/usb/uvc.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#define EP_IN 0x81U

#define IFACE_VC 0U
#define IFACE_VS 1U

#define SET_CUR  0x01U
#define GET_CUR  0x81U
#define GET_MIN  0x82U
#define GET_LEN  0x85U
#define GET_INFO 0x86U
#define GET_DEF  0x87U

#define PROBE  0x0100U
#define COMMIT 0x0200U
#define ERROR  0x0200U

#define PROBE_LEN 34U
#define PAYLOAD   CONFIG_USB_UVC_PAYLOAD_SIZE
#define HDR_LEN   2U

#define QVGA_SIZE  (320U * 240U * 2U)
#define QQVGA_SIZE (160U * 120U * 2U)

// The descriptors of the function, after the 9 bytes of the configuration
#define OFF_IAD       9U
#define OFF_VC        17U
#define OFF_VC_HEADER 26U
#define OFF_VS        66U
#define OFF_VS_HEADER 75U
#define OFF_FORMAT    91U
#define OFF_FRAMES    118U
#define FRAME_LEN     30U
#define OFF_RGB       184U
#define OFF_MJPEG     247U

#define FORMAT_YUYV  1U
#define FORMAT_RGB   2U
#define FORMAT_MJPEG 3U

#define VGA_PIXELS (640U * 480U)

static const struct pbl_camera_mode s_modes[] = {
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_YUYV},
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_RGB565},
  {.width = 640U, .height = 480U, .format = PBL_CAMERA_FORMAT_YUYV},
  {.width = 640U, .height = 480U, .format = PBL_CAMERA_FORMAT_JPEG},
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_RGB565_BE},
  {.width = 160U, .height = 120U, .format = PBL_CAMERA_FORMAT_YUYV},
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_JPEG},
};

static const struct pbl_camera *const s_camera = (const struct pbl_camera *)&s_modes;

PBL_USB_UVC_CAMERA_DEFINE(camera, s_camera, QVGA_SIZE);

// The camera: frames to give before it runs the next of its hooks, and then has none
static struct {
  struct pbl_camera_mode mode;
  struct pbl_camera_buffer *queued[PBL_USB_UVC_NUM_BUFFERS];
  size_t num_queued;
  bool started;
  unsigned int starts;
  unsigned int stops;
  unsigned int frames;
  unsigned int left;
  int dequeue_ret;
  void (*hooks[2])(void);
} s_cam;

// What the host received on the endpoint
static struct {
  uint8_t data[2U * QVGA_SIZE];
  size_t len;
  unsigned int payloads;
  unsigned int frames;
  // The frame identifier of each frame
  uint8_t fid[4];
  // Payloads the host takes before it stops capturing, with one in flight, or 0
  unsigned int stop_after;
  unsigned int zlps;
} s_host;

static pbl_thread_entry_t s_thread_entry;
static jmp_buf s_thread_idle;
static struct {
  struct pbl_sem *sem;
  uint32_t count;
} s_sems[4];

static uint8_t prv_pattern(unsigned int frame, size_t i) {
  return (uint8_t)(i * 13U + (i >> 8) + frame);
}

size_t pbl_camera_frame_size(const struct pbl_camera_mode *mode) {
  size_t pixels = (size_t)mode->width * mode->height;

  return (mode->format == PBL_CAMERA_FORMAT_JPEG) ? pixels : pixels * 2U;
}

const char *pbl_camera_format_name(enum pbl_camera_format format) {
  return "format";
}

// A JPEG frame is of a size of its own, a multiple of the packet size for some
static size_t prv_frame_len(unsigned int frame) {
  if (s_cam.mode.format != PBL_CAMERA_FORMAT_JPEG) {
    return pbl_camera_frame_size(&s_cam.mode);
  }

  return (frame % 2U == 0U) ? 5001U + frame : 2U * 64U - HDR_LEN;
}

int pbl_camera_get_modes(const struct pbl_camera *cam, const struct pbl_camera_mode **modes,
                         size_t *num_modes) {
  pbl_test_assert(cam == s_camera);
  *modes = s_modes;
  *num_modes = PBL_ARRAY_SIZE(s_modes);
  return 0;
}

int pbl_camera_set_mode(const struct pbl_camera *cam, const struct pbl_camera_mode *mode) {
  pbl_test_assert(!s_cam.started);
  s_cam.mode = *mode;
  return 0;
}

int pbl_camera_enqueue(const struct pbl_camera *cam, struct pbl_camera_buffer *buf) {
  pbl_test_assert(s_cam.num_queued < PBL_USB_UVC_NUM_BUFFERS);
  pbl_test_assert(s_cam.mode.format == PBL_CAMERA_FORMAT_JPEG ||
                  buf->size >= pbl_camera_frame_size(&s_cam.mode));
  s_cam.queued[s_cam.num_queued++] = buf;
  return 0;
}

int pbl_camera_start(const struct pbl_camera *cam) {
  pbl_test_assert(!s_cam.started);
  s_cam.started = true;
  s_cam.starts++;
  return 0;
}

int pbl_camera_stop(const struct pbl_camera *cam) {
  s_cam.started = false;
  s_cam.num_queued = 0U;
  s_cam.stops++;
  return 0;
}

int pbl_camera_dequeue(const struct pbl_camera *cam, struct pbl_camera_buffer **buf,
                       pbl_timeout_t timeout) {
  uint8_t *data;

  pbl_test_assert(s_cam.started);
  if (s_cam.dequeue_ret != 0) {
    return s_cam.dequeue_ret;
  }

  if (s_cam.left == 0U) {
    void (*hook)(void) = s_cam.hooks[0];

    s_cam.hooks[0] = s_cam.hooks[1];
    s_cam.hooks[1] = nullptr;
    if (hook != nullptr) {
      hook();
    } else {
      longjmp(s_thread_idle, 1);
    }
    return -EAGAIN;
  }

  pbl_test_assert(s_cam.num_queued > 0U);
  *buf = s_cam.queued[0];
  s_cam.queued[0] = s_cam.queued[1];
  s_cam.num_queued--;

  data = (*buf)->data;
  (*buf)->bytesused = prv_frame_len(s_cam.frames);
  for (size_t i = 0U; i < (*buf)->bytesused; i++) {
    data[i] = prv_pattern(s_cam.frames, i);
  }
  s_cam.frames++;
  s_cam.left--;

  return 0;
}

int pbl_thread_create(struct pbl_thread *t, const struct pbl_thread_attr *attr) {
  // The stack's own thread is the work queue the fake runs in place
  if (attr->entry != pbl_workq_thread) {
    s_thread_entry = attr->entry;
  }
  return 0;
}

static uint32_t *prv_sem(struct pbl_sem *s) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_sems); i++) {
    if (s_sems[i].sem == s || s_sems[i].sem == nullptr) {
      s_sems[i].sem = s;
      return &s_sems[i].count;
    }
  }
  pbl_test_assert(false);
  return nullptr;
}

void pbl_sem_give(struct pbl_sem *s) {
  *prv_sem(s) = 1U;
}

static void prv_stop_hook(void);

// The host takes the transfer the endpoint holds, as the controller's interrupt reports
static bool prv_host_take(void) {
  int len = s_queued[1][1];
  const uint8_t *buf = s_queued_buf[1][1];

  if (len < 0) {
    return false;
  }
  s_queued[1][1] = -1;

  if (s_host.stop_after != 0U && s_host.payloads == s_host.stop_after) {
    s_host.stop_after = 0U;
    prv_stop_hook();
    return true;
  }

  if (len == 0) {
    s_host.zlps++;
  } else {
    pbl_test_assert(len >= (int)HDR_LEN && len <= (int)PAYLOAD);
    pbl_test_assert_eq(buf[0], HDR_LEN);
    pbl_test_assert((buf[1] & 0x80U) != 0U);
    pbl_test_assert(s_host.frames < PBL_ARRAY_SIZE(s_host.fid));
    s_host.fid[s_host.frames] = buf[1] & 0x01U;
    pbl_test_assert(s_host.len + (size_t)len - HDR_LEN <= sizeof(s_host.data));
    memcpy(&s_host.data[s_host.len], &buf[HDR_LEN], (size_t)len - HDR_LEN);
    s_host.len += (size_t)len - HDR_LEN;
    s_host.payloads++;
    if ((buf[1] & 0x02U) != 0U) {
      s_host.frames++;
    }
  }

  s_cb->xfer_done(UDC, EP_IN, len, nullptr);

  return true;
}

// A thread that would block lets the host take a transfer, or goes back to the test
int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  uint32_t *count = prv_sem(s);

  if (*count == 0U && !prv_host_take() && pbl_timeout_is_forever(timeout)) {
    longjmp(s_thread_idle, 1);
  }

  if (*count == 0U) {
    return -EAGAIN;
  }

  *count = 0U;

  return 0;
}

// Runs the thread of the function until it has nothing left to do
static void prv_thread_run(void) {
  pbl_test_assert(s_thread_entry != nullptr);
  if (setjmp(s_thread_idle) == 0) {
    s_thread_entry(nullptr);
  }
}

static int prv_configure(uint16_t config) {
  return prv_request(PBL_USB_TYPE_STANDARD, PBL_USB_REQ_SET_CONFIGURATION, config, 0U, 0U);
}

static int prv_get(uint8_t req, uint16_t control, uint16_t iface, uint16_t length) {
  return prv_request_in(PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, req, control, iface, length);
}

static int prv_set(uint16_t control, uint8_t format, uint8_t frame, uint16_t length) {
  uint8_t probe[PROBE_LEN] = {0};

  probe[2] = format;
  probe[3] = frame;

  return prv_request_out(PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, SET_CUR, control, IFACE_VS,
                         probe, length);
}

static int prv_clear_halt(void) {
  return prv_request(PBL_USB_RECIP_ENDPOINT, PBL_USB_REQ_CLEAR_FEATURE,
                     PBL_USB_FEATURE_ENDPOINT_HALT, EP_IN, 0U);
}

static void prv_stop_hook(void) {
  pbl_test_assert_eq(prv_clear_halt(), 0);
}

static void prv_assert_frame(size_t off, unsigned int frame, size_t size) {
  for (size_t i = 0U; i < size; i++) {
    pbl_test_assert_eq(s_host.data[off + i], prv_pattern(frame, i));
  }
}

PBL_TEST_SETUP(usb_uvc) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);

  s_cam = (typeof(s_cam)){0};
  s_host = (typeof(s_host)){0};
  memset(s_sems, 0, sizeof(s_sems));
  memset(s_queued, 0xff, sizeof(s_queued));
  pbl_test_assert_eq(prv_configure(0U), 0);
  pbl_test_assert_eq(prv_configure(1U), 0);
}

PBL_TEST(usb_uvc, descriptor) {
  // The modes of a format the host has, by format: the uncompressed ones whose frames fit
  int len = 9 + 66 + 16 + (27 + 2 * 30 + 6) + (27 + 30 + 6) + (11 + 2 * 30 + 6) + 7;

  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U), len);
  pbl_test_assert_eq(prv_le16(2U), len);
  pbl_test_assert_eq(s_in[4], 2);

  pbl_test_assert_eq(s_in[OFF_IAD + 1U], PBL_USB_DESC_IAD);
  pbl_test_assert_eq(s_in[OFF_IAD + 3U], 2);
  pbl_test_assert_eq(s_in[OFF_IAD + 4U], 0x0e);
  pbl_test_assert_eq(s_in[OFF_IAD + 5U], 0x03);

  pbl_test_assert_eq(s_in[OFF_VC + 2U], IFACE_VC);
  pbl_test_assert_eq(s_in[OFF_VC + 6U], 0x01);
  pbl_test_assert_eq(prv_le16(OFF_VC_HEADER + 3U), 0x0110);
  pbl_test_assert_eq(prv_le16(OFF_VC_HEADER + 5U), 13 + 18 + 9);
  pbl_test_assert_eq(s_in[OFF_VC_HEADER + 12U], IFACE_VS);

  // The header of the streaming interface, with a byte of controls per format
  pbl_test_assert_eq(s_in[OFF_VS + 2U], IFACE_VS);
  pbl_test_assert_eq(s_in[OFF_VS + 4U], 1);
  pbl_test_assert_eq(s_in[OFF_VS + 6U], 0x02);
  pbl_test_assert_eq(s_in[OFF_VS_HEADER], 13 + 3);
  pbl_test_assert_eq(s_in[OFF_VS_HEADER + 3U], 3);
  pbl_test_assert_eq(prv_le16(OFF_VS_HEADER + 4U), len - 7 - (int)OFF_VS_HEADER);
  pbl_test_assert_eq(s_in[OFF_VS_HEADER + 6U], EP_IN);

  pbl_test_assert_eq(s_in[OFF_FORMAT + 2U], 0x04);
  pbl_test_assert_eq(s_in[OFF_FORMAT + 3U], FORMAT_YUYV);
  pbl_test_assert_eq(s_in[OFF_FORMAT + 4U], 2);
  pbl_test_assert_mem_eq(&s_in[OFF_FORMAT + 5U], "YUY2", 4U);
  pbl_test_assert_eq(s_in[OFF_FORMAT + 21U], 16);

  // A frame every 153.6 ms at full speed, in units of 100 ns
  pbl_test_assert_eq(s_in[OFF_FRAMES + 2U], 0x05);
  pbl_test_assert_eq(s_in[OFF_FRAMES + 3U], 1);
  pbl_test_assert_eq(prv_le16(OFF_FRAMES + 5U), 320);
  pbl_test_assert_eq(prv_le16(OFF_FRAMES + 7U), 240);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_FRAMES + 9U]), 8000000U);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_FRAMES + 17U]), QVGA_SIZE);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_FRAMES + 21U]), 1536000U);
  pbl_test_assert_eq(s_in[OFF_FRAMES + 25U], 1);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_FRAMES + 26U]), 1536000U);

  pbl_test_assert_eq(s_in[OFF_FRAMES + FRAME_LEN + 3U], 2);
  pbl_test_assert_eq(prv_le16(OFF_FRAMES + FRAME_LEN + 5U), 160);
  pbl_test_assert_eq(prv_le16(OFF_FRAMES + FRAME_LEN + 7U), 120);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_FRAMES + FRAME_LEN + 21U]), 384000U);

  pbl_test_assert_eq(s_in[OFF_RGB - 6U + 2U], 0x0d);

  // RGB565, not the big-endian one
  pbl_test_assert_eq(s_in[OFF_RGB + 3U], FORMAT_RGB);
  pbl_test_assert_eq(s_in[OFF_RGB + 4U], 1);
  pbl_test_assert_mem_eq(&s_in[OFF_RGB + 5U], "RGBP", 4U);
  pbl_test_assert_eq(prv_le16(OFF_RGB + 27U + 5U), 320);

  // The JPEG modes, whatever their size: a frame is of a buffer at most, 30 of them per second
  pbl_test_assert_eq(s_in[OFF_MJPEG], 11);
  pbl_test_assert_eq(s_in[OFF_MJPEG + 2U], 0x06);
  pbl_test_assert_eq(s_in[OFF_MJPEG + 3U], FORMAT_MJPEG);
  pbl_test_assert_eq(s_in[OFF_MJPEG + 4U], 2);
  pbl_test_assert_eq(s_in[OFF_MJPEG + 11U + 2U], 0x07);
  pbl_test_assert_eq(s_in[OFF_MJPEG + 11U + 3U], 1);
  pbl_test_assert_eq(prv_le16(OFF_MJPEG + 11U + 5U), 640);
  pbl_test_assert_eq(prv_le16(OFF_MJPEG + 11U + 7U), 480);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_MJPEG + 11U + 17U]), QVGA_SIZE);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_MJPEG + 11U + 21U]), 333333U);
  pbl_test_assert_eq(prv_le16(OFF_MJPEG + 11U + FRAME_LEN + 5U), 320);
  pbl_test_assert_eq(pbl_get_le32(&s_in[OFF_MJPEG + 11U + FRAME_LEN + 17U]), 320U * 240U);

  // The endpoint, after the colors of the last format
  pbl_test_assert_eq(s_in[len - 7 - 6 + 2], 0x0d);
  pbl_test_assert_eq(s_in[len - 7 + 1], PBL_USB_DESC_ENDPOINT);
  pbl_test_assert_eq(s_in[len - 7 + 2], EP_IN);
  pbl_test_assert_eq(s_in[len - 7 + 3], PBL_UDC_EP_BULK);

  // The name, after the manufacturer and the product
  pbl_test_assert_eq(s_in[OFF_IAD + 7U], 3);
  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_STRING, 3U), 2 + 2 * 6);
  prv_assert_utf16(2U, 12U, "Camera");
}

PBL_TEST(usb_uvc, negotiation) {
  pbl_test_assert_eq(prv_get(GET_LEN, PROBE, IFACE_VS, 2U), 2);
  pbl_test_assert_eq(prv_le16(0U), PROBE_LEN);
  pbl_test_assert_eq(prv_get(GET_INFO, PROBE, IFACE_VS, 1U), 1);
  pbl_test_assert_eq(s_in[0], 0x03);

  pbl_test_assert_eq(prv_get(GET_DEF, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[2], 1);
  pbl_test_assert_eq(s_in[3], 1);
  pbl_test_assert_eq(pbl_get_le32(&s_in[4]), 1536000U);
  pbl_test_assert_eq(pbl_get_le32(&s_in[18]), QVGA_SIZE);
  pbl_test_assert_eq(pbl_get_le32(&s_in[22]), PAYLOAD);

  pbl_test_assert_eq(prv_set(PROBE, 1U, 2U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[3], 2);
  pbl_test_assert_eq(pbl_get_le32(&s_in[4]), 384000U);
  pbl_test_assert_eq(pbl_get_le32(&s_in[18]), QQVGA_SIZE);
  pbl_test_assert_eq(prv_get(GET_MIN, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[3], 2);

  // A host of UVC 1.0 sends and reads the first 26 bytes
  pbl_test_assert_eq(prv_set(PROBE, 1U, 1U, 26U), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, 26U), 26);
  pbl_test_assert_eq(s_in[3], 1);

  // The other formats: a compressed frame is of a buffer at most
  pbl_test_assert_eq(prv_set(PROBE, FORMAT_MJPEG, 1U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[2], FORMAT_MJPEG);
  pbl_test_assert_eq(s_in[3], 1);
  pbl_test_assert_eq(pbl_get_le32(&s_in[4]), 333333U);
  pbl_test_assert_eq(pbl_get_le32(&s_in[18]), QVGA_SIZE);
  pbl_test_assert(VGA_PIXELS > QVGA_SIZE);

  // A frame the format lacks becomes its first one, a format the function lacks the first one
  pbl_test_assert_eq(prv_set(PROBE, FORMAT_YUYV, 9U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[3], 1);
  pbl_test_assert_eq(prv_set(PROBE, FORMAT_RGB, 2U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[2], FORMAT_RGB);
  pbl_test_assert_eq(s_in[3], 1);
  pbl_test_assert_eq(prv_set(PROBE, 9U, 2U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[2], 1);
  pbl_test_assert_eq(s_in[3], 1);

  // Probing commits nothing, and starts no stream
  pbl_test_assert_eq(prv_set(PROBE, 1U, 2U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_get(GET_CUR, COMMIT, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(s_in[3], 1);
  prv_thread_run();
  pbl_test_assert_eq(s_cam.starts, 0U);
}

PBL_TEST(usb_uvc, errors) {
  pbl_test_assert_eq(prv_get(GET_CUR, ERROR, IFACE_VC, 1U), 1);
  pbl_test_assert_eq(s_in[0], 0);

  // A control the streaming interface lacks, then a request the probe lacks
  pbl_test_assert_eq(prv_get(GET_CUR, 0x0300U, IFACE_VS, PROBE_LEN), -1);
  pbl_test_assert_eq(prv_get(GET_CUR, ERROR, IFACE_VC, 1U), 1);
  pbl_test_assert_eq(s_in[0], 0x06);

  pbl_test_assert_eq(prv_get(0x84U, PROBE, IFACE_VS, PROBE_LEN), -1);
  pbl_test_assert_eq(prv_get(GET_CUR, ERROR, IFACE_VC, 1U), 1);
  pbl_test_assert_eq(s_in[0], 0x07);

  // A probe that is too short or too long
  pbl_test_assert_eq(
      prv_request(PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, SET_CUR, PROBE, IFACE_VS, 8U), -1);
  pbl_test_assert_eq(
      prv_request(PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, SET_CUR, PROBE, IFACE_VS, 48U), -1);

  // A request that succeeds clears the error
  pbl_test_assert_eq(prv_get(GET_CUR, PROBE, IFACE_VS, PROBE_LEN), PROBE_LEN);
  pbl_test_assert_eq(prv_get(GET_CUR, ERROR, IFACE_VC, 1U), 1);
  pbl_test_assert_eq(s_in[0], 0);

  // The terminals have no control
  pbl_test_assert_eq(prv_get(GET_CUR, 0x0100U, (1U << 8) | IFACE_VC, 1U), -1);
}

PBL_TEST(usb_uvc, stream) {
  size_t payloads = (QVGA_SIZE + PAYLOAD - HDR_LEN - 1U) / (PAYLOAD - HDR_LEN);

  pbl_test_assert_eq(prv_set(PROBE, 1U, 1U, PROBE_LEN), 0);
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 1U, PROBE_LEN), 0);

  // Two frames, then the host stops capturing
  s_cam.left = 2U;
  s_cam.hooks[0] = prv_stop_hook;
  prv_thread_run();

  pbl_test_assert_eq(s_cam.starts, 1U);
  pbl_test_assert_eq(s_cam.stops, 1U);
  pbl_test_assert_eq(s_cam.mode.width, 320);
  pbl_test_assert_eq(s_cam.mode.format, PBL_CAMERA_FORMAT_YUYV);
  pbl_test_assert_eq(s_host.frames, 2U);
  pbl_test_assert_eq(s_host.payloads, 2U * payloads);
  pbl_test_assert_eq(s_host.len, 2U * QVGA_SIZE);
  prv_assert_frame(0U, 0U, QVGA_SIZE);
  prv_assert_frame(QVGA_SIZE, 1U, QVGA_SIZE);
  pbl_test_assert(s_host.fid[0] != s_host.fid[1]);
  pbl_test_assert_eq(s_queued[1][1], -1);

  // The other frame size
  s_host = (typeof(s_host)){0};
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 2U, PROBE_LEN), 0);
  s_cam.left = 1U;
  s_cam.hooks[0] = prv_stop_hook;
  prv_thread_run();

  pbl_test_assert_eq(s_cam.starts, 2U);
  pbl_test_assert_eq(s_cam.stops, 2U);
  pbl_test_assert_eq(s_cam.mode.width, 160);
  pbl_test_assert_eq(s_host.frames, 1U);
  pbl_test_assert_eq(s_host.len, QQVGA_SIZE);
  prv_assert_frame(0U, 2U, QQVGA_SIZE);
}

PBL_TEST(usb_uvc, mjpeg) {
  pbl_test_assert_eq(prv_set(COMMIT, FORMAT_MJPEG, 1U, PROBE_LEN), 0);

  // Frames of their own sizes: the second one fills its packets, and ends with an empty one
  s_cam.left = 2U;
  s_cam.hooks[0] = prv_stop_hook;
  prv_thread_run();

  pbl_test_assert_eq(s_cam.mode.width, 640);
  pbl_test_assert_eq(s_cam.mode.format, PBL_CAMERA_FORMAT_JPEG);
  pbl_test_assert_eq(s_host.frames, 2U);
  pbl_test_assert_eq(s_host.payloads, 3U);
  pbl_test_assert_eq(s_host.zlps, 1U);
  pbl_test_assert_eq(s_host.len, 5001U + 2U * 64U - HDR_LEN);
  prv_assert_frame(0U, 0U, 5001U);
  prv_assert_frame(5001U, 1U, 2U * 64U - HDR_LEN);
  pbl_test_assert(s_host.fid[0] != s_host.fid[1]);
}

PBL_TEST(usb_uvc, stop_ends_frame) {
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 1U, PROBE_LEN), 0);

  // The host stops with the fourth payload of the frame in flight
  s_cam.left = 1U;
  s_host.stop_after = 3U;
  prv_thread_run();

  pbl_test_assert_eq(s_host.payloads, 3U);
  pbl_test_assert_eq(s_host.frames, 0U);
  pbl_test_assert_eq(s_cam.stops, 1U);
  pbl_test_assert(!s_cam.started);
  pbl_test_assert(s_enabled_eps[1][1]);
  pbl_test_assert_eq(s_queued[1][1], -1);

  // The next capture starts with a whole frame
  s_host = (typeof(s_host)){0};
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 2U, PROBE_LEN), 0);
  s_cam.left = 1U;
  s_cam.hooks[0] = prv_stop_hook;
  prv_thread_run();

  pbl_test_assert_eq(s_host.frames, 1U);
  prv_assert_frame(0U, 1U, QQVGA_SIZE);
}

static void prv_unconfigure_hook(void) {
  pbl_test_assert_eq(prv_configure(0U), 0);
}

PBL_TEST(usb_uvc, unconfigured_stops) {
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 1U, PROBE_LEN), 0);
  s_cam.left = 1U;
  s_cam.hooks[0] = prv_unconfigure_hook;
  prv_thread_run();

  pbl_test_assert_eq(s_cam.starts, 1U);
  pbl_test_assert_eq(s_cam.stops, 1U);
  pbl_test_assert(!s_cam.started);

  // The host commits again once it configures the device
  pbl_test_assert_eq(prv_configure(1U), 0);
  prv_thread_run();
  pbl_test_assert_eq(s_cam.starts, 1U);
}

static void prv_suspend_hook(void) {
  s_cb->event(UDC, PBL_UDC_EVENT_SUSPEND, nullptr, nullptr);
}

PBL_TEST(usb_uvc, suspend_stops) {
  // A bus the host never reset has no suspend to report
  s_cb->event(UDC, PBL_UDC_EVENT_RESET, nullptr, nullptr);
  pbl_test_assert_eq(prv_configure(1U), 0);

  pbl_test_assert_eq(prv_set(COMMIT, 1U, 2U, PROBE_LEN), 0);
  s_cam.left = 1U;
  s_cam.hooks[0] = prv_suspend_hook;
  prv_thread_run();

  pbl_test_assert_eq(s_cam.stops, 1U);
  pbl_test_assert(!s_cam.started);
  s_cb->event(UDC, PBL_UDC_EVENT_RESUME, nullptr, nullptr);
}

static void prv_commit_hook(void) {
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 2U, PROBE_LEN), 0);
}

PBL_TEST(usb_uvc, commit_restarts) {
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 1U, PROBE_LEN), 0);
  s_cam.left = 1U;
  s_cam.hooks[0] = prv_commit_hook;
  s_cam.hooks[1] = prv_stop_hook;
  prv_thread_run();

  // The camera stopped and started again in the other mode
  pbl_test_assert_eq(s_cam.starts, 2U);
  pbl_test_assert_eq(s_cam.stops, 2U);
  pbl_test_assert_eq(s_cam.mode.width, 160);
  pbl_test_assert_eq(s_host.frames, 1U);
}

PBL_TEST(usb_uvc, camera_failure_stops) {
  pbl_test_assert_eq(prv_set(COMMIT, 1U, 1U, PROBE_LEN), 0);
  s_cam.dequeue_ret = -EIO;
  prv_thread_run();

  pbl_test_assert_eq(s_cam.starts, 1U);
  pbl_test_assert_eq(s_cam.stops, 1U);
  pbl_test_assert_eq(s_host.payloads, 0U);
}
