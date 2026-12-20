/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/can.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_can_driver CAN controller drivers
 * @ingroup drivers_can
 * @brief Interface for CAN controller drivers.
 *
 * A driver embeds a struct pbl_can in its instance, sets it up with PBL_CAN_STATE_DEFINE() and
 * PBL_CAN_INIT(), and implements the struct pbl_can_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_can_state {
  struct pbl_mutex lock;
  struct pbl_sem tx_slots;
  struct pbl_can_config cfg;
  pbl_can_rx_callback_t rx_cb;
  void *rx_arg;
  pbl_can_state_callback_t state_cb;
  void *state_arg;
  uint32_t filters;
  struct pbl_can_stats stats;
  enum pbl_can_bus_state bus_state;
  bool configured;
  bool started;
};
/** @endcond */

/**
 * @brief Controller driver operations.
 *
 * init() is called from the device init. configure(), set_filter() and start() are called from a
 * thread with the device lock held, stop() also with interrupts locked. send(), abort() and
 * get_state() and recover() are called with interrupts locked.
 */
struct pbl_can_ops {
  /** Bring the controller up, stopped. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_can *can);
  /** Get the rate of the clock time quanta are counted in, in Hz. Returns 0 or a negative errno. */
  int (*get_core_clock)(const struct pbl_can *can, uint32_t *rate);
  /**
   * Apply the bit timing, the data phase's NULL without @ref PBL_CAN_MODE_FD, and the mode, on
   * the next start. Returns 0 or a negative errno.
   */
  int (*configure)(const struct pbl_can *can, const struct pbl_can_timing *nominal,
                   const struct pbl_can_timing *data, uint32_t mode);
  /**
   * Set acceptance filter @p idx, or disable it if @p filter is NULL, on the next start. Returns 0
   * or a negative errno.
   */
  int (*set_filter)(const struct pbl_can *can, uint8_t idx, const struct pbl_can_filter *filter);
  /** Join the bus. Returns 0 or a negative errno. */
  int (*start)(const struct pbl_can *can);
  /** Leave the bus, completing the frames in flight with @c -ENETDOWN. */
  void (*stop)(const struct pbl_can *can);
  /**
   * Queue a frame, calling pbl_can_tx_done() with @p cb and @p arg once it is done. Returns 0, or
   * @c -EBUSY if the controller has no room for it.
   */
  int (*send)(const struct pbl_can *can, const struct pbl_can_frame *frame,
              pbl_can_tx_callback_t cb, void *arg);
  /**
   * Abort the frame given to send() with @p cb and @p arg, which completes with @c -ECANCELED
   * unless it was sent. Other frames in flight go on, and a frame already done is left alone.
   */
  void (*abort)(const struct pbl_can *can, pbl_can_tx_callback_t cb, void *arg);
  /** Get the state and error counters, while started. Returns 0 or a negative errno. */
  int (*get_state)(const struct pbl_can *can, enum pbl_can_bus_state *state,
                   struct pbl_can_err_cnt *cnt);
  /**
   * Start the bus off recovery, with @ref PBL_CAN_MODE_MANUAL_RECOVERY. Returns 0 or a negative
   * errno.
   */
  int (*recover)(const struct pbl_can *can);
};

/** @brief A CAN controller. */
struct pbl_can {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_can_ops *ops;
  /** Runtime state. */
  struct pbl_can_state *state;
  /** Nominal bit timing limits. */
  const struct pbl_can_timing_limits *limits;
  /** Data phase bit timing limits, or NULL without CAN FD. */
  const struct pbl_can_timing_limits *data_limits;
  /** Supported modes, @c PBL_CAN_MODE_* flags. */
  uint32_t modes;
  /** Acceptance filters. */
  uint8_t num_filters;
};

/**
 * @brief Define the class state of controller @p sym, for the @c PBL_CAN_*_DEFINE() macro of a
 * driver.
 *
 * @param sym Symbol of the controller instance.
 * @param _tx_slots Frames the controller can have in flight.
 */
#define PBL_CAN_STATE_DEFINE(sym, _tx_slots)                   \
  PBL_DEVICE_STATE_DEFINE(sym);                                \
  static struct pbl_can_state sym##_can_state = {              \
    .lock = PBL_MUTEX_INITIALIZER,                             \
    .tx_slots = PBL_SEM_INITIALIZER((_tx_slots), (_tx_slots)), \
  }

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_can_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_can of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_CAN_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _limits Nominal bit timing limits.
 * @param _data_limits Data phase bit timing limits, or NULL without CAN FD.
 * @param _modes Supported modes.
 * @param _num_filters Acceptance filters.
 */
#define PBL_CAN_INIT(sym, _name, _parent, _ops, _limits, _data_limits, _modes, _num_filters) \
  {                                                                                          \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_can_dev_init, _parent, &pbl_can_class),     \
    .ops = (_ops),                                                                           \
    .state = &sym##_can_state,                                                               \
    .limits = (_limits),                                                                     \
    .data_limits = (_data_limits),                                                           \
    .modes = (_modes),                                                                       \
    .num_filters = (_num_filters),                                                           \
  }

/**
 * @brief Device init of every controller: calls the driver's init.
 *
 * @param dev Controller device.
 * @return 0 or a negative errno.
 */
int pbl_can_dev_init(const struct pbl_device *dev);

/**
 * @brief Hand a received frame to the receive callback.
 *
 * Called by the controller driver from its interrupt.
 *
 * @param can Controller.
 * @param frame Frame.
 */
void pbl_can_receive(const struct pbl_can *can, const struct pbl_can_frame *frame);

/**
 * @brief Complete a frame given to the driver's send().
 *
 * Called by the controller driver from its interrupt, or from its stop().
 *
 * @param can Controller.
 * @param cb Transmit callback given to send().
 * @param arg Callback argument given to send().
 * @param status 0, @c -ECANCELED or @c -ENETDOWN, as for @ref pbl_can_tx_callback_t.
 */
void pbl_can_tx_done(const struct pbl_can *can, pbl_can_tx_callback_t cb, void *arg, int status);

/**
 * @brief Report a state change.
 *
 * Called by the controller driver from its interrupt.
 *
 * @param can Controller.
 * @param state New state.
 * @param cnt Error counters.
 */
void pbl_can_report_state(const struct pbl_can *can, enum pbl_can_bus_state state,
                          struct pbl_can_err_cnt cnt);

/**
 * @brief Count an error.
 *
 * Called by the controller driver from its interrupt.
 *
 * @param can Controller.
 * @param error Kind of error.
 */
void pbl_can_report_error(const struct pbl_can *can, enum pbl_can_error error);

/** @} */
