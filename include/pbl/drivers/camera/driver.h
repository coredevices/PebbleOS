/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include <pbl/device.h>
#include <pbl/drivers/camera.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_camera_driver Camera drivers
 * @ingroup drivers_camera
 * @brief Interface for camera drivers.
 *
 * A driver embeds a struct pbl_camera in its instance, sets it up with
 * PBL_CAMERA_STATE_DEFINE() and PBL_CAMERA_INIT(), and implements the struct pbl_camera_ops the
 * class calls, one at a time.
 *
 * The class keeps the buffers. A started driver takes the one to fill next with
 * pbl_camera_buffer_get() and hands it back with pbl_camera_buffer_done(), both from any
 * context. A driver left without a buffer drops frames, and hears of the next one queued through
 * its @c buffer_queued operation. A driver that can no longer capture tells its user with
 * pbl_camera_error().
 * @{
 */

struct pbl_camera_ops;
struct pbl_camera_state;

/** @brief Camera. */
struct pbl_camera {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_camera_ops *ops;
  /** Runtime state. */
  struct pbl_camera_state *state;
};

/** @brief Camera driver operations. */
struct pbl_camera_ops {
  /** Optional. Bring the hardware up, not capturing. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_camera *cam);
  /** Get the modes, as pbl_camera_get_modes(). Returns 0 or a negative errno. */
  int (*get_modes)(const struct pbl_camera *cam, const struct pbl_camera_mode **modes,
                   size_t *num_modes);
  /** Set one of the modes, while stopped. Returns 0 or a negative errno. */
  int (*set_mode)(const struct pbl_camera *cam, const struct pbl_camera_mode *mode);
  /** Start capturing in the mode set. Returns 0 or a negative errno. */
  int (*start)(const struct pbl_camera *cam);
  /**
   * Stop capturing, and no longer use any buffer once it returns. Returns 0 or a negative errno.
   */
  int (*stop)(const struct pbl_camera *cam);
  /** Optional. A buffer was queued to the started camera, for a driver left without one. */
  void (*buffer_queued)(const struct pbl_camera *cam);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_camera_buffer_list {
  struct pbl_camera_buffer *head;
  struct pbl_camera_buffer *tail;
};

struct pbl_camera_state {
  struct pbl_mutex lock;
  struct pbl_sem done_sem;
  struct pbl_camera_buffer_list queued;
  struct pbl_camera_buffer_list done;
  struct pbl_camera_mode mode;
  int error;
  bool mode_set;
  bool started;
};

extern const struct pbl_device_class pbl_camera_class;
int pbl_camera_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of a camera.
 *
 * @param sym Symbol of the camera.
 */
#define PBL_CAMERA_STATE_DEFINE(sym)                    \
  PBL_DEVICE_STATE_DEFINE(sym);                         \
  static struct pbl_camera_state sym##_camera_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                      \
    .done_sem = PBL_SEM_INITIALIZER(0, UINT32_MAX),     \
  }

/**
 * @brief Initializer of a camera.
 *
 * @param sym Symbol of the camera, with its state defined by PBL_CAMERA_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_CAMERA_INIT(sym, _name, _parent, _ops)                                             \
  {                                                                                            \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_camera_dev_init, _parent, &pbl_camera_class), \
    .ops = (_ops),                                                                             \
    .state = &sym##_camera_state,                                                              \
  }

/**
 * @brief Take the next buffer to fill, from any context.
 *
 * @param cam Started camera.
 * @return The buffer queued the longest ago, or NULL without one.
 */
struct pbl_camera_buffer *pbl_camera_buffer_get(const struct pbl_camera *cam);

/**
 * @brief Hand a filled buffer to the user of a camera, from any context.
 *
 * @param cam Camera.
 * @param buf Buffer, from pbl_camera_buffer_get().
 * @param bytesused Bytes of the frame in it.
 */
void pbl_camera_buffer_done(const struct pbl_camera *cam, struct pbl_camera_buffer *buf,
                            size_t bytesused);

/**
 * @brief Report that a started camera can no longer capture, from any context.
 *
 * Its user gets the error from pbl_camera_dequeue(), after the frames already complete, until it
 * stops the camera.
 *
 * @param cam Camera.
 * @param error Negative errno.
 */
void pbl_camera_error(const struct pbl_camera *cam, int error);

/** @} */
