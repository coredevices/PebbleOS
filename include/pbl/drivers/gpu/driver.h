/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>
#include <pbl/drivers/gpu.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_gpu_driver GPU drivers
 * @ingroup drivers_gpu
 * @brief Interface for GPU drivers.
 *
 * A driver embeds a struct pbl_gpu in its instance, sets it up with PBL_GPU_STATE_DEFINE() and
 * PBL_GPU_INIT(), implements the struct pbl_gpu_ops the class calls and ends each job with
 * pbl_gpu_complete().
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_gpu_state {
  /** Taken while a job runs. */
  struct pbl_sem free;
  int status;
  pbl_gpu_done_t done;
  void *arg;
};
/** @endcond */

/**
 * @brief GPU driver operations.
 *
 * The class layer checks the job against the capabilities, clips it to the target and runs one
 * at a time; drivers draw, and look after the caches of the buffers. A job a driver starts ends
 * with pbl_gpu_complete(), from its interrupt or before the operation returns.
 */
struct pbl_gpu_ops {
  /** Set the GPU up. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_gpu *gpu);
  /**
   * Start filling @p rect, within @p dst and not empty, with @p argb, blended if not opaque.
   * Returns 0 once started, or a negative errno for a job not started.
   */
  int (*fill)(const struct pbl_gpu *gpu, const struct pbl_gpu_buffer *dst,
              const struct pbl_gpu_rect *rect, uint32_t argb);
  /**
   * Start drawing @p blit over @p dst, touching only @p clip, within @p dst and not empty.
   * Returns 0 once started, or a negative errno for a job not started.
   */
  int (*blit)(const struct pbl_gpu *gpu, const struct pbl_gpu_buffer *dst,
              const struct pbl_gpu_rect *clip, const struct pbl_gpu_blit *blit);
  /** Optional. Stop the job running, which then completes. */
  void (*abort)(const struct pbl_gpu *gpu);
};

/** @brief A GPU. */
struct pbl_gpu {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_gpu_ops *ops;
  /** Runtime state. */
  struct pbl_gpu_state *state;
  /** Capabilities. */
  struct pbl_gpu_caps caps;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_gpu_class;
/** @endcond */

/**
 * @brief Define the class state of GPU @p sym, for the @c PBL_*_DEFINE() macro of a driver.
 *
 * @param sym Symbol of the GPU instance.
 */
#define PBL_GPU_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_gpu_state sym##_gpu_state = {.free = PBL_SEM_INITIALIZER(1, 1)}

/**
 * @brief Initializer for the struct pbl_gpu of GPU @p sym.
 *
 * @param sym Symbol of the GPU instance, with its state defined by PBL_GPU_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param ... Capabilities, designated initializers of struct pbl_gpu_caps.
 */
#define PBL_GPU_INIT(sym, _name, _parent, _ops, ...)                                     \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_gpu_dev_init, _parent, &pbl_gpu_class), \
    .ops = (_ops), .state = &sym##_gpu_state, .caps = {__VA_ARGS__}                      \
  }

/**
 * @brief Device init of every GPU: calls the driver's init.
 *
 * @param dev GPU device.
 * @return 0 or a negative errno.
 */
int pbl_gpu_dev_init(const struct pbl_device *dev);

/**
 * @brief End the job running, for drivers. Callable from an interrupt.
 *
 * @param gpu GPU.
 * @param status 0 or a negative errno.
 */
void pbl_gpu_complete(const struct pbl_gpu *gpu, int status);

/** @} */
