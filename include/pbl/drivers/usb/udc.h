/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/cache.h>
#include <pbl/util/math.h>

/**
 * @defgroup drivers_udc USB device controller
 * @ingroup drivers
 * @brief The device side of a USB controller, which the USB device stack drives.
 *
 * Endpoints are named by their address: the number, with @ref PBL_UDC_EP_IN for the IN direction.
 * Endpoint 0 is set up by the driver; the stack runs control transfers on it as a pair, 0x00 and
 * 0x80.
 *
 * Transfers are queued one at a time per endpoint with pbl_udc_ep_queue(). An IN transfer sends
 * its bytes, a zero-length packet when it has none; an OUT transfer ends with a short packet or
 * once its buffer is full. The driver reports the end of each with pbl_udc_xfer_done(), and bus
 * events, setup packets among them, with pbl_udc_event(), both from its interrupt, or from the
 * caller's context when an endpoint call ends a transfer itself. The stack's callbacks run there:
 * they hand the end of a data transfer to its function at once, and pass bus events and endpoint 0
 * on to the stack's thread.
 *
 * Controllers may move transfers by DMA. Buffers are then in memory the controller reaches and
 * aligned to @ref PBL_UDC_BUF_ALIGN; OUT ones, but for endpoint 0, take whole packets and share no
 * data cache line with other data.
 *
 * The driver takes the address as soon as the stack sets it, before the status stage of the
 * SET_ADDRESS request, as controllers that apply it in hardware need.
 *
 * A board that senses USB power gives the controller the charger on the connector's VBUS, and a
 * controller that senses it itself reports it with pbl_udc_vbus_changed(). The class then reports
 * power coming and going as @ref PBL_UDC_EVENT_VBUS_READY and @ref PBL_UDC_EVENT_VBUS_REMOVED,
 * from thread context, for the stack to connect only while it is there.
 * @{
 */

/** Direction bit of an IN endpoint address. */
#define PBL_UDC_EP_IN 0x80U

/**
 * Capability of a controller whose endpoint numbers each serve one direction: endpoint n is IN
 * or OUT, not both.
 */
#define PBL_UDC_CAP_EP_ONE_DIR 0x01U

/** Alignment of transfer buffers: a data cache line, a word at least. */
#define PBL_UDC_BUF_ALIGN PBL_MAX(PBL_DCACHE_LINE_SIZE, 4U)

/** @brief Endpoint transfer types, as the endpoint descriptor gives them. */
enum pbl_udc_ep_type {
  /** Control. */
  PBL_UDC_EP_CONTROL = 0,
  /** Isochronous. */
  PBL_UDC_EP_ISOCHRONOUS = 1,
  /** Bulk. */
  PBL_UDC_EP_BULK = 2,
  /** Interrupt. */
  PBL_UDC_EP_INTERRUPT = 3,
};

/** @brief Bus speeds. */
enum pbl_udc_speed {
  /** Full speed, 12 Mb/s. */
  PBL_UDC_SPEED_FULL,
  /** High speed, 480 Mb/s. */
  PBL_UDC_SPEED_HIGH,
};

/** @brief Bus events. */
enum pbl_udc_event {
  /** The host reset the bus: the device is back to its default state, at address 0. */
  PBL_UDC_EVENT_RESET,
  /** The bus speed is known, after a reset. */
  PBL_UDC_EVENT_ENUMERATED,
  /** The bus went idle. */
  PBL_UDC_EVENT_SUSPEND,
  /** The bus is active again. */
  PBL_UDC_EVENT_RESUME,
  /** A setup packet arrived on endpoint 0. */
  PBL_UDC_EVENT_SETUP,
  /** USB power appeared: a host may be there. */
  PBL_UDC_EVENT_VBUS_READY,
  /** USB power went away: the host is gone. */
  PBL_UDC_EVENT_VBUS_REMOVED,
};

struct pbl_udc;

/** @brief What the stack does with what a controller reports, from its interrupt. */
struct pbl_udc_callbacks {
  /** A bus event; for @ref PBL_UDC_EVENT_SETUP, @p setup holds the 8 bytes of the packet. */
  void (*event)(const struct pbl_udc *udc, enum pbl_udc_event evt, const uint8_t *setup, void *arg);
  /** The transfer queued on @p ep ended: @p ret bytes moved, or a negative errno. */
  void (*xfer_done)(const struct pbl_udc *udc, uint8_t ep, int ret, void *arg);
};

/** @brief The device controller of the board, for the USB device stack. */
extern const struct pbl_udc *const UDC;

/**
 * @brief Bring the controller up, for a user that may run before the devices are initialized.
 *
 * @param udc Controller.
 * @return 0 or a negative errno.
 */
int pbl_udc_init(const struct pbl_udc *udc);

/**
 * @brief The number of endpoints in each direction, endpoint 0 included.
 *
 * @param udc Controller.
 * @return Number of endpoints.
 */
uint8_t pbl_udc_num_eps(const struct pbl_udc *udc);

/**
 * @brief The fastest speed the controller and its PHY run at.
 *
 * @param udc Controller.
 * @return Speed.
 */
enum pbl_udc_speed pbl_udc_max_speed(const struct pbl_udc *udc);

/**
 * @brief The capabilities of the controller.
 *
 * @param udc Controller.
 * @return Capabilities, as @ref PBL_UDC_CAP_EP_ONE_DIR.
 */
uint8_t pbl_udc_caps(const struct pbl_udc *udc);

/**
 * @brief Take what the controller reports.
 *
 * @param udc Controller.
 * @param cb Callbacks, which run from the controller's interrupt.
 * @param arg Argument of the callbacks.
 */
void pbl_udc_register(const struct pbl_udc *udc, const struct pbl_udc_callbacks *cb, void *arg);

/**
 * @brief Connect to the bus.
 *
 * @param udc Controller.
 * @return 0, @c -ENODEV if the controller is not ready, or another negative errno.
 */
int pbl_udc_enable(const struct pbl_udc *udc);

/**
 * @brief Disconnect from the bus.
 *
 * @param udc Controller.
 * @return 0 or a negative errno.
 */
int pbl_udc_disable(const struct pbl_udc *udc);

/**
 * @brief Check whether USB power is present.
 *
 * @param udc Controller.
 * @return true while it is, and always on a board that does not sense it.
 */
bool pbl_udc_vbus_present(const struct pbl_udc *udc);

/**
 * @brief Signal resume to the host that suspended the bus, a remote wakeup, from thread context.
 *
 * The host must have allowed it; the stack checks that.
 *
 * @param udc Controller.
 * @return 0, @c -ENOTSUP if the controller cannot, @c -EALREADY if the bus is not suspended, or
 *         another negative errno.
 */
int pbl_udc_wakeup(const struct pbl_udc *udc);

/**
 * @brief The speed the bus runs at, once enumerated.
 *
 * @param udc Controller.
 * @return Speed.
 */
enum pbl_udc_speed pbl_udc_speed(const struct pbl_udc *udc);

/**
 * @brief Take the address the host gave, before the status stage of its request.
 *
 * @param udc Controller.
 * @param addr Address.
 * @return 0 or a negative errno.
 */
int pbl_udc_set_address(const struct pbl_udc *udc, uint8_t addr);

/**
 * @brief Set an endpoint up.
 *
 * @param udc Controller.
 * @param ep Endpoint address.
 * @param type Transfer type.
 * @param mps Maximum packet size.
 * @return 0, @c -EINVAL for an endpoint the controller lacks, or another negative errno.
 */
int pbl_udc_ep_enable(const struct pbl_udc *udc, uint8_t ep, enum pbl_udc_ep_type type,
                      uint16_t mps);

/**
 * @brief Shut an endpoint down.
 *
 * @param udc Controller.
 * @param ep Endpoint address.
 * @return 0 or a negative errno.
 */
int pbl_udc_ep_disable(const struct pbl_udc *udc, uint8_t ep);

/**
 * @brief Stall an endpoint, or clear its stall.
 *
 * @param udc Controller.
 * @param ep Endpoint address.
 * @param halt Whether to stall it.
 * @return 0 or a negative errno.
 */
int pbl_udc_ep_set_halt(const struct pbl_udc *udc, uint8_t ep, bool halt);

/**
 * @brief Start a transfer.
 *
 * @param udc Controller.
 * @param ep Endpoint address.
 * @param buf Data to send, or room for what arrives, until the transfer ends, aligned to
 *            @ref PBL_UDC_BUF_ALIGN.
 * @param len Its length, in bytes.
 * @return 0, @c -EBUSY if a transfer is under way on the endpoint, @c -EINVAL if the buffer does
 *         not suit the controller's DMA, or another negative errno.
 */
int pbl_udc_ep_queue(const struct pbl_udc *udc, uint8_t ep, void *buf, size_t len);

/** @} */
