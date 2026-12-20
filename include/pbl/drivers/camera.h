/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/types.h>

/**
 * @defgroup drivers_camera Camera
 * @ingroup drivers
 * @brief Camera class.
 *
 * A camera captures frames into buffers of its user, a reduced video capture device of Linux. It
 * captures in one of the modes it lists, a frame size and a pixel format, set while it is stopped.
 * Once started it fills the buffers queued to it, one frame each and in the order they were
 * queued, and hands them back as they complete:
 *
 * @code{.c}
 * static uint8_t s_data[2][PBL_CAMERA_BUFFER_SIZE(320 * 240 * 2)] PBL_CAMERA_BUFFER_ALIGNED;
 * static struct pbl_camera_buffer s_bufs[2] = {
 *   {.data = s_data[0], .size = sizeof(s_data[0])},
 *   {.data = s_data[1], .size = sizeof(s_data[1])},
 * };
 * const struct pbl_camera_mode mode = {320, 240, PBL_CAMERA_FORMAT_RGB565};
 * struct pbl_camera_buffer *buf;
 *
 * ret = pbl_camera_set_mode(CAMERA, &mode);
 * ret = pbl_camera_enqueue(CAMERA, &s_bufs[0]);
 * ret = pbl_camera_enqueue(CAMERA, &s_bufs[1]);
 * ret = pbl_camera_start(CAMERA);
 * for (;;) {
 *   ret = pbl_camera_dequeue(CAMERA, &buf, PBL_MSEC(1000));
 *   // buf->data holds buf->bytesused bytes of a frame
 *   ret = pbl_camera_enqueue(CAMERA, buf);
 * }
 * @endcode
 *
 * A frame of a compressed format, as JPEG, takes the bytes its picture compresses to, which
 * @c bytesused tells. One that does not fit its buffer is dropped.
 *
 * A camera without a queued buffer drops frames until it gets one, so two buffers or more keep
 * the frame rate of the sensor while one is being used. A queued buffer belongs to the camera
 * until it is dequeued, or until the camera stops or fails to start, which hands every buffer
 * back unfilled.
 *
 * Calls are made from task context and return 0 or a negative errno: @c -ENODEV if the camera is
 * not ready.
 * @{
 */

/**
 * @brief Pixel formats of a frame.
 *
 * Rows of pixels follow each other without padding, the top one first.
 */
enum pbl_camera_format {
  /** 16 bits per pixel, little-endian, 5 bits of red, 6 of green and 5 of blue. */
  PBL_CAMERA_FORMAT_RGB565,
  /** RGB565, big-endian. */
  PBL_CAMERA_FORMAT_RGB565_BE,
  /** 16 bits per pixel: Y0 Cb Y1 Cr for each two pixels, which share their chroma. */
  PBL_CAMERA_FORMAT_YUYV,
  /** As YUYV, in the order Y0 Cr Y1 Cb. */
  PBL_CAMERA_FORMAT_YVYU,
  /** As YUYV, in the order Cb Y0 Cr Y1. */
  PBL_CAMERA_FORMAT_UYVY,
  /** As YUYV, in the order Cr Y0 Cb Y1. */
  PBL_CAMERA_FORMAT_VYUY,
  /** A JPEG picture, from its start of image marker to its end of image one. */
  PBL_CAMERA_FORMAT_JPEG,
};

/** @brief A capture mode. */
struct pbl_camera_mode {
  /** Width of a frame, in pixels. */
  uint16_t width;
  /** Height of a frame, in pixels. */
  uint16_t height;
  /** Pixel format. */
  enum pbl_camera_format format;
};

/** @brief Alignment of the data of a buffer, in bytes. */
#define PBL_CAMERA_BUFFER_ALIGN ((PBL_DCACHE_LINE_SIZE > 4U) ? PBL_DCACHE_LINE_SIZE : 4U)

/** @brief Attribute aligning the data of a buffer. */
#define PBL_CAMERA_BUFFER_ALIGNED PBL_ALIGNED(PBL_CAMERA_BUFFER_ALIGN)

/**
 * @brief Size of the data of a buffer that holds a frame.
 *
 * @param frame_size Bytes of a frame, as pbl_camera_frame_size() gives them.
 */
#define PBL_CAMERA_BUFFER_SIZE(frame_size)                                     \
  ((((frame_size) + PBL_CAMERA_BUFFER_ALIGN - 1U) / PBL_CAMERA_BUFFER_ALIGN) * \
   PBL_CAMERA_BUFFER_ALIGN)

/** @brief A buffer a camera fills with a frame. */
struct pbl_camera_buffer {
  /** Data, aligned to @ref PBL_CAMERA_BUFFER_ALIGN. */
  void *data;
  /** Size of @ref data in bytes, a multiple of @ref PBL_CAMERA_BUFFER_ALIGN. */
  size_t size;
  /** Bytes of the frame in @ref data, set by the camera. */
  size_t bytesused;
  /**
   * Uptime at which the frame completed, in microseconds, set by the camera. The frames a camera
   * dropped show as a gap between those of two buffers.
   */
  uint64_t timestamp_us;
  /** @cond INTERNAL_HIDDEN */
  struct pbl_camera_buffer *next;
  /** @endcond */
};

struct pbl_camera;

/** @brief The camera, defined by the board. */
extern const struct pbl_camera *const CAMERA;

/**
 * @brief Get the name of a pixel format.
 *
 * @param format Pixel format.
 * @return Its name, in lowercase, e.g. "rgb565".
 */
const char *pbl_camera_format_name(enum pbl_camera_format format);

/**
 * @brief Get the bytes of a frame of a mode.
 *
 * @param mode Mode.
 * @return Bytes of one frame. For JPEG, a byte per pixel: more than a frame takes but at the
 * highest qualities.
 */
size_t pbl_camera_frame_size(const struct pbl_camera_mode *mode);

/**
 * @brief Get the modes a camera captures in.
 *
 * @param cam Camera.
 * @param[out] modes Its modes.
 * @param[out] num_modes How many.
 * @return 0 or a negative errno.
 */
int pbl_camera_get_modes(const struct pbl_camera *cam, const struct pbl_camera_mode **modes,
                         size_t *num_modes);

/**
 * @brief Set the mode a stopped camera captures in.
 *
 * @param cam Camera.
 * @param mode One of its modes.
 * @return 0, @c -EINVAL for a mode the camera lacks, @c -EBUSY if it is started or has buffers
 * queued, or another negative errno.
 */
int pbl_camera_set_mode(const struct pbl_camera *cam, const struct pbl_camera_mode *mode);

/**
 * @brief Queue a buffer for a camera to fill.
 *
 * @param cam Camera, with a mode set.
 * @param buf Buffer, large enough for a frame of the mode unless it is a compressed one. It
 * belongs to the camera until it is dequeued or the camera stops.
 * @return 0, @c -EINVAL for a buffer that is misaligned, empty or too small, @c -ENOTCONN if no
 * mode is set, or another negative errno.
 */
int pbl_camera_enqueue(const struct pbl_camera *cam, struct pbl_camera_buffer *buf);

/**
 * @brief Wait for the next frame of a started camera.
 *
 * @param cam Camera.
 * @param[out] buf Buffer holding the frame, the oldest one not dequeued yet.
 * @param timeout How long to wait.
 * @return 0, @c -EAGAIN if no frame completed in time, @c -ENOTCONN if the camera is stopped, or
 * another negative errno: the one of a camera that can no longer capture, until it is stopped.
 */
int pbl_camera_dequeue(const struct pbl_camera *cam, struct pbl_camera_buffer **buf,
                       pbl_timeout_t timeout);

/**
 * @brief Start capturing.
 *
 * A camera that fails to start hands every buffer back to its user.
 *
 * @param cam Camera, with a mode set.
 * @return 0, @c -EALREADY if it is started, @c -ENOTCONN if no mode is set, or another negative
 * errno.
 */
int pbl_camera_start(const struct pbl_camera *cam);

/**
 * @brief Stop capturing.
 *
 * Every buffer of the camera goes back to its user, the frames not dequeued being lost: those
 * queued to a stopped camera too.
 *
 * @param cam Camera.
 * @return 0 or a negative errno.
 */
int pbl_camera_stop(const struct pbl_camera *cam);

/** @} */
