/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/drivers/camera.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#define FRAMES        30U
#define REPORT_FRAMES 10U
#define TIMEOUT_MS    2000U

#define BUFFER_SIZE PBL_CAMERA_BUFFER_SIZE(CONFIG_SAMPLE_CAMERA_MAX_FRAME_SIZE)

/* Two buffers: the camera fills one while the sample reads the other. */
static uint8_t s_data[2][BUFFER_SIZE] PBL_CAMERA_BUFFER_ALIGNED;
static struct pbl_camera_buffer s_bufs[2] = {
  {.data = s_data[0], .size = BUFFER_SIZE},
  {.data = s_data[1], .size = BUFFER_SIZE},
};

/* Mean of the bytes of a frame: it follows the light on the sensor. */
static uint32_t prv_mean(const struct pbl_camera_buffer *buf) {
  const uint8_t *data = buf->data;
  uint32_t sum = 0U;

  for (size_t i = 0U; i < buf->bytesused; i++) {
    sum += data[i];
  }

  return sum / (uint32_t)buf->bytesused;
}

#ifdef CONFIG_SAMPLE_CAMERA_DUMP
static void prv_dump(const struct pbl_camera_buffer *buf) {
  const uint8_t *data = buf->data;

  printf("camera: frame begin\n");
  for (size_t i = 0U; i < buf->bytesused; i++) {
    printf("%02x%s", data[i], ((i % 32U) == 31U) ? "\n" : "");
  }
  printf("camera: frame end\n");
}
#endif

int main(void) {
  const struct pbl_camera_mode *modes;
  const struct pbl_camera_mode *mode = nullptr;
  struct pbl_camera_buffer *buf = nullptr;
  size_t num_modes;
  uint64_t start;
  int ret;

  ret = pbl_camera_get_modes(CAMERA, &modes, &num_modes);
  if (ret != 0) {
    fprintf(stderr, "camera: not ready (%d)\n", ret);
    return ret;
  }

  for (size_t i = 0U; i < num_modes && mode == nullptr; i++) {
    if (pbl_camera_frame_size(&modes[i]) <= CONFIG_SAMPLE_CAMERA_MAX_FRAME_SIZE &&
        (sizeof(CONFIG_SAMPLE_CAMERA_FORMAT) == 1U ||
         strcmp(pbl_camera_format_name(modes[i].format), CONFIG_SAMPLE_CAMERA_FORMAT) == 0)) {
      mode = &modes[i];
    }
  }

  if (mode == nullptr) {
    fprintf(stderr, "camera: no mode fits the buffers\n");
    return -ENOTSUP;
  }

  ret = pbl_camera_set_mode(CAMERA, mode);
  if (ret != 0) {
    fprintf(stderr, "camera: mode not set (%d)\n", ret);
    return ret;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_bufs); i++) {
    ret = pbl_camera_enqueue(CAMERA, &s_bufs[i]);
    if (ret != 0) {
      fprintf(stderr, "camera: buffer not queued (%d)\n", ret);
      return ret;
    }
  }

  printf("camera: capturing %ux%u %s\n", (unsigned int)mode->width, (unsigned int)mode->height,
         pbl_camera_format_name(mode->format));

  ret = pbl_camera_start(CAMERA);
  if (ret != 0) {
    fprintf(stderr, "camera: not started (%d)\n", ret);
    return ret;
  }

  start = pbl_uptime_ms();

  for (unsigned int i = 1U; i <= FRAMES; i++) {
    ret = pbl_camera_dequeue(CAMERA, &buf, PBL_MSEC(TIMEOUT_MS));
    if (ret != 0) {
      fprintf(stderr, "camera: no frame (%d)\n", ret);
      break;
    }

    if ((i % REPORT_FRAMES) == 0U) {
      uint32_t elapsed = (uint32_t)(pbl_uptime_ms() - start);

      printf("camera: %u frames, %u fps, %u bytes, mean %u\n", i,
             (unsigned int)(REPORT_FRAMES * 1000U / PBL_MAX(elapsed, 1U)),
             (unsigned int)buf->bytesused, (unsigned int)prv_mean(buf));
      start = pbl_uptime_ms();
    }

    /* The last frame stays with the sample. */
    if (i < FRAMES) {
      (void)pbl_camera_enqueue(CAMERA, buf);
    }
  }

  (void)pbl_camera_stop(CAMERA);

#ifdef CONFIG_SAMPLE_CAMERA_DUMP
  if (ret == 0) {
    prv_dump(buf);
  }
#endif

  return ret;
}
