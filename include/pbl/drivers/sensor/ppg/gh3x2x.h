/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>

/**
 * @defgroup drivers_sensor_ppg_gh3x2x GH3X2X
 * @ingroup drivers_sensor
 * @brief Goodix GH3X2X optical front end.
 *
 * The driver sets the optical stack up with its own register table (slot timing, LED selection,
 * initial currents and gains): green and infrared LEDs on LED driver 0, red on LED driver 1, two
 * photodiodes. Each slot of the table is a channel per photodiode: green, red and infrared
 * intensity, the infrared light measured for wear detection as proximity, and the ambient light.
 * pbl_gh3x2x_load_setup() loads another table, as for factory tests.
 *
 * @code{.c}
 * PBL_GH3X2X_DEFINE(s_gh3x2x, &s_i2c4, 0x14,
 *                   .irq = PBL_IRQ_SPEC(SF32LB_GPIO1_INTC, 44, PBL_IRQ_TYPE_EDGE_FALLING),
 *                   .irq_input = PBL_GPIO(SF32LB_GPIO1, 44, 0),
 *                   .reset = PBL_GPIO(&s_npm1300_gpio, 3, PBL_GPIO_ACTIVE_LOW));
 * @endcode
 * @{
 */

/** @brief Most slots of a setup. */
#define PBL_GH3X2X_MAX_SLOTS 8U
/** @brief Photodiodes. */
#define PBL_GH3X2X_NUM_RX 2U
/** @brief Slot lighting no LED. */
#define PBL_GH3X2X_NO_LED UINT8_MAX

/** @brief Register write. */
struct pbl_gh3x2x_reg {
  /** Address. */
  uint16_t addr;
  /** Value. */
  uint16_t val;
};

/** @brief What a slot measures, a channel per photodiode it samples. */
struct pbl_gh3x2x_slot {
  /** Channel type, an enum pbl_sensor_type. */
  uint8_t type;
  /** Channel modifier, an enum pbl_sensor_mod. */
  uint8_t mod;
  /** Index of the channel of the first photodiode; the next one has the next index. */
  uint8_t idx;
  /** LED driver fired, or #PBL_GH3X2X_NO_LED. */
  uint8_t led;
  /** Photodiodes that can be sampled, as a bitmask. */
  uint8_t rx_mask;
};

/** @brief Setup of the optical stack. The table must keep the slot sequence in slot order. */
struct pbl_gh3x2x_setup {
  /** Register table, written after a reset. */
  const struct pbl_gh3x2x_reg *regs;
  /** Number of registers in the table. */
  uint16_t num_regs;
  /** Slots set up by the table. */
  const struct pbl_gh3x2x_slot *slots;
  /** Number of slots, at most #PBL_GH3X2X_MAX_SLOTS. */
  uint8_t num_slots;
};

/** @cond INTERNAL_HIDDEN */
#define PBL_GH3X2X_MAX_CHANS (PBL_GH3X2X_MAX_SLOTS * PBL_GH3X2X_NUM_RX)
#define PBL_GH3X2X_NUM_BUFS  2U
#define PBL_GH3X2X_BUF_SIZE  1024U

struct pbl_gh3x2x_state {
  const struct pbl_gh3x2x_setup *setup;
  uint16_t slot_timers[PBL_GH3X2X_MAX_SLOTS];
  uint32_t base_rate_hz;
  uint32_t led_fs_ua[2];
  uint8_t gain_code[PBL_GH3X2X_MAX_SLOTS][PBL_GH3X2X_NUM_RX];
  uint8_t drv_code[PBL_GH3X2X_MAX_SLOTS];
  uint8_t num_chans;
  uint16_t enabled;
  uint16_t sr_mult;
  int32_t latency_us;
  uint16_t batch;
  bool sampling;
  bool fifo_off;
  uint8_t period;
  uint8_t pos[PBL_GH3X2X_MAX_SLOTS][PBL_GH3X2X_NUM_RX];
  int32_t last[PBL_GH3X2X_MAX_CHANS];
  bool last_valid;
  struct pbl_sensor_chan read_chans[PBL_GH3X2X_MAX_CHANS];
};
/** @endcond */

/** @brief GH3X2X. */
struct pbl_gh3x2x {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** Driver state. */
  struct pbl_gh3x2x_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Interrupt line. */
  struct pbl_irq_spec irq;
  /** Interrupt line, as an input. */
  struct pbl_gpio irq_input;
  /** Reset line, optional. */
  struct pbl_gpio reset;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_gh3x2x_ops;
extern const struct pbl_sensor_chan pbl_gh3x2x_chans[10];
/** @endcond */

/**
 * @brief Define a GH3X2X.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param ... Designated initializers of the remaining fields: @c irq, @c irq_input and @c reset.
 */
#define PBL_GH3X2X_DEFINE(sym, _bus, _addr, ...)                                                  \
  PBL_SENSOR_STREAM_STATE_DEFINE(sym, PBL_GH3X2X_NUM_BUFS, PBL_GH3X2X_BUF_SIZE);                  \
  static struct pbl_gh3x2x_state sym##_gh3x2x_state;                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gh3x2x, struct pbl_sensor, sensor) = {                      \
    .sensor = PBL_SENSOR_INIT(sym, "gh3x2x", &(_bus)->dev, &pbl_gh3x2x_ops, pbl_gh3x2x_chans, 0U, \
                              PBL_SENSOR_MOUNT_IDENTITY),                                         \
    .state = &sym##_gh3x2x_state,                                                                 \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                              \
    __VA_ARGS__,                                                                                  \
  }

/**
 * @brief Reset the part and load another setup.
 *
 * The sensor has to be stopped: no sampling frequency or report latency. Attributes set on the
 * channels are lost, and batches carry the channels of the new setup, which the channel table of
 * the sensor does not list.
 *
 * @param sensor GH3X2X sensor.
 * @param setup Setup, or nullptr for the driver's.
 *
 * @retval 0 On success.
 * @retval -EBUSY The sensor is sampling.
 * @retval -EINVAL The setup has too many slots.
 * @retval -errno Other negative errno on failure.
 */
int pbl_gh3x2x_load_setup(const struct pbl_sensor *sensor, const struct pbl_gh3x2x_setup *setup);

/** @} */
