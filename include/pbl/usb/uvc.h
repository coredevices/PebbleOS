/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/camera.h>
#include <pbl/kernel/section.h>

/**
 * @defgroup usb_uvc USB video
 * @ingroup usbd
 * @brief Video, USB Video Class 1.1: the host captures from a camera of the device as from its
 * own.
 *
 * The function has a control and a streaming interface, the latter with a bulk endpoint, numbered
 * by the stack among the other functions'. The application gives it the camera with
 * PBL_USB_UVC_CAMERA_DEFINE(): the host is offered its modes of a format USB video has, YUYV,
 * UYVY, YVYU, RGB565 and JPEG, the uncompressed ones if their frames fit the buffers the macro
 * defines. While the host captures, a thread of the function takes the frames of the camera and
 * the controller sends each, a frame at a time: the frame rate is the one of the bus when it is
 * the slowest of the two.
 *
 * @code{.c}
 * PBL_USB_UVC_CAMERA_DEFINE(camera, CAMERA, 320 * 240 * 2);
 *
 * ret = pbl_usbd_enable();
 * @endcode
 * @{
 */

/** @brief Buffers of a camera of the function: one sent while the camera fills the other. */
#define PBL_USB_UVC_NUM_BUFFERS 2U

/** @brief A camera the host captures from. */
struct pbl_usb_uvc_camera {
  /** Camera. */
  const struct pbl_camera *const *camera;
  /** Buffers, @ref PBL_USB_UVC_NUM_BUFFERS of them. */
  struct pbl_camera_buffer *bufs;
};

/**
 * @brief Define the camera of the function.
 *
 * One camera is supported.
 *
 * @param _name Name of the camera.
 * @param _camera Camera, as @c CAMERA.
 * @param _max_frame_size Bytes of the largest frame the host is offered, and of the largest
 * JPEG frame sent: the camera drops those that take more.
 */
#define PBL_USB_UVC_CAMERA_DEFINE(_name, _camera, _max_frame_size)                         \
  static uint8_t pbl_usb_uvc_data_##_name[PBL_USB_UVC_NUM_BUFFERS][PBL_CAMERA_BUFFER_SIZE( \
      _max_frame_size)] PBL_CAMERA_BUFFER_ALIGNED;                                         \
  static struct pbl_camera_buffer pbl_usb_uvc_bufs_##_name[PBL_USB_UVC_NUM_BUFFERS] = {    \
    {.data = pbl_usb_uvc_data_##_name[0], .size = sizeof(pbl_usb_uvc_data_##_name[0])},    \
    {.data = pbl_usb_uvc_data_##_name[1], .size = sizeof(pbl_usb_uvc_data_##_name[1])},    \
  };                                                                                       \
  static const struct pbl_usb_uvc_camera pbl_usb_uvc_camera_##_name PBL_ITERABLE_SECTION(  \
      const struct pbl_usb_uvc_camera, usb_uvc_cams, #_name) = {                           \
    .camera = &(_camera),                                                                  \
    .bufs = pbl_usb_uvc_bufs_##_name,                                                      \
  }

/** @} */
