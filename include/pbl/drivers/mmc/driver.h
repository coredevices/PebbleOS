/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/mmc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_mmc_driver MMC host drivers
 * @ingroup drivers_mmc
 * @brief Interface for MMC host drivers.
 *
 * A driver embeds a struct pbl_mmc_host in its instance, sets it up with
 * PBL_MMC_HOST_STATE_DEFINE() and PBL_MMC_HOST_INIT(), and implements the struct
 * pbl_mmc_host_ops the class calls. The class calls the operations with the host claimed, so
 * they need no lock of their own.
 *
 * The class watches the card detect pin of a host that has one, and has the host polled when the
 * pin cannot interrupt. A controller that detects the
 * card itself implements @c get_cd and calls pbl_mmc_detect_change() when it changes.
 * @{
 */

struct pbl_mmc_host_ops;
struct pbl_mmc_host_state;

/** @brief MMC host. */
struct pbl_mmc_host {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_mmc_host_ops *ops;
  /** Runtime state. */
  struct pbl_mmc_host_state *state;
  /** What the host supports. */
  struct pbl_mmc_caps caps;
  /** Time the card detect pin stays unchanged before its listeners hear of it, in ms. */
  uint32_t cd_debounce_ms;
  /** Card detect pin, active with a card in the slot, or PBL_GPIO_NONE. */
  struct pbl_gpio cd;
};

/** @brief Host driver operations. */
struct pbl_mmc_host_ops {
  /** Optional. Bring the controller up, with the card unpowered. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_mmc_host *host);
  /** Apply I/O settings the class has checked. Returns 0 or a negative errno. */
  int (*set_ios)(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios);
  /**
   * Send a command, with the blocks the class has checked against the host's capabilities, and
   * wait for its outcome, as pbl_mmc_request() describes. Returns 0 or a negative errno.
   */
  int (*request)(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                 const struct pbl_mmc_data *data);
  /**
   * Optional, for a controller that detects the card itself. Returns 1 with a card in the slot,
   * 0 without or a negative errno.
   */
  int (*get_cd)(const struct pbl_mmc_host *host);
  /**
   * Required with @ref PBL_MMC_CAP_SDIO_IRQ. Unmask or mask the card interrupt, which the driver
   * masks itself before it calls pbl_mmc_sdio_irq().
   */
  void (*sdio_irq_enable)(const struct pbl_mmc_host *host, bool enable);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_mmc_host_state {
  struct pbl_mutex lock;
  const struct pbl_mmc_host *host;
  struct pbl_delayed_work detect;
  struct pbl_mmc_listener *listeners;
  pbl_mmc_sdio_irq_handler_t sdio_irq;
  void *sdio_irq_arg;
  bool poll;
  bool cd_saving;
};

extern const struct pbl_device_class pbl_mmc_host_class;
int pbl_mmc_host_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of a host.
 *
 * @param sym Symbol of the host.
 */
#define PBL_MMC_HOST_STATE_DEFINE(sym)                      \
  PBL_DEVICE_STATE_DEFINE(sym);                             \
  static struct pbl_mmc_host_state sym##_mmc_host_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                          \
  }

/**
 * @brief Initializer of a host.
 *
 * @param sym Symbol of the host, with its state defined by PBL_MMC_HOST_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _max_hz Highest card clock, in Hz.
 * @param _bus_width Data lines wired to the card: 1, 4 or 8.
 * @param _max_blocks Most blocks one command moves.
 * @param _flags @c PBL_MMC_CAP_* flags.
 * @param _cd_debounce_ms Time the card detect pin stays unchanged before its listeners hear of
 *                        it, in ms.
 * @param ... Card detect pin, from PBL_GPIO(), or PBL_GPIO_NONE.
 */
#define PBL_MMC_HOST_INIT(sym, _name, _parent, _ops, _max_hz, _bus_width, _max_blocks, _flags,     \
                          _cd_debounce_ms, ...)                                                    \
  {                                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_mmc_host_dev_init, _parent, &pbl_mmc_host_class), \
    .ops = (_ops),                                                                                 \
    .state = &sym##_mmc_host_state,                                                                \
    .caps =                                                                                        \
        {                                                                                          \
          .max_hz = (_max_hz),                                                                     \
          .bus_width = (_bus_width),                                                               \
          .max_blocks = (_max_blocks),                                                             \
          .flags = (_flags),                                                                       \
        },                                                                                         \
    .cd_debounce_ms = (_cd_debounce_ms),                                                           \
    .cd = __VA_ARGS__,                                                                             \
  }

/**
 * @brief Tell the class that the card detect of a host changed, from any context.
 *
 * The listeners are called once it has stayed unchanged for the debounce time.
 *
 * @param host Host.
 */
void pbl_mmc_detect_change(const struct pbl_mmc_host *host);

/**
 * @brief Signal the interrupt of the SDIO card of a host, from interrupt context.
 *
 * The driver masks the card interrupt first: sdio_irq_enable() unmasks it.
 *
 * @param host Host.
 */
void pbl_mmc_sdio_irq(const struct pbl_mmc_host *host);

/** @} */
