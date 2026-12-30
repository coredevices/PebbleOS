/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/camera.h>
#include <pbl/drivers/usb/udc.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/logging/logging.h>
#include <pbl/usb/usbd.h>
#include <pbl/usb/uvc.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(usbd, CONFIG_USB_DEVICE_LOG_LEVEL);

#define IFACE_VC 0U
#define IFACE_VS 1U
#define EP_IN    (PBL_UDC_EP_IN | 0x01U)

#define UVC_CLASS                 0x0eU
#define UVC_SUBCLASS_CONTROL      0x01U
#define UVC_SUBCLASS_STREAMING    0x02U
#define UVC_SUBCLASS_COLLECTION   0x03U
#define UVC_BCD                   0x0110U
#define UVC_VC_HEADER             0x01U
#define UVC_VC_INPUT_TERMINAL     0x02U
#define UVC_VC_OUTPUT_TERMINAL    0x03U
#define UVC_VS_INPUT_HEADER       0x01U
#define UVC_VS_FORMAT_UNCOMPRESED 0x04U
#define UVC_VS_FRAME_UNCOMPRESSED 0x05U
#define UVC_VS_FORMAT_MJPEG       0x06U
#define UVC_VS_FRAME_MJPEG        0x07U
#define UVC_VS_COLORFORMAT        0x0dU
#define UVC_TT_STREAMING          0x0101U
#define UVC_ITT_CAMERA            0x0201U

#define TERMINAL_CAMERA 1U
#define TERMINAL_OUTPUT 2U

#define REQ_SET_CUR  0x01U
#define REQ_GET_CUR  0x81U
#define REQ_GET_MIN  0x82U
#define REQ_GET_MAX  0x83U
#define REQ_GET_LEN  0x85U
#define REQ_GET_INFO 0x86U
#define REQ_GET_DEF  0x87U

#define INFO_GET 0x01U
#define INFO_SET 0x02U

#define VC_REQUEST_ERROR_CODE_CONTROL 0x02U
#define VS_PROBE_CONTROL              0x01U
#define VS_COMMIT_CONTROL             0x02U

#define ERROR_NONE            0x00U
#define ERROR_INVALID_CONTROL 0x06U
#define ERROR_INVALID_REQUEST 0x07U

// A probe of UVC 1.0, which hosts also send to later devices
#define PROBE_LEN_1_0 26U

#define HDR_LEN 2U
#define HDR_FID 0x01U
#define HDR_EOF 0x02U
#define HDR_EOH 0x80U

#define PAYLOAD_SIZE CONFIG_USB_UVC_PAYLOAD_SIZE
#define MAX_FRAMES   CONFIG_USB_UVC_MAX_FRAMES

// Intervals are in units of 100 ns
#define INTERVALS_PER_SEC 10000000U
// The camera class does not tell the frame rate of a mode: none is announced above this one, the
// one announced for compressed frames
#define MAX_FPS 30U
// What a bulk endpoint moves when the bus has little else to carry
#define FS_BYTES_PER_SEC 1000000U
#define HS_BYTES_PER_SEC 40000000U

// How long the thread waits before it looks at the stream again
#define POLL_MS 100U

static_assert(MAX_FRAMES >= 1 && MAX_FRAMES <= 255, "frames are numbered from 1 in a byte");
static_assert(PAYLOAD_SIZE > HDR_LEN && PAYLOAD_SIZE % 512U == 0U,
              "payloads fill their packets at any speed");

struct PBL_PACKED prv_vc_header {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint16_t bcdUVC;
  uint16_t wTotalLength;
  uint32_t dwClockFrequency;
  uint8_t bInCollection;
  uint8_t baInterfaceNr[1];
};

struct PBL_PACKED prv_camera_terminal {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bTerminalID;
  uint16_t wTerminalType;
  uint8_t bAssocTerminal;
  uint8_t iTerminal;
  uint16_t wObjectiveFocalLengthMin;
  uint16_t wObjectiveFocalLengthMax;
  uint16_t wOcularFocalLength;
  uint8_t bControlSize;
  uint8_t bmControls[3];
};

struct PBL_PACKED prv_output_terminal {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bTerminalID;
  uint16_t wTerminalType;
  uint8_t bAssocTerminal;
  uint8_t bSourceID;
  uint8_t iTerminal;
};

// Followed by the controls of each format, a byte each
struct PBL_PACKED prv_vs_header {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bNumFormats;
  uint16_t wTotalLength;
  uint8_t bEndpointAddress;
  uint8_t bmInfo;
  uint8_t bTerminalLink;
  uint8_t bStillCaptureMethod;
  uint8_t bTriggerSupport;
  uint8_t bTriggerUsage;
  uint8_t bControlSize;
};

struct PBL_PACKED prv_format {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bFormatIndex;
  uint8_t bNumFrameDescriptors;
  uint8_t guidFormat[16];
  uint8_t bBitsPerPixel;
  uint8_t bDefaultFrameIndex;
  uint8_t bAspectRatioX;
  uint8_t bAspectRatioY;
  uint8_t bmInterlaceFlags;
  uint8_t bCopyProtect;
};

struct PBL_PACKED prv_format_mjpeg {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bFormatIndex;
  uint8_t bNumFrameDescriptors;
  uint8_t bmFlags;
  uint8_t bDefaultFrameIndex;
  uint8_t bAspectRatioX;
  uint8_t bAspectRatioY;
  uint8_t bmInterlaceFlags;
  uint8_t bCopyProtect;
};

// Of an uncompressed format or of MJPEG
struct PBL_PACKED prv_frame {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bFrameIndex;
  uint8_t bmCapabilities;
  uint16_t wWidth;
  uint16_t wHeight;
  uint32_t dwMinBitRate;
  uint32_t dwMaxBitRate;
  uint32_t dwMaxVideoFrameBufferSize;
  uint32_t dwDefaultFrameInterval;
  uint8_t bFrameIntervalType;
  uint32_t dwFrameInterval[1];
};

struct PBL_PACKED prv_color {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bDescriptorSubtype;
  uint8_t bColorPrimaries;
  uint8_t bTransferCharacteristics;
  uint8_t bMatrixCoefficients;
};

// The video probe and commit controls of UVC 1.1
struct PBL_PACKED prv_probe {
  uint16_t bmHint;
  uint8_t bFormatIndex;
  uint8_t bFrameIndex;
  uint32_t dwFrameInterval;
  uint16_t wKeyFrameRate;
  uint16_t wPFrameRate;
  uint16_t wCompQuality;
  uint16_t wCompWindowSize;
  uint16_t wDelay;
  uint32_t dwMaxVideoFrameSize;
  uint32_t dwMaxPayloadTransferSize;
  uint32_t dwClockFrequency;
  uint8_t bmFramingInfo;
  uint8_t bPreferedVersion;
  uint8_t bMinVersion;
  uint8_t bMaxVersion;
};

static_assert(sizeof(struct prv_vc_header) == 13U);
static_assert(sizeof(struct prv_camera_terminal) == 18U);
static_assert(sizeof(struct prv_output_terminal) == 9U);
static_assert(sizeof(struct prv_vs_header) == 13U);
static_assert(sizeof(struct prv_format) == 27U);
static_assert(sizeof(struct prv_format_mjpeg) == 11U);
static_assert(sizeof(struct prv_frame) == 30U);
static_assert(sizeof(struct prv_color) == 6U);
static_assert(sizeof(struct prv_probe) == 34U);

// The descriptors before those of the formats
struct PBL_PACKED prv_desc_head {
  struct pbl_usb_desc_iad iad;
  struct pbl_usb_desc_iface vc;
  struct prv_vc_header vc_header;
  struct prv_camera_terminal camera;
  struct prv_output_terminal output;
  struct pbl_usb_desc_iface vs;
  struct prv_vs_header vs_header;
};

// What the host calls a format of the camera
struct prv_format_map {
  enum pbl_camera_format format;
  bool mjpeg;
  char fourcc[4];
};

// The formats without one are not offered
static const struct prv_format_map s_formats[] = {
  {.format = PBL_CAMERA_FORMAT_YUYV, .fourcc = {'Y', 'U', 'Y', '2'}},
  {.format = PBL_CAMERA_FORMAT_UYVY, .fourcc = {'U', 'Y', 'V', 'Y'}},
  {.format = PBL_CAMERA_FORMAT_YVYU, .fourcc = {'Y', 'V', 'Y', 'U'}},
  {.format = PBL_CAMERA_FORMAT_RGB565, .fourcc = {'R', 'G', 'B', 'P'}},
  {.format = PBL_CAMERA_FORMAT_JPEG, .mjpeg = true},
};

#define MAX_FORMATS PBL_ARRAY_SIZE(s_formats)

// The identifier of an uncompressed format, after its four characters
static const uint8_t s_guid_tail[12] = {0x00, 0x00, 0x10, 0x00, 0x80, 0x00,
                                        0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71};

static const struct prv_desc_head s_desc_head = {
  .iad =
      {
        .bLength = sizeof(struct pbl_usb_desc_iad),
        .bDescriptorType = PBL_USB_DESC_IAD,
        .bFirstInterface = IFACE_VC,
        .bInterfaceCount = 2U,
        .bFunctionClass = UVC_CLASS,
        .bFunctionSubClass = UVC_SUBCLASS_COLLECTION,
        .iFunction = 1U,
      },
  .vc =
      {
        .bLength = sizeof(struct pbl_usb_desc_iface),
        .bDescriptorType = PBL_USB_DESC_INTERFACE,
        .bInterfaceNumber = IFACE_VC,
        .bInterfaceClass = UVC_CLASS,
        .bInterfaceSubClass = UVC_SUBCLASS_CONTROL,
        .iInterface = 1U,
      },
  .vc_header =
      {
        .bLength = sizeof(struct prv_vc_header),
        .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
        .bDescriptorSubtype = UVC_VC_HEADER,
        .bcdUVC = PBL_CPU_TO_LE16(UVC_BCD),
        .wTotalLength =
            PBL_CPU_TO_LE16(sizeof(struct prv_vc_header) + sizeof(struct prv_camera_terminal) +
                            sizeof(struct prv_output_terminal)),
        .dwClockFrequency = PBL_CPU_TO_LE32(1000000U),
        .bInCollection = 1U,
        .baInterfaceNr = {IFACE_VS},
      },
  .camera =
      {
        .bLength = sizeof(struct prv_camera_terminal),
        .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
        .bDescriptorSubtype = UVC_VC_INPUT_TERMINAL,
        .bTerminalID = TERMINAL_CAMERA,
        .wTerminalType = PBL_CPU_TO_LE16(UVC_ITT_CAMERA),
        .bControlSize = 3U,
      },
  .output =
      {
        .bLength = sizeof(struct prv_output_terminal),
        .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
        .bDescriptorSubtype = UVC_VC_OUTPUT_TERMINAL,
        .bTerminalID = TERMINAL_OUTPUT,
        .wTerminalType = PBL_CPU_TO_LE16(UVC_TT_STREAMING),
        .bSourceID = TERMINAL_CAMERA,
      },
  .vs =
      {
        .bLength = sizeof(struct pbl_usb_desc_iface),
        .bDescriptorType = PBL_USB_DESC_INTERFACE,
        .bInterfaceNumber = IFACE_VS,
        .bNumEndpoints = 1U,
        .bInterfaceClass = UVC_CLASS,
        .bInterfaceSubClass = UVC_SUBCLASS_STREAMING,
      },
  .vs_header = {
    .bLength = sizeof(struct prv_vs_header),
    .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
    .bDescriptorSubtype = UVC_VS_INPUT_HEADER,
    .bEndpointAddress = EP_IN,
    .bTerminalLink = TERMINAL_OUTPUT,
    .bControlSize = 1U,
  },
};

static const struct prv_color s_desc_color = {
  .bLength = sizeof(struct prv_color),
  .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
  .bDescriptorSubtype = UVC_VS_COLORFORMAT,
  // BT.709 primaries and transfer, BT.601 matrix
  .bColorPrimaries = 1U,
  .bTransferCharacteristics = 1U,
  .bMatrixCoefficients = 4U,
};

static const struct pbl_usb_desc_ep s_desc_in = {
  .bLength = sizeof(struct pbl_usb_desc_ep),
  .bDescriptorType = PBL_USB_DESC_ENDPOINT,
  .bEndpointAddress = EP_IN,
  .bmAttributes = PBL_UDC_EP_BULK,
  .wMaxPacketSize = PBL_CPU_TO_LE16(64U),
};

// A format the host is offered: its frames are modes of the camera, which follow each other
struct prv_offer {
  const struct prv_format_map *map;
  uint8_t first;
  uint8_t num_frames;
};

static const char *const s_strings[] = {CONFIG_USB_UVC_NAME};

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_usb_uvc_camera, usb_uvc_cams);

PBL_USBD_FUNCTION_DECLARE(uvc);

PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_USB_UVC_THREAD_STACK_SIZE);

// The stack's thread negotiates and starts or stops the stream, the function's thread runs the
// camera and hands its frames to the interrupt, which sends them, all under the interrupt lock. A
// stream that starts or stops bumps gen, so that the function's thread leaves the one it runs.
static struct {
  struct pbl_thread thread;
  struct pbl_sem wake;
  struct pbl_sem sent;
  const struct pbl_usb_uvc_camera *cam;
  const struct pbl_camera_mode *modes[MAX_FRAMES];
  uint8_t num_frames;
  struct prv_offer offers[MAX_FORMATS];
  uint8_t num_formats;
  // The format whose descriptors are being fixed up
  uint8_t fixup_format;
  bool built;
  uint16_t desc_len;
  struct prv_probe probe;
  struct prv_probe commit;
  uint8_t error;
  bool streaming;
  uint32_t gen;
  // The frame being sent, and how far
  const uint8_t *frame;
  size_t frame_len;
  size_t off;
  uint8_t fid;
  size_t payload_len;
  bool zlp;
  // A transfer is with the controller
  bool busy;
  uint8_t ctrl[sizeof(struct prv_probe)];
  uint8_t desc[sizeof(struct prv_desc_head) +
               MAX_FORMATS * (1U + sizeof(struct prv_format) + sizeof(struct prv_color)) +
               MAX_FRAMES * sizeof(struct prv_frame) + sizeof(struct pbl_usb_desc_ep)];
  uint8_t payload[PAYLOAD_SIZE] PBL_ALIGNED(PBL_UDC_BUF_ALIGN);
} s_uvc = {
  .wake = PBL_SEM_INITIALIZER(0, 1),
  .sent = PBL_SEM_INITIALIZER(0, 1),
};

static uint8_t prv_ep(uint8_t ep) {
  return pbl_usbd_ep(PBL_USBD_FUNCTION(uvc), ep);
}

// The most bytes of a frame of a mode: a compressed one may be given less than it can take
static uint32_t prv_frame_size(const struct pbl_camera_mode *mode) {
  return (uint32_t)PBL_MIN(pbl_camera_frame_size(mode), s_uvc.cam->bufs[0].size);
}

// The interval between the frames of a mode, as fast as the bus moves them. Compressed frames
// are of any size, and take the shortest one.
static uint32_t prv_interval(const struct pbl_camera_mode *mode) {
  uint32_t rate = (pbl_udc_speed(UDC) == PBL_UDC_SPEED_HIGH) ? HS_BYTES_PER_SEC : FS_BYTES_PER_SEC;
  uint64_t interval = (uint64_t)prv_frame_size(mode) * INTERVALS_PER_SEC / rate;

  if (mode->format == PBL_CAMERA_FORMAT_JPEG) {
    return INTERVALS_PER_SEC / MAX_FPS;
  }

  return (uint32_t)PBL_MAX(interval, (uint64_t)(INTERVALS_PER_SEC / MAX_FPS));
}

static uint32_t prv_bit_rate(const struct pbl_camera_mode *mode) {
  return (uint32_t)((uint64_t)prv_frame_size(mode) * 8U * INTERVALS_PER_SEC / prv_interval(mode));
}

// The mode of a frame of a format, both numbered from 1, or none
static const struct pbl_camera_mode *prv_mode(uint8_t format, uint8_t frame) {
  const struct prv_offer *offer;

  if (format < 1U || format > s_uvc.num_formats) {
    return nullptr;
  }

  offer = &s_uvc.offers[format - 1U];
  if (frame < 1U || frame > offer->num_frames) {
    return nullptr;
  }

  return s_uvc.modes[offer->first + frame - 1U];
}

// What the function streams for a frame of the host's choice: the first frame of a format for
// an unknown one, of the first format for an unknown format
static void prv_negotiate(struct prv_probe *probe, uint8_t format, uint8_t frame) {
  const struct pbl_camera_mode *mode = prv_mode(format, frame);

  if (mode == nullptr) {
    frame = 1U;
    mode = prv_mode(format, frame);
  }
  if (mode == nullptr) {
    format = 1U;
    mode = prv_mode(format, frame);
  }

  *probe = (struct prv_probe){
    .bmHint = PBL_CPU_TO_LE16(0x0001U),
    .bFormatIndex = format,
    .bFrameIndex = frame,
    .dwFrameInterval = pbl_cpu_to_le32(prv_interval(mode)),
    .dwMaxVideoFrameSize = pbl_cpu_to_le32(prv_frame_size(mode)),
    .dwMaxPayloadTransferSize = PBL_CPU_TO_LE32(PAYLOAD_SIZE),
    .dwClockFrequency = PBL_CPU_TO_LE32(1000000U),
    .bmFramingInfo = 0x03U,
    .bPreferedVersion = 1U,
    .bMinVersion = 1U,
    .bMaxVersion = 1U,
  };
}

// Called with interrupts locked: the next payload of the frame, with its header
static void prv_payload(void) {
  size_t len = PBL_MIN(s_uvc.frame_len - s_uvc.off, (size_t)(PAYLOAD_SIZE - HDR_LEN));
  bool last = s_uvc.off + len == s_uvc.frame_len;

  s_uvc.payload[0] = HDR_LEN;
  s_uvc.payload[1] = HDR_EOH | s_uvc.fid | (last ? HDR_EOF : 0U);
  memcpy(&s_uvc.payload[HDR_LEN], &s_uvc.frame[s_uvc.off], len);
  s_uvc.off += len;
  s_uvc.payload_len = len + HDR_LEN;
  s_uvc.busy = pbl_udc_ep_queue(UDC, prv_ep(EP_IN), s_uvc.payload, s_uvc.payload_len) == 0;
}

static void prv_frame_done(void) {
  s_uvc.frame = nullptr;
  s_uvc.zlp = false;
  pbl_sem_give(&s_uvc.sent);
}

static void prv_xfer_done(uint8_t ep, int ret) {
  s_uvc.busy = false;

  if (s_uvc.frame == nullptr) {
    return;
  }

  if (ret >= 0 && !s_uvc.zlp) {
    if (s_uvc.off < s_uvc.frame_len) {
      prv_payload();
      if (s_uvc.busy) {
        return;
      }
    } else if (s_uvc.payload_len < PAYLOAD_SIZE && s_uvc.payload_len % pbl_usbd_bulk_mps() == 0U) {
      // A last payload that fills its packets ends with a zero-length one
      s_uvc.zlp = pbl_udc_ep_queue(UDC, prv_ep(EP_IN), s_uvc.payload, 0U) == 0;
      if (s_uvc.zlp) {
        s_uvc.busy = true;
        return;
      }
    }
  }

  prv_frame_done();
}

// Called with interrupts locked: the transfer in flight ends
static void prv_abort(void) {
  if (!s_uvc.busy) {
    return;
  }

  (void)pbl_udc_ep_disable(UDC, prv_ep(EP_IN));
  (void)pbl_udc_ep_enable(UDC, prv_ep(EP_IN), PBL_UDC_EP_BULK, pbl_usbd_bulk_mps());
  s_uvc.busy = false;
}

// Starts or stops the stream, for the thread to follow. The transfer in flight is aborted where
// its endpoint is still enabled.
static void prv_stream(bool on, bool abort) {
  pbl_irq_lock();
  s_uvc.streaming = on;
  s_uvc.gen++;
  if (s_uvc.frame != nullptr) {
    prv_frame_done();
  }
  if (abort) {
    prv_abort();
  } else {
    s_uvc.busy = false;
  }
  pbl_irq_unlock();

  pbl_sem_give(&s_uvc.wake);
}

static bool prv_current(uint32_t gen) {
  bool current;

  pbl_irq_lock();
  current = s_uvc.streaming && s_uvc.gen == gen;
  pbl_irq_unlock();

  return current;
}

// Runs the stream until it stops, another one starts or the camera fails
static void prv_run(uint32_t gen, const struct pbl_camera_mode *mode) {
  const struct pbl_camera *cam = *s_uvc.cam->camera;
  struct pbl_camera_buffer *buf;
  int ret;

  ret = pbl_camera_set_mode(cam, mode);
  for (size_t i = 0U; ret == 0 && i < PBL_USB_UVC_NUM_BUFFERS; i++) {
    ret = pbl_camera_enqueue(cam, &s_uvc.cam->bufs[i]);
  }
  if (ret == 0) {
    ret = pbl_camera_start(cam);
  }

  PBL_LOG_DBG("uvc: capturing %ux%u %s", (unsigned int)mode->width, (unsigned int)mode->height,
              pbl_camera_format_name(mode->format));

  while (ret == 0 && prv_current(gen)) {
    bool sending = false;

    ret = pbl_camera_dequeue(cam, &buf, PBL_MSEC(POLL_MS));
    if (ret == -EAGAIN) {
      ret = 0;
      continue;
    }
    if (ret != 0) {
      break;
    }

    pbl_irq_lock();
    if (s_uvc.streaming && s_uvc.gen == gen) {
      s_uvc.frame = buf->data;
      s_uvc.frame_len = buf->bytesused;
      s_uvc.off = 0U;
      s_uvc.fid ^= HDR_FID;
      prv_payload();
      if (s_uvc.busy) {
        sending = true;
      } else {
        s_uvc.frame = nullptr;
      }
    }
    pbl_irq_unlock();

    while (sending) {
      (void)pbl_sem_take(&s_uvc.sent, PBL_MSEC(POLL_MS));
      pbl_irq_lock();
      sending = s_uvc.frame != nullptr && s_uvc.gen == gen;
      pbl_irq_unlock();
    }

    ret = pbl_camera_enqueue(cam, buf);
  }

  (void)pbl_camera_stop(cam);
  PBL_LOG_DBG("uvc: stopped");

  if (ret != 0) {
    PBL_LOG_ERR("uvc: camera failed (%d)", ret);
    pbl_irq_lock();
    if (s_uvc.gen == gen) {
      s_uvc.streaming = false;
    }
    pbl_irq_unlock();
  }
}

static void prv_thread(void *arg) {
  for (;;) {
    const struct pbl_camera_mode *mode = nullptr;
    uint32_t gen = 0U;

    (void)pbl_sem_take(&s_uvc.wake, PBL_FOREVER);

    for (;;) {
      pbl_irq_lock();
      if (s_uvc.streaming) {
        gen = s_uvc.gen;
        mode = prv_mode(s_uvc.commit.bFormatIndex, s_uvc.commit.bFrameIndex);
      } else {
        mode = nullptr;
      }
      pbl_irq_unlock();

      if (mode == nullptr) {
        break;
      }

      prv_run(gen, mode);
    }
  }
}

static const struct prv_format_map *prv_format_map(enum pbl_camera_format format) {
  for (size_t i = 0U; i < MAX_FORMATS; i++) {
    if (s_formats[i].format == format) {
      return &s_formats[i];
    }
  }

  return nullptr;
}

// The modes of the camera the host is offered, by format in the order of the camera: those of a
// format the host knows, whose frames fit the buffers unless they are compressed
static void prv_modes(void) {
  const struct pbl_usb_uvc_camera *cam = PBL_ITERABLE_SECTION_START(usb_uvc_cams);
  const struct pbl_camera_mode *modes;
  size_t num_modes;

  if (cam == PBL_ITERABLE_SECTION_END(usb_uvc_cams) ||
      pbl_camera_get_modes(*cam->camera, &modes, &num_modes) != 0) {
    return;
  }

  s_uvc.cam = cam;
  for (size_t i = 0U; i < num_modes && s_uvc.num_frames < MAX_FRAMES; i++) {
    const struct prv_format_map *map = prv_format_map(modes[i].format);
    struct prv_offer *offer = &s_uvc.offers[s_uvc.num_formats];
    bool offered = false;

    for (uint8_t j = 0U; j < s_uvc.num_formats; j++) {
      offered = offered || s_uvc.offers[j].map == map;
    }
    if (map == nullptr || offered) {
      continue;
    }

    *offer = (struct prv_offer){.map = map, .first = s_uvc.num_frames};
    for (size_t j = i; j < num_modes && s_uvc.num_frames < MAX_FRAMES; j++) {
      if (modes[j].format == map->format &&
          (map->mjpeg || pbl_camera_frame_size(&modes[j]) <= cam->bufs[0].size)) {
        s_uvc.modes[s_uvc.num_frames++] = &modes[j];
        offer->num_frames++;
      }
    }
    if (offer->num_frames != 0U) {
      s_uvc.num_formats++;
    }
  }
}

static uint8_t *prv_put(uint8_t *out, const void *desc, size_t len) {
  memcpy(out, desc, len);

  return out + len;
}

static uint8_t *prv_put_format(uint8_t *out, uint8_t index, const struct prv_offer *offer) {
  if (offer->map->mjpeg) {
    const struct prv_format_mjpeg format = {
      .bLength = sizeof(format),
      .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
      .bDescriptorSubtype = UVC_VS_FORMAT_MJPEG,
      .bFormatIndex = index,
      .bNumFrameDescriptors = offer->num_frames,
      .bDefaultFrameIndex = 1U,
    };

    return prv_put(out, &format, sizeof(format));
  }

  struct prv_format format = {
    .bLength = sizeof(format),
    .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
    .bDescriptorSubtype = UVC_VS_FORMAT_UNCOMPRESED,
    .bFormatIndex = index,
    .bNumFrameDescriptors = offer->num_frames,
    .bBitsPerPixel = 16U,
    .bDefaultFrameIndex = 1U,
  };

  memcpy(format.guidFormat, offer->map->fourcc, sizeof(offer->map->fourcc));
  memcpy(&format.guidFormat[sizeof(offer->map->fourcc)], s_guid_tail, sizeof(s_guid_tail));

  return prv_put(out, &format, sizeof(format));
}

// Without a camera or a mode to offer, the function has no interface
static void prv_build(void) {
  const struct pbl_thread_attr attr = {
    .name = "uvc",
    .entry = prv_thread,
    .prio = CONFIG_USB_UVC_THREAD_PRIO,
    .privileged = true,
    .stack = s_stack,
    .stack_size = sizeof(s_stack),
  };
  struct prv_desc_head head = s_desc_head;
  const uint8_t controls[MAX_FORMATS] = {0};
  uint8_t *out = s_uvc.desc;
  uint8_t *formats;

  s_uvc.built = true;

  prv_modes();
  if (s_uvc.num_frames == 0U) {
    PBL_LOG_WRN("uvc: no camera mode to offer");
    return;
  }

  if (pbl_thread_create(&s_uvc.thread, &attr) != 0) {
    s_uvc.num_frames = 0U;
    return;
  }

  out = prv_put(out, &head, sizeof(head));
  out = prv_put(out, controls, s_uvc.num_formats);
  formats = out;

  for (uint8_t i = 0U; i < s_uvc.num_formats; i++) {
    const struct prv_offer *offer = &s_uvc.offers[i];

    out = prv_put_format(out, i + 1U, offer);

    for (uint8_t j = 0U; j < offer->num_frames; j++) {
      const struct pbl_camera_mode *mode = s_uvc.modes[offer->first + j];
      const struct prv_frame frame = {
        .bLength = sizeof(struct prv_frame),
        .bDescriptorType = PBL_USB_DESC_CS_INTERFACE,
        .bDescriptorSubtype = offer->map->mjpeg ? UVC_VS_FRAME_MJPEG : UVC_VS_FRAME_UNCOMPRESSED,
        .bFrameIndex = j + 1U,
        .wWidth = pbl_cpu_to_le16(mode->width),
        .wHeight = pbl_cpu_to_le16(mode->height),
        .dwMaxVideoFrameBufferSize = pbl_cpu_to_le32(prv_frame_size(mode)),
        .bFrameIntervalType = 1U,
      };

      out = prv_put(out, &frame, sizeof(frame));
    }

    out = prv_put(out, &s_desc_color, sizeof(s_desc_color));
  }

  // The header of the streaming interface counts itself and what follows it of the interface
  head.vs_header.bLength = (uint8_t)(sizeof(struct prv_vs_header) + s_uvc.num_formats);
  head.vs_header.bNumFormats = s_uvc.num_formats;
  head.vs_header.wTotalLength =
      pbl_cpu_to_le16((uint16_t)(head.vs_header.bLength + (size_t)(out - formats)));
  (void)prv_put(s_uvc.desc, &head, sizeof(head));

  out = prv_put(out, &s_desc_in, sizeof(s_desc_in));
  s_uvc.desc_len = (uint16_t)(out - s_uvc.desc);
}

static const void *prv_get_desc(uint16_t *len) {
  if (!s_uvc.built) {
    prv_build();
  }

  *len = s_uvc.desc_len;

  return s_uvc.desc;
}

// The numbers of the device, and the rates of the frames at the speed of the bus
static void prv_desc_fixup(struct pbl_usb_desc_header *desc, uint8_t first_iface) {
  uint8_t subtype = ((const uint8_t *)desc)[2];

  if (desc->bDescriptorType != PBL_USB_DESC_CS_INTERFACE) {
    return;
  }

  // The headers of the two interfaces share their subtype, not their length
  if (subtype == UVC_VC_HEADER && desc->bLength == sizeof(struct prv_vc_header)) {
    ((struct prv_vc_header *)desc)->baInterfaceNr[0] = first_iface + IFACE_VS;
  } else if (subtype == UVC_VS_INPUT_HEADER) {
    ((struct prv_vs_header *)desc)->bEndpointAddress = prv_ep(EP_IN);
  } else if (subtype == UVC_VS_FORMAT_UNCOMPRESED || subtype == UVC_VS_FORMAT_MJPEG) {
    // The frames that follow are of this format, whose index is at the same place in both
    s_uvc.fixup_format = ((const struct prv_format *)desc)->bFormatIndex;
  } else if (subtype == UVC_VS_FRAME_UNCOMPRESSED || subtype == UVC_VS_FRAME_MJPEG) {
    struct prv_frame *frame = (struct prv_frame *)desc;
    const struct pbl_camera_mode *mode = prv_mode(s_uvc.fixup_format, frame->bFrameIndex);
    uint32_t interval = pbl_cpu_to_le32(prv_interval(mode));
    uint32_t bit_rate = pbl_cpu_to_le32(prv_bit_rate(mode));

    frame->dwMinBitRate = bit_rate;
    frame->dwMaxBitRate = bit_rate;
    frame->dwDefaultFrameInterval = interval;
    frame->dwFrameInterval[0] = interval;
  }
}

static int prv_fail(uint8_t error) {
  s_uvc.error = error;

  return -ENOTSUP;
}

static int prv_vc_request(const struct pbl_usb_setup *setup, uint8_t **data, uint16_t *len) {
  uint8_t entity = (uint8_t)(setup->wIndex >> 8);
  uint8_t control = (uint8_t)(setup->wValue >> 8);

  // The error of the request before this one, which this one leaves as it is
  if (entity != 0U || control != VC_REQUEST_ERROR_CODE_CONTROL) {
    return prv_fail(ERROR_INVALID_CONTROL);
  }

  switch (setup->bRequest) {
    case REQ_GET_CUR:
      s_uvc.ctrl[0] = s_uvc.error;
      break;
    case REQ_GET_INFO:
      s_uvc.ctrl[0] = INFO_GET;
      break;
    default:
      return prv_fail(ERROR_INVALID_REQUEST);
  }

  *data = s_uvc.ctrl;
  *len = 1U;

  return 0;
}

static int prv_vs_request(const struct pbl_usb_setup *setup, uint8_t **data, uint16_t *len) {
  uint8_t entity = (uint8_t)(setup->wIndex >> 8);
  uint8_t control = (uint8_t)(setup->wValue >> 8);
  struct prv_probe probe;

  if (entity != 0U || (control != VS_PROBE_CONTROL && control != VS_COMMIT_CONTROL)) {
    return prv_fail(ERROR_INVALID_CONTROL);
  }

  switch (setup->bRequest) {
    case REQ_SET_CUR:
      if (setup->wLength < PROBE_LEN_1_0 || setup->wLength > sizeof(s_uvc.ctrl)) {
        return prv_fail(ERROR_INVALID_REQUEST);
      }
      *data = s_uvc.ctrl;
      *len = setup->wLength;
      break;
    case REQ_GET_CUR:
      probe = (control == VS_PROBE_CONTROL) ? s_uvc.probe : s_uvc.commit;
      memcpy(s_uvc.ctrl, &probe, sizeof(probe));
      *data = s_uvc.ctrl;
      *len = sizeof(probe);
      break;
    case REQ_GET_MIN:
    case REQ_GET_MAX:
      // Nothing of a frame is left to the host
      memcpy(s_uvc.ctrl, &s_uvc.probe, sizeof(s_uvc.probe));
      *data = s_uvc.ctrl;
      *len = sizeof(s_uvc.probe);
      break;
    case REQ_GET_DEF:
      prv_negotiate(&probe, 1U, 1U);
      memcpy(s_uvc.ctrl, &probe, sizeof(probe));
      *data = s_uvc.ctrl;
      *len = sizeof(probe);
      break;
    case REQ_GET_LEN:
      pbl_put_le16(sizeof(struct prv_probe), s_uvc.ctrl);
      *data = s_uvc.ctrl;
      *len = 2U;
      break;
    case REQ_GET_INFO:
      s_uvc.ctrl[0] = INFO_GET | INFO_SET;
      *data = s_uvc.ctrl;
      *len = 1U;
      break;
    default:
      return prv_fail(ERROR_INVALID_REQUEST);
  }

  s_uvc.error = ERROR_NONE;

  return 0;
}

static int prv_class_request(const struct pbl_usb_setup *setup, uint8_t **data, uint16_t *len) {
  if ((setup->bmRequestType & PBL_USB_TYPE_MASK) != PBL_USB_TYPE_CLASS || s_uvc.num_frames == 0U) {
    return -ENOTSUP;
  }

  // The direction of a request is in its code
  if (((setup->bmRequestType ^ setup->bRequest) & PBL_USB_DIR_IN) != 0U) {
    return prv_fail(ERROR_INVALID_REQUEST);
  }

  switch (setup->wIndex & 0xffU) {
    case IFACE_VC:
      return prv_vc_request(setup, data, len);
    case IFACE_VS:
      return prv_vs_request(setup, data, len);
    default:
      return -ENOTSUP;
  }
}

static void prv_control_out(const struct pbl_usb_setup *setup, const uint8_t *data, uint16_t len) {
  const struct prv_probe *host = (const struct prv_probe *)data;

  if ((setup->wValue >> 8) == VS_PROBE_CONTROL) {
    prv_negotiate(&s_uvc.probe, host->bFormatIndex, host->bFrameIndex);
    return;
  }

  // The stream runs from the commit on, there being no alternate setting to select
  pbl_irq_lock();
  prv_negotiate(&s_uvc.commit, host->bFormatIndex, host->bFrameIndex);
  pbl_irq_unlock();
  prv_stream(true, true);
}

// A host that stops capturing clears the halt of the endpoint, which was not halted
static bool prv_clear_halt(uint8_t ep) {
  prv_stream(false, true);

  return true;
}

static void prv_configured(bool on) {
  if (s_uvc.num_frames == 0U) {
    return;
  }

  prv_stream(false, false);
  if (on) {
    prv_negotiate(&s_uvc.probe, 1U, 1U);
    s_uvc.commit = s_uvc.probe;
    s_uvc.error = ERROR_NONE;
  }
}

static void prv_event(enum pbl_usbd_event evt) {
  // The transfer in flight stays with the controller, for the next stream to abort
  if (evt == PBL_USBD_EVENT_SUSPENDED && s_uvc.num_frames != 0U) {
    pbl_irq_lock();
    s_uvc.streaming = false;
    s_uvc.gen++;
    if (s_uvc.frame != nullptr) {
      prv_frame_done();
    }
    pbl_irq_unlock();
    pbl_sem_give(&s_uvc.wake);
  }
}

PBL_USBD_FUNCTION_DEFINE(uvc) = {
  .get_desc = prv_get_desc,
  .strings = s_strings,
  .num_strings = PBL_ARRAY_SIZE(s_strings),
  .desc_fixup = prv_desc_fixup,
  .configured = prv_configured,
  .class_request = prv_class_request,
  .control_out = prv_control_out,
  .xfer_done = prv_xfer_done,
  .clear_halt = prv_clear_halt,
  .event = prv_event,
};
