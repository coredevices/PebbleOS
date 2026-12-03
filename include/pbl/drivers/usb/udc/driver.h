/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/power/charger.h>
#include <pbl/drivers/usb/udc.h>

/**
 * @defgroup drivers_udc_driver USB device controller drivers
 * @ingroup drivers_udc
 * @brief Interface for USB device controller drivers.
 *
 * A driver embeds a struct pbl_udc in its instance, sets it up with PBL_UDC_STATE_DEFINE() and
 * PBL_UDC_INIT(), and implements the struct pbl_udc_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_udc_state {
  const struct pbl_udc_callbacks *cb;
  void *arg;
  bool vbus;
  const struct pbl_udc *udc;
  struct pbl_charger_listener vbus_listener;
};
/** @endcond */

/** @brief Driver operations. */
struct pbl_udc_ops {
  /** Bring the controller up, disconnected. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_udc *udc);
  /** Connect to the bus. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_udc *udc);
  /** Disconnect from the bus. Returns 0 or a negative errno. */
  int (*disable)(const struct pbl_udc *udc);
  /** The speed the bus runs at, once enumerated. */
  enum pbl_udc_speed (*speed)(const struct pbl_udc *udc);
  /** Take the address the host gave. Returns 0 or a negative errno. */
  int (*set_address)(const struct pbl_udc *udc, uint8_t addr);
  /** Set an endpoint up. Returns 0 or a negative errno. */
  int (*ep_enable)(const struct pbl_udc *udc, uint8_t ep, enum pbl_udc_ep_type type, uint16_t mps);
  /** Shut an endpoint down, ending its transfer with @c -ECONNABORTED. */
  int (*ep_disable)(const struct pbl_udc *udc, uint8_t ep);
  /** Stall an endpoint, or clear its stall and its data toggle. */
  int (*ep_set_halt)(const struct pbl_udc *udc, uint8_t ep, bool halt);
  /** Start a transfer. Returns 0, @c -EBUSY if one is under way, or another negative errno. */
  int (*ep_queue)(const struct pbl_udc *udc, uint8_t ep, void *buf, size_t len);
  /**
   * Optional. Signal resume to the host that suspended the bus, a remote wakeup, from thread
   * context. Returns 0, @c -EALREADY if the bus is not suspended, @c -ENOTCONN if the device is
   * or gets disconnected, or another negative errno.
   */
  int (*wakeup)(const struct pbl_udc *udc);
};

/** @brief USB device controller. */
struct pbl_udc {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_udc_ops *ops;
  /** Runtime state. */
  struct pbl_udc_state *state;
  /** Number of endpoints in each direction, endpoint 0 included. */
  uint8_t num_eps;
  /** Fastest speed the controller and its PHY run at. */
  enum pbl_udc_speed max_speed;
  /** Capabilities, as @ref PBL_UDC_CAP_EP_ONE_DIR. */
  uint8_t caps;
  /** Charger on the connector's VBUS, or NULL when the board does not sense USB power. */
  const struct pbl_charger *vbus_charger;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_udc_class;

int pbl_udc_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of a controller.
 *
 * @param sym Symbol of the controller.
 */
#define PBL_UDC_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_udc_state sym##_udc_state

/**
 * @brief Initializer of a controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _num_eps Number of endpoints in each direction.
 * @param _max_speed Fastest speed, one of @ref pbl_udc_speed.
 * @param _caps Capabilities, as @ref PBL_UDC_CAP_EP_ONE_DIR, or 0.
 * @param _vbus_charger Charger on the connector's VBUS, or NULL.
 */
#define PBL_UDC_INIT(sym, _name, _parent, _ops, _num_eps, _max_speed, _caps, _vbus_charger) \
  {                                                                                         \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_udc_dev_init, _parent, &pbl_udc_class),    \
    .ops = (_ops),                                                                          \
    .state = &sym##_udc_state,                                                              \
    .num_eps = (_num_eps),                                                                  \
    .max_speed = (_max_speed),                                                              \
    .caps = (_caps),                                                                        \
    .vbus_charger = (_vbus_charger),                                                        \
  }

/**
 * @brief Report a bus event, from the controller's interrupt.
 *
 * @param udc Controller.
 * @param evt Event.
 * @param setup For @ref PBL_UDC_EVENT_SETUP, the 8 bytes of the setup packet.
 */
void pbl_udc_event(const struct pbl_udc *udc, enum pbl_udc_event evt, const uint8_t *setup);

/**
 * @brief Report USB power coming or going, from thread context, for a controller that senses it.
 *
 * The controller reports power absent from its init when it is.
 *
 * @param udc Controller.
 * @param present Whether USB power is present.
 */
void pbl_udc_vbus_changed(const struct pbl_udc *udc, bool present);

/**
 * @brief Report the end of a transfer, from the controller's interrupt.
 *
 * @param udc Controller.
 * @param ep Endpoint address.
 * @param ret Bytes moved, or a negative errno.
 */
void pbl_udc_xfer_done(const struct pbl_udc *udc, uint8_t ep, int ret);

/** @} */
