/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/camera/driver.h>
#include <pbl/drivers/camera/sensor/driver.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <fake_sem.h>
#include <pbl_test.h>

#define FRAME_SIZE  (16U * 8U * 2U)
#define BUFFER_SIZE PBL_CAMERA_BUFFER_SIZE(FRAME_SIZE)

static const struct pbl_camera_mode s_modes[] = {
  {.width = 16U, .height = 8U, .format = PBL_CAMERA_FORMAT_RGB565},
  {.width = 16U, .height = 8U, .format = PBL_CAMERA_FORMAT_YUYV},
  {.width = 8U, .height = 4U, .format = PBL_CAMERA_FORMAT_RGB565},
  {.width = 64U, .height = 32U, .format = PBL_CAMERA_FORMAT_JPEG},
};

static struct {
  int get_modes_ret;
  int set_mode_ret;
  int start_ret;
  struct pbl_camera_mode mode;
  uint32_t starts;
  uint32_t stops;
  uint32_t queued;
} s_drv;

static struct {
  int init_ret;
  const struct pbl_camera_mode *mode;
  uint32_t stops;
} s_sensor_drv;

static int prv_get_modes(const struct pbl_camera *cam, const struct pbl_camera_mode **modes,
                         size_t *num_modes) {
  *modes = s_modes;
  *num_modes = PBL_ARRAY_SIZE(s_modes);

  return s_drv.get_modes_ret;
}

static int prv_set_mode(const struct pbl_camera *cam, const struct pbl_camera_mode *mode) {
  pbl_mutex_assert_held(&cam->state->lock, true);
  if (s_drv.set_mode_ret == 0) {
    s_drv.mode = *mode;
  }

  return s_drv.set_mode_ret;
}

static int prv_start(const struct pbl_camera *cam) {
  pbl_mutex_assert_held(&cam->state->lock, true);
  s_drv.starts++;

  return s_drv.start_ret;
}

static int prv_stop(const struct pbl_camera *cam) {
  pbl_mutex_assert_held(&cam->state->lock, true);
  s_drv.stops++;

  return 0;
}

static void prv_buffer_queued(const struct pbl_camera *cam) {
  s_drv.queued++;
}

static const struct pbl_camera_ops s_ops = {
  .get_modes = prv_get_modes,
  .set_mode = prv_set_mode,
  .start = prv_start,
  .stop = prv_stop,
  .buffer_queued = prv_buffer_queued,
};

PBL_CAMERA_STATE_DEFINE(s_cam);
static const struct pbl_camera s_cam = PBL_CAMERA_INIT(s_cam, "camera", nullptr, &s_ops);

static int prv_sensor_init(const struct pbl_camera_sensor *sensor) {
  return s_sensor_drv.init_ret;
}

static int prv_sensor_start(const struct pbl_camera_sensor *sensor,
                            const struct pbl_camera_mode *mode) {
  s_sensor_drv.mode = mode;

  return 0;
}

static int prv_sensor_stop(const struct pbl_camera_sensor *sensor) {
  s_sensor_drv.stops++;

  return 0;
}

static const struct pbl_camera_sensor_ops s_sensor_ops = {
  .init = prv_sensor_init,
  .start = prv_sensor_start,
  .stop = prv_sensor_stop,
};

PBL_DEVICE_STATE_DEFINE(s_sensor);
static const struct pbl_camera_sensor s_sensor =
    PBL_CAMERA_SENSOR_INIT(s_sensor, "sensor", nullptr, &s_sensor_ops, s_modes);

static uint8_t s_data[3][BUFFER_SIZE] PBL_CAMERA_BUFFER_ALIGNED;
static struct pbl_camera_buffer s_bufs[3];

PBL_TEST_SETUP(camera) {
  s_cam_device_state = (struct pbl_device_state){0};
  s_sensor_device_state = (struct pbl_device_state){0};
  s_cam_camera_state.queued = (struct pbl_camera_buffer_list){0};
  s_cam_camera_state.done = (struct pbl_camera_buffer_list){0};
  s_cam_camera_state.error = 0;
  s_cam_camera_state.mode_set = false;
  s_cam_camera_state.started = false;
  s_drv = (typeof(s_drv)){0};
  s_sensor_drv = (typeof(s_sensor_drv)){0};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_bufs); i++) {
    s_bufs[i] = (struct pbl_camera_buffer){.data = s_data[i], .size = BUFFER_SIZE};
  }
  pbl_test_assert_eq(pbl_device_init(&s_cam.dev), 0);
}

PBL_TEST_TEARDOWN(camera) {
  fake_mutex_reset(true);
  fake_sem_reset();
}

PBL_TEST(camera, not_ready) {
  const struct pbl_camera_mode *modes;
  struct pbl_camera_buffer *buf;
  size_t num_modes;

  s_cam_device_state = (struct pbl_device_state){0};

  pbl_test_assert_eq(pbl_camera_get_modes(&s_cam, &modes, &num_modes), -ENODEV);
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), -ENODEV);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), -ENODEV);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), -ENODEV);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -ENODEV);
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), -ENODEV);
}

PBL_TEST(camera, modes) {
  const struct pbl_camera_mode unknown = {
    .width = 16U,
    .height = 8U,
    .format = PBL_CAMERA_FORMAT_UYVY,
  };
  const struct pbl_camera_mode *modes;
  size_t num_modes;

  pbl_test_assert_eq(pbl_camera_get_modes(&s_cam, &modes, &num_modes), 0);
  pbl_test_assert(modes == s_modes);
  pbl_test_assert_eq(num_modes, PBL_ARRAY_SIZE(s_modes));
  pbl_test_assert_eq(pbl_camera_frame_size(&s_modes[0]), FRAME_SIZE);

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &unknown), -EINVAL);

  // A camera that cannot list its modes says why
  s_drv.get_modes_ret = -ENODEV;
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[1]), -ENODEV);
  s_drv.get_modes_ret = 0;

  s_drv.set_mode_ret = -EIO;
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[1]), -EIO);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), -ENOTCONN);

  s_drv.set_mode_ret = 0;
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[1]), 0);
  pbl_test_assert_eq(s_drv.mode.format, PBL_CAMERA_FORMAT_YUYV);
}

PBL_TEST(camera, enqueue_checks_buffers) {
  struct pbl_camera_buffer small = {.data = s_data[0], .size = BUFFER_SIZE / 2U};
  struct pbl_camera_buffer unaligned = {.data = &s_data[1][1], .size = BUFFER_SIZE};

  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), -ENOTCONN);

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &small), -EINVAL);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &unaligned), -EINVAL);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);

  // The buffers queued are for the frames of this mode
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[2]), -EBUSY);

  // Not started: the driver is not told
  pbl_test_assert_eq(s_drv.queued, 0U);
}

PBL_TEST(camera, compressed) {
  struct pbl_camera_buffer empty = {.data = s_data[0], .size = 0U};
  struct pbl_camera_buffer *buf = nullptr;

  pbl_test_assert_str_eq(pbl_camera_format_name(PBL_CAMERA_FORMAT_JPEG), "jpeg");

  // A byte per pixel, which the buffers need not hold
  pbl_test_assert_eq(pbl_camera_frame_size(&s_modes[3]), 64U * 32U);
  pbl_test_assert(BUFFER_SIZE < pbl_camera_frame_size(&s_modes[3]));

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[3]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &empty), -EINVAL);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);

  // A frame takes the bytes the driver tells
  pbl_camera_buffer_done(&s_cam, pbl_camera_buffer_get(&s_cam), 37U);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), 0);
  pbl_test_assert(buf == &s_bufs[0]);
  pbl_test_assert_eq(buf->bytesused, 37U);

  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
}

PBL_TEST(camera, capture) {
  struct pbl_camera_buffer *buf = nullptr;

  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -ENOTCONN);

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[1]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);
  pbl_test_assert_eq(s_drv.starts, 1U);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), -EALREADY);
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[2]), -EBUSY);

  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EAGAIN);

  // The driver fills the buffers in the order they were queued
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[0]);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[1]);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == nullptr);

  pbl_camera_buffer_done(&s_cam, &s_bufs[0], FRAME_SIZE);
  pbl_camera_buffer_done(&s_cam, &s_bufs[1], FRAME_SIZE - 4U);

  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), 0);
  pbl_test_assert(buf == &s_bufs[0]);
  pbl_test_assert_eq(buf->bytesused, FRAME_SIZE);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), 0);
  pbl_test_assert(buf == &s_bufs[1]);
  pbl_test_assert_eq(buf->bytesused, FRAME_SIZE - 4U);
  pbl_test_assert(s_bufs[1].timestamp_us >= s_bufs[0].timestamp_us);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EAGAIN);

  // A started driver is told of each buffer, as it may wait for one
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(s_drv.queued, 1U);
  pbl_test_assert_eq(s_bufs[0].bytesused, 0U);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[0]);

  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
  pbl_test_assert_eq(s_drv.stops, 1U);
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
  pbl_test_assert_eq(s_drv.stops, 1U);
}

PBL_TEST(camera, stop_hands_buffers_back) {
  struct pbl_camera_buffer *buf = nullptr;

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), 0);
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_bufs); i++) {
    pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[i]), 0);
  }
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);

  // One being filled, one complete and one waiting
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[0]);
  pbl_camera_buffer_done(&s_cam, &s_bufs[0], FRAME_SIZE);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[1]);

  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -ENOTCONN);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == nullptr);

  // A driver completing late does not queue a frame for the next capture
  pbl_camera_buffer_done(&s_cam, &s_bufs[1], FRAME_SIZE);

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[2]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[2]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EAGAIN);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[2]);
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
}

PBL_TEST(camera, stopped_hands_buffers_back) {
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[2]), -EBUSY);

  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
  pbl_test_assert_eq(s_drv.stops, 0U);
  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[2]), 0);

  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == nullptr);
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
}

static pbl_tick_t prv_stop_while_waiting(struct pbl_sem *sem) {
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);

  return 1U;
}

PBL_TEST(camera, stop_wakes_dequeue) {
  struct pbl_camera_buffer *buf = nullptr;

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);

  fake_sem_set_yield_callback(&s_cam_camera_state.done_sem, prv_stop_while_waiting);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_FOREVER), -ENOTCONN);
  pbl_test_assert_eq(s_drv.stops, 1U);
}

PBL_TEST(camera, error) {
  struct pbl_camera_buffer *buf = nullptr;

  // A stopped camera has nothing to fail
  pbl_camera_error(&s_cam, -EIO);

  pbl_test_assert_eq(pbl_camera_set_mode(&s_cam, &s_modes[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[1]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EAGAIN);

  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[0]);
  pbl_camera_buffer_done(&s_cam, &s_bufs[0], FRAME_SIZE);
  pbl_camera_error(&s_cam, -EIO);
  pbl_camera_error(&s_cam, -ETIMEDOUT);

  // The frame complete before the failure, then the first error until the camera stops
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), 0);
  pbl_test_assert(buf == &s_bufs[0]);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EIO);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EIO);

  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -ENOTCONN);

  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);
  pbl_test_assert_eq(pbl_camera_dequeue(&s_cam, &buf, PBL_NO_WAIT), -EAGAIN);
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
}

static int prv_start_taking_a_buffer(const struct pbl_camera *cam) {
  (void)pbl_camera_buffer_get(cam);

  return -EIO;
}

PBL_TEST(camera, start_failure) {
  static const struct pbl_camera_ops ops = {
    .get_modes = prv_get_modes,
    .set_mode = prv_set_mode,
    .start = prv_start_taking_a_buffer,
    .stop = prv_stop,
  };
  static const struct pbl_camera cam = PBL_CAMERA_INIT(s_cam, "camera", nullptr, &ops);

  pbl_test_assert_eq(pbl_camera_set_mode(&cam, &s_modes[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_enqueue(&cam, &s_bufs[1]), 0);

  // The driver took a buffer before it failed: both are back with the user
  pbl_test_assert_eq(pbl_camera_start(&cam), -EIO);
  pbl_test_assert_eq(pbl_camera_set_mode(&cam, &s_modes[2]), 0);

  pbl_test_assert_eq(pbl_camera_enqueue(&s_cam, &s_bufs[0]), 0);
  pbl_test_assert_eq(pbl_camera_start(&s_cam), 0);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == &s_bufs[0]);
  pbl_test_assert(pbl_camera_buffer_get(&s_cam) == nullptr);
  pbl_test_assert_eq(pbl_camera_stop(&s_cam), 0);
}

PBL_TEST(camera, sensor) {
  const struct pbl_camera_mode wanted = s_modes[1];
  const struct pbl_camera_mode unknown = {
    .width = 32U,
    .height = 8U,
    .format = PBL_CAMERA_FORMAT_RGB565,
  };
  const struct pbl_camera_mode *modes;
  size_t num_modes;

  pbl_test_assert_eq(pbl_camera_sensor_get_modes(&s_sensor, &modes, &num_modes), -ENODEV);
  pbl_test_assert_eq(pbl_camera_sensor_start(&s_sensor, &wanted), -ENODEV);
  pbl_test_assert_eq(pbl_camera_sensor_stop(&s_sensor), -ENODEV);

  s_sensor_drv.init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_sensor.dev), -EIO);

  s_sensor_device_state = (struct pbl_device_state){0};
  s_sensor_drv.init_ret = 0;
  pbl_test_assert_eq(pbl_device_init(&s_sensor.dev), 0);

  pbl_test_assert_eq(pbl_camera_sensor_get_modes(&s_sensor, &modes, &num_modes), 0);
  pbl_test_assert(modes == s_modes);
  pbl_test_assert_eq(num_modes, PBL_ARRAY_SIZE(s_modes));

  // The driver gets its own mode, not the copy of the caller
  pbl_test_assert_eq(pbl_camera_sensor_start(&s_sensor, &unknown), -EINVAL);
  pbl_test_assert_eq(pbl_camera_sensor_start(&s_sensor, &wanted), 0);
  pbl_test_assert(s_sensor_drv.mode == &s_modes[1]);

  pbl_test_assert_eq(pbl_camera_sensor_stop(&s_sensor), 0);
  pbl_test_assert_eq(s_sensor_drv.stops, 1U);
}
