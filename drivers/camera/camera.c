/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/camera/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_camera, CONFIG_DRIVER_CAMERA_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_camera_class, "camera");

static void prv_list_put(struct pbl_camera_buffer_list *list, struct pbl_camera_buffer *buf) {
  buf->next = nullptr;
  if (list->tail != nullptr) {
    list->tail->next = buf;
  } else {
    list->head = buf;
  }
  list->tail = buf;
}

static struct pbl_camera_buffer *prv_list_get(struct pbl_camera_buffer_list *list) {
  struct pbl_camera_buffer *buf = list->head;

  if (buf != nullptr) {
    list->head = buf->next;
    if (list->head == nullptr) {
      list->tail = nullptr;
    }
    buf->next = nullptr;
  }

  return buf;
}

// Hands every buffer back to the user
static void prv_release_buffers(struct pbl_camera_state *state) {
  pbl_irq_lock();
  state->queued = (struct pbl_camera_buffer_list){0};
  state->done = (struct pbl_camera_buffer_list){0};
  pbl_irq_unlock();
}

static int prv_check_mode(const struct pbl_camera *cam, const struct pbl_camera_mode *mode) {
  const struct pbl_camera_mode *modes;
  size_t num_modes;
  int ret;

  ret = cam->ops->get_modes(cam, &modes, &num_modes);
  if (ret != 0) {
    return ret;
  }

  for (size_t i = 0; i < num_modes; i++) {
    if (modes[i].width == mode->width && modes[i].height == mode->height &&
        modes[i].format == mode->format) {
      return 0;
    }
  }

  return -EINVAL;
}

const char *pbl_camera_format_name(enum pbl_camera_format format) {
  switch (format) {
    case PBL_CAMERA_FORMAT_RGB565:
      return "rgb565";
    case PBL_CAMERA_FORMAT_RGB565_BE:
      return "rgb565be";
    case PBL_CAMERA_FORMAT_YUYV:
      return "yuyv";
    case PBL_CAMERA_FORMAT_YVYU:
      return "yvyu";
    case PBL_CAMERA_FORMAT_UYVY:
      return "uyvy";
    case PBL_CAMERA_FORMAT_VYUY:
      return "vyuy";
    case PBL_CAMERA_FORMAT_JPEG:
      return "jpeg";
    default:
      return "unknown";
  }
}

static bool prv_compressed(const struct pbl_camera_mode *mode) {
  return mode->format == PBL_CAMERA_FORMAT_JPEG;
}

size_t pbl_camera_frame_size(const struct pbl_camera_mode *mode) {
  size_t pixels = (size_t)mode->width * mode->height;

  return prv_compressed(mode) ? pixels : pixels * 2U;
}

int pbl_camera_get_modes(const struct pbl_camera *cam, const struct pbl_camera_mode **modes,
                         size_t *num_modes) {
  if (!pbl_device_is_ready(&cam->dev)) {
    return -ENODEV;
  }

  return cam->ops->get_modes(cam, modes, num_modes);
}

int pbl_camera_set_mode(const struct pbl_camera *cam, const struct pbl_camera_mode *mode) {
  struct pbl_camera_state *state = cam->state;
  int ret;

  if (!pbl_device_is_ready(&cam->dev)) {
    return -ENODEV;
  }

  pbl_mutex_lock(&state->lock, PBL_FOREVER);

  if (state->started || state->queued.head != nullptr) {
    pbl_mutex_unlock(&state->lock);
    return -EBUSY;
  }

  ret = prv_check_mode(cam, mode);
  if (ret != 0) {
    pbl_mutex_unlock(&state->lock);
    return ret;
  }

  ret = cam->ops->set_mode(cam, mode);
  if (ret == 0) {
    state->mode = *mode;
    state->mode_set = true;
  }

  pbl_mutex_unlock(&state->lock);

  return ret;
}

int pbl_camera_enqueue(const struct pbl_camera *cam, struct pbl_camera_buffer *buf) {
  struct pbl_camera_state *state = cam->state;

  if (!pbl_device_is_ready(&cam->dev)) {
    return -ENODEV;
  }

  pbl_mutex_lock(&state->lock, PBL_FOREVER);

  if (!state->mode_set) {
    pbl_mutex_unlock(&state->lock);
    return -ENOTCONN;
  }

  if (((uintptr_t)buf->data % PBL_CAMERA_BUFFER_ALIGN) != 0U ||
      (buf->size % PBL_CAMERA_BUFFER_ALIGN) != 0U || buf->size == 0U ||
      (!prv_compressed(&state->mode) && buf->size < pbl_camera_frame_size(&state->mode))) {
    pbl_mutex_unlock(&state->lock);
    return -EINVAL;
  }

  buf->bytesused = 0U;
  buf->timestamp_us = 0U;

  pbl_irq_lock();
  prv_list_put(&state->queued, buf);
  pbl_irq_unlock();

  if (state->started && cam->ops->buffer_queued != nullptr) {
    cam->ops->buffer_queued(cam);
  }

  pbl_mutex_unlock(&state->lock);

  return 0;
}

int pbl_camera_dequeue(const struct pbl_camera *cam, struct pbl_camera_buffer **buf,
                       pbl_timeout_t timeout) {
  struct pbl_camera_state *state = cam->state;
  int error;

  if (!pbl_device_is_ready(&cam->dev)) {
    return -ENODEV;
  }

  if (!state->started) {
    return -ENOTCONN;
  }

  if (pbl_sem_take(&state->done_sem, timeout) != 0) {
    return -EAGAIN;
  }

  pbl_irq_lock();
  *buf = prv_list_get(&state->done);
  error = state->error;
  pbl_irq_unlock();

  if (*buf != nullptr) {
    return 0;
  }

  // Stopped while waiting, which gave the semaphore without a frame
  if (error == 0) {
    return -ENOTCONN;
  }

  // Failed: the semaphore stays given for the next call
  pbl_sem_give(&state->done_sem);

  return error;
}

int pbl_camera_start(const struct pbl_camera *cam) {
  struct pbl_camera_state *state = cam->state;
  int ret;

  if (!pbl_device_is_ready(&cam->dev)) {
    return -ENODEV;
  }

  pbl_mutex_lock(&state->lock, PBL_FOREVER);

  if (state->started) {
    ret = -EALREADY;
  } else if (!state->mode_set) {
    ret = -ENOTCONN;
  } else {
    pbl_sem_reset(&state->done_sem);
    state->error = 0;
    state->started = true;
    ret = cam->ops->start(cam);
    if (ret != 0) {
      pbl_irq_lock();
      state->started = false;
      pbl_irq_unlock();
      prv_release_buffers(state);
    }
  }

  pbl_mutex_unlock(&state->lock);

  return ret;
}

int pbl_camera_stop(const struct pbl_camera *cam) {
  struct pbl_camera_state *state = cam->state;
  int ret;

  if (!pbl_device_is_ready(&cam->dev)) {
    return -ENODEV;
  }

  pbl_mutex_lock(&state->lock, PBL_FOREVER);

  if (!state->started) {
    prv_release_buffers(state);
    pbl_mutex_unlock(&state->lock);
    return 0;
  }

  ret = cam->ops->stop(cam);

  pbl_irq_lock();
  state->started = false;
  state->error = 0;
  pbl_irq_unlock();
  prv_release_buffers(state);

  // Wakes a user waiting for a frame
  pbl_sem_give(&state->done_sem);

  pbl_mutex_unlock(&state->lock);

  return ret;
}

struct pbl_camera_buffer *pbl_camera_buffer_get(const struct pbl_camera *cam) {
  struct pbl_camera_buffer *buf;

  pbl_irq_lock();
  buf = prv_list_get(&cam->state->queued);
  pbl_irq_unlock();

  return buf;
}

void pbl_camera_buffer_done(const struct pbl_camera *cam, struct pbl_camera_buffer *buf,
                            size_t bytesused) {
  struct pbl_camera_state *state = cam->state;

  buf->bytesused = bytesused;
  buf->timestamp_us = pbl_uptime_us();

  pbl_irq_lock();
  if (!state->started) {
    pbl_irq_unlock();
    return;
  }
  prv_list_put(&state->done, buf);
  pbl_irq_unlock();

  pbl_sem_give(&state->done_sem);
}

void pbl_camera_error(const struct pbl_camera *cam, int error) {
  struct pbl_camera_state *state = cam->state;

  pbl_irq_lock();
  if (!state->started || state->error != 0) {
    pbl_irq_unlock();
    return;
  }
  state->error = error;
  pbl_irq_unlock();

  pbl_sem_give(&state->done_sem);
}

int pbl_camera_dev_init(const struct pbl_device *dev) {
  const struct pbl_camera *cam = PBL_CONTAINER_OF(dev, const struct pbl_camera, dev);

  if (cam->ops->init != nullptr) {
    return cam->ops->init(cam);
  }

  return 0;
}
