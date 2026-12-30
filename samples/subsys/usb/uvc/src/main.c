/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/drivers/camera.h>
#include <pbl/usb/usbd.h>
#include <pbl/usb/uvc.h>

PBL_USB_UVC_CAMERA_DEFINE(camera, CAMERA, CONFIG_SAMPLE_MAX_FRAME_SIZE);

int main(void) {
  const struct pbl_camera_mode *modes;
  size_t num_modes;
  int ret;

  ret = pbl_camera_get_modes(CAMERA, &modes, &num_modes);
  if (ret != 0) {
    fprintf(stderr, "uvc: camera not ready (%d)\n", ret);
    return ret;
  }

  ret = pbl_usbd_enable();
  if (ret != 0) {
    fprintf(stderr, "uvc: USB failed (%d)\n", ret);
    return ret;
  }

  /* The function now runs the camera while the host captures. */
  printf("uvc: ready\n");

  return 0;
}
