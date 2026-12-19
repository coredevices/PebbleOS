/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/esc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup subsys_ethercat EtherCAT
 * @ingroup subsys
 * @brief EtherCAT device on an EtherCAT slave controller.
 *
 * A device runs the EtherCAT state machine (ESM) the master drives, the mailbox and the process
 * data exchange of one EtherCAT slave controller (ESC). Mailbox protocols, such as CANopen over
 * EtherCAT, register a handler for their messages; the application, or the protocol, sizes the
 * process data and fills it from its callbacks:
 *
 * @code{.c}
 * static uint16_t prv_state(struct pbl_ethercat *ec, uint8_t from, uint8_t to, void *arg) {
 *   if (to == PBL_ESC_AL_STATE_SAFEOP) {
 *     (void)pbl_ethercat_set_pd_size(ec, sizeof(outputs), sizeof(inputs));
 *   }
 *   return PBL_ETHERCAT_AL_NO_ERROR;
 * }
 *
 * ret = pbl_ethercat_init(&s_ec, &cfg);
 * ret = pbl_ethercat_start(&s_ec);
 * @endcode
 *
 * Devices run on a thread of their own, which calls the callbacks and the mailbox handlers, with
 * no lock of the device held. Calls return 0 or a negative errno.
 * @{
 */

/**
 * @name Mailbox types
 * @{
 */
#define PBL_ETHERCAT_MBX_ERR 0x00U
#define PBL_ETHERCAT_MBX_AOE 0x01U
#define PBL_ETHERCAT_MBX_EOE 0x02U
#define PBL_ETHERCAT_MBX_COE 0x03U
#define PBL_ETHERCAT_MBX_FOE 0x04U
#define PBL_ETHERCAT_MBX_SOE 0x05U
#define PBL_ETHERCAT_MBX_VOE 0x0fU
/** @} */

/** Size of the mailbox header, in bytes. */
#define PBL_ETHERCAT_MBX_HDR_LEN 6U

/**
 * @name AL status codes
 * @{
 */
#define PBL_ETHERCAT_AL_NO_ERROR               0x0000U
#define PBL_ETHERCAT_AL_UNSPECIFIED            0x0001U
#define PBL_ETHERCAT_AL_NO_MEMORY              0x0002U
#define PBL_ETHERCAT_AL_INVALID_STATE_CHANGE   0x0011U
#define PBL_ETHERCAT_AL_UNKNOWN_STATE          0x0012U
#define PBL_ETHERCAT_AL_BOOT_NOT_SUPPORTED     0x0013U
#define PBL_ETHERCAT_AL_INVALID_MBX_CONFIG     0x0016U
#define PBL_ETHERCAT_AL_INVALID_SM_CONFIG      0x0017U
#define PBL_ETHERCAT_AL_NO_VALID_INPUTS        0x0018U
#define PBL_ETHERCAT_AL_NO_VALID_OUTPUTS       0x0019U
#define PBL_ETHERCAT_AL_SYNC_ERROR             0x001aU
#define PBL_ETHERCAT_AL_SM_WATCHDOG            0x001bU
#define PBL_ETHERCAT_AL_INVALID_SM_TYPES       0x001cU
#define PBL_ETHERCAT_AL_INVALID_OUTPUT_CONFIG  0x001dU
#define PBL_ETHERCAT_AL_INVALID_INPUT_CONFIG   0x001eU
#define PBL_ETHERCAT_AL_INVALID_WD_CONFIG      0x001fU
#define PBL_ETHERCAT_AL_INVALID_INPUT_MAPPING  0x0024U
#define PBL_ETHERCAT_AL_INVALID_OUTPUT_MAPPING 0x0025U
#define PBL_ETHERCAT_AL_INCONSISTENT_SETTINGS  0x0026U
#define PBL_ETHERCAT_AL_INVALID_DC_SYNC        0x0030U
#define PBL_ETHERCAT_AL_DC_SYNC0_CYCLE         0x0036U
/** @} */

struct pbl_ethercat;

/**
 * @brief What an application gets of the device's layout, generated with its SII content.
 *
 * The mailbox and process data SyncManagers must be configured as the SII says for the master
 * to reach the device: their start addresses and the mailbox sizes are checked against these.
 */
struct pbl_ethercat_device {
  /** SII EEPROM content, for controllers whose EEPROM the PDI emulates. */
  const uint8_t *sii;
  /** Size of @ref sii in bytes. */
  size_t sii_len;
  /** Start of the receive mailbox, SyncManager 0, written by the master. */
  uint16_t mbx_out_start;
  /** Size of the receive mailbox. */
  uint16_t mbx_out_size;
  /** Start of the send mailbox, SyncManager 1, read by the master. */
  uint16_t mbx_in_start;
  /** Size of the send mailbox. */
  uint16_t mbx_in_size;
  /** Start of the outputs, SyncManager 2. */
  uint16_t pd_out_start;
  /** Start of the inputs, SyncManager 3. */
  uint16_t pd_in_start;
};

/** @brief Device callbacks, each optional, all called from the device's thread. */
struct pbl_ethercat_callbacks {
  /**
   * A state change, from @p from to @p to. Called before a change the master requests, which it
   * may refuse, and after one the device makes, such as on a watchdog expiry.
   *
   * Going to SafeOp, pbl_ethercat_set_pd_size() sets the process data sizes.
   *
   * @param ec Device.
   * @param from Current state, @c PBL_ESC_AL_STATE_*.
   * @param to New state.
   * @param arg Callback argument.
   * @return @ref PBL_ETHERCAT_AL_NO_ERROR, or an AL status code to refuse a change the master
   * requests.
   */
  uint16_t (*state)(struct pbl_ethercat *ec, uint8_t from, uint8_t to, void *arg);
  /**
   * Outputs received from the master, in Op.
   *
   * @param ec Device.
   * @param data Outputs.
   * @param len Size of the outputs, in bytes.
   * @param arg Callback argument.
   */
  void (*outputs)(struct pbl_ethercat *ec, const uint8_t *data, size_t len, void *arg);
  /**
   * Inputs for the master, in SafeOp and Op, right after the outputs of the same cycle.
   *
   * @param ec Device.
   * @param[out] data Inputs.
   * @param len Size of the inputs, in bytes.
   * @param arg Callback argument.
   */
  void (*inputs)(struct pbl_ethercat *ec, uint8_t *data, size_t len, void *arg);
};

/** @brief A mailbox protocol handler. */
struct pbl_ethercat_mbx_handler {
  /** Mailbox type, @c PBL_ETHERCAT_MBX_*. */
  uint8_t type;
  /**
   * A message received.
   *
   * @param ec Device.
   * @param data Message, past the mailbox header.
   * @param len Size of the message in bytes.
   * @param arg Callback argument.
   */
  void (*receive)(struct pbl_ethercat *ec, const uint8_t *data, size_t len, void *arg);
  /** Callback argument. */
  void *arg;
};

/** @brief Device configuration. */
struct pbl_ethercat_config {
  /** Controller. */
  const struct pbl_esc *esc;
  /** Layout. */
  const struct pbl_ethercat_device *dev;
  /** Callbacks, or NULL. */
  const struct pbl_ethercat_callbacks *cb;
  /** Callback argument. */
  void *arg;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_ethercat__msg {
  uint16_t len;
  uint8_t data[CONFIG_ETHERCAT_MBX_SIZE_MAX];
};

struct pbl_ethercat {
  struct pbl_ethercat_config cfg;
  const struct pbl_ethercat_mbx_handler *handlers[CONFIG_ETHERCAT_MBX_HANDLERS];
  struct pbl_work event_work;
  struct pbl_work error_work;
  struct pbl_delayed_work wd_work;
  struct pbl_mutex lock;
  struct pbl_ethercat__msg txq[CONFIG_ETHERCAT_MBX_QUEUE];
  uint8_t tx_head;
  uint8_t tx_count;
  struct pbl_ethercat__msg last;
  uint8_t mbx[CONFIG_ETHERCAT_MBX_SIZE_MAX];
  uint8_t pd_out[CONFIG_ETHERCAT_PD_SIZE_MAX];
  uint8_t pd_in[CONFIG_ETHERCAT_PD_SIZE_MAX];
  uint32_t mask;
  uint16_t out_len;
  uint16_t in_len;
  uint16_t error_code;
  uint16_t local_error;
  uint8_t state;
  uint8_t rx_cnt;
  uint8_t tx_cnt;
  bool error;
  bool dc;
  bool mbx_busy;
  bool started;
};
/** @endcond */

/**
 * @brief Initialize a device, stopped.
 *
 * @param ec Device.
 * @param cfg Configuration, copied.
 * @return 0, or @c -EINVAL for an invalid configuration.
 */
int pbl_ethercat_init(struct pbl_ethercat *ec, const struct pbl_ethercat_config *cfg);

/**
 * @brief Register a mailbox protocol handler, on a stopped device.
 *
 * @param ec Device.
 * @param handler Handler, kept by the caller.
 * @return 0, @c -EALREADY if the type has a handler, or @c -ENOSPC past
 * @c CONFIG_ETHERCAT_MBX_HANDLERS.
 */
int pbl_ethercat_mbx_register(struct pbl_ethercat *ec,
                              const struct pbl_ethercat_mbx_handler *handler);

/**
 * @brief Start the device: give the controller its SII content if it emulates the EEPROM, enable
 * its interrupts and enter Init.
 *
 * @param ec Device.
 * @return 0, @c -EALREADY if started, or a negative errno from the controller.
 */
int pbl_ethercat_start(struct pbl_ethercat *ec);

/**
 * @brief Stop the device: back to Init and the controller's interrupts disabled.
 *
 * @param ec Device.
 * @return 0 or a negative errno from the controller.
 */
int pbl_ethercat_stop(struct pbl_ethercat *ec);

/**
 * @brief Get the state.
 *
 * @param ec Device.
 * @return State, @c PBL_ESC_AL_STATE_*.
 */
uint8_t pbl_ethercat_state(struct pbl_ethercat *ec);

/**
 * @brief Set the process data sizes, from the state callback going to SafeOp.
 *
 * @param ec Device.
 * @param out_len Size of the outputs, in bytes.
 * @param in_len Size of the inputs, in bytes.
 * @return 0, or @c -ENOSPC past @c CONFIG_ETHERCAT_PD_SIZE_MAX.
 */
int pbl_ethercat_set_pd_size(struct pbl_ethercat *ec, size_t out_len, size_t in_len);

/**
 * @brief Largest message a mailbox protocol sends or receives, past the mailbox header.
 *
 * @param ec Device.
 * @return Size in bytes.
 */
size_t pbl_ethercat_mbx_max(struct pbl_ethercat *ec);

/**
 * @brief Send a mailbox message, in PreOp, SafeOp or Op.
 *
 * @param ec Device.
 * @param type Mailbox type, @c PBL_ETHERCAT_MBX_*.
 * @param data Message, past the mailbox header.
 * @param len Size of the message in bytes.
 * @return 0, @c -EMSGSIZE if longer than pbl_ethercat_mbx_max(), @c -ENOTCONN in Init, or
 * @c -EAGAIN if @c CONFIG_ETHERCAT_MBX_QUEUE messages wait.
 */
int pbl_ethercat_mbx_send(struct pbl_ethercat *ec, uint8_t type, const uint8_t *data, size_t len);

/**
 * @brief Report a local error: the device goes from Op to SafeOp, and shows the error to the
 * master until it acknowledges it.
 *
 * @param ec Device.
 * @param code AL status code.
 * @return 0.
 */
int pbl_ethercat_error(struct pbl_ethercat *ec, uint16_t code);

/** @} */
