/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_reset_cause Reset cause
 * @ingroup drivers
 * @brief Reset cause class.
 *
 * A reset cause is a struct pbl_reset_cause device: the block that latches why the system last
 * reset, such as the power or clock controller of the SoC. The cause is read when the device comes
 * up, so it stays available once the hardware latch is cleared.
 *
 * @code{.c}
 * pbl_reset_cause_t causes;
 *
 * if (pbl_reset_cause_get(RESET_CAUSE, &causes) == 0) {
 *   (void)pbl_reset_cause_clear(RESET_CAUSE);
 * }
 * @endcode
 * @{
 */

/** @brief Reset causes, as PBL_RESET_CAUSE_* flags. */
typedef uint32_t pbl_reset_cause_t;

/**
 * @name Reset causes
 * @{
 */
/** Power-on. */
#define PBL_RESET_CAUSE_POWER_ON PBL_BIT(0)
/** Supply below the brown-out threshold. */
#define PBL_RESET_CAUSE_BROWN_OUT PBL_BIT(1)
/** Reset pin. */
#define PBL_RESET_CAUSE_PIN PBL_BIT(2)
/** Software request. */
#define PBL_RESET_CAUSE_SOFTWARE PBL_BIT(3)
/** Watchdog expiry. */
#define PBL_RESET_CAUSE_WATCHDOG PBL_BIT(4)
/** CPU lockup. */
#define PBL_RESET_CAUSE_LOCKUP PBL_BIT(5)
/** Illegal low-power mode entry. */
#define PBL_RESET_CAUSE_LOW_POWER PBL_BIT(6)
/** Wake-up from a power-off state. */
#define PBL_RESET_CAUSE_WAKEUP PBL_BIT(7)
/** @} */

struct pbl_reset_cause;

/** @brief Reset cause driver operations. */
struct pbl_reset_cause_ops {
  /** Read the causes latched by the hardware, as PBL_RESET_CAUSE_* flags. */
  int (*read)(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes);
  /** Clear the causes latched by the hardware. */
  int (*clear)(const struct pbl_reset_cause *rc);
};

/** @brief Reset cause. */
struct pbl_reset_cause {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_reset_cause_ops *ops;
  /** Causes read when the device came up. */
  pbl_reset_cause_t *causes;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_reset_cause_class;
int pbl_reset_cause_dev_init(const struct pbl_device *dev);
/** @endcond */

/** @brief The board's reset cause. */
extern const struct pbl_reset_cause *const RESET_CAUSE;

/**
 * @brief Define the class state of a reset cause.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_RESET_CAUSE_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);           \
  static pbl_reset_cause_t sym##_reset_causes

/**
 * @brief Initialize a struct pbl_reset_cause.
 *
 * @param sym Symbol of the instance, as passed to PBL_RESET_CAUSE_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_RESET_CAUSE_INIT(sym, _name, _parent, _ops)                         \
  {                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_reset_cause_dev_init, _parent, \
                                 &pbl_reset_cause_class),                       \
    .ops = (_ops),                                                              \
    .causes = &sym##_reset_causes,                                              \
  }

/**
 * @brief Get the causes of the last reset.
 *
 * @param rc Reset cause.
 * @param[out] causes PBL_RESET_CAUSE_* flags, read when the device came up; those the hardware
 *             cannot report are clear.
 * @return 0, -ENODEV if the device is not ready.
 */
int pbl_reset_cause_get(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes);

/**
 * @brief Clear the causes latched by the hardware, so the next reset reports its own.
 *
 * pbl_reset_cause_get() keeps reporting the causes read when the device came up.
 *
 * @param rc Reset cause.
 * @return 0, -ENODEV if the device is not ready, or a negative errno.
 */
int pbl_reset_cause_clear(const struct pbl_reset_cause *rc);

/** @} */
