/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/display/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/spi.h>

/**
 * @defgroup drivers_display_snowy Pebble Time display
 * @ingroup drivers_display
 * @brief @ref drivers_display driver for the display of the Pebble Time, an SPI device.
 *
 * A 144x168 color memory LCD behind an iCE40LP FPGA holding its frame. The driver configures the
 * FPGA with its bitstream at init, then sends it whole frames of @ref PBL_DISPLAY_FORMAT_XRGB2222
 * pixels, one panel line, a column of the frame, at a time: it waits between lines while the FPGA
 * asserts its busy output, and completes updates from the SPI controller and the busy interrupt.
 * The FPGA times the panel with a clock from the host.
 *
 * @code{.c}
 * PBL_DISPLAY_SNOWY_DEFINE(s_display, "display", &s_spi6, 0, 24000000, PBL_SPI_MODE_3,
 *                          PBL_GPIO(&s_gpiog, 15, PBL_GPIO_ACTIVE_LOW | PBL_GPIO_OPEN_DRAIN),
 *                          PBL_GPIO(&s_gpiog, 9, 0), PBL_GPIO(&s_gpiog, 10, 0),
 *                          PBL_CLK(&s_rcc.ctrl, 26), s_display_pins, &s_vdd_3v2, &s_vdd_6v6,
 *                          &s_vdd_4v5);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define SNOWY_DISPLAY_WIDTH  144U
#define SNOWY_DISPLAY_HEIGHT 168U

struct pbl_display_snowy_state {
  struct pbl_spi_xfer xfer;
  struct pbl_display_buffer fb;
  struct pbl_irq_spec busy_irq;
  uint8_t line[2][SNOWY_DISPLAY_HEIGHT];
  uint16_t next;
  uint8_t idx;
  bool waiting;
  bool aborted;
  bool rotated;
};
/** @endcond */

/** @brief Pebble Time display. */
struct pbl_display_snowy {
  /** Display. */
  struct pbl_display disp;
  /** Driver runtime state. */
  struct pbl_display_snowy_state *state;
  /** SPI device. */
  struct pbl_spi_dev spi;
  /** CRESET_B input of the FPGA. */
  struct pbl_gpio reset;
  /** CDONE output of the FPGA. */
  struct pbl_gpio cdone;
  /** Busy output of the FPGA. */
  struct pbl_gpio busy;
  /** Clock of the panel timing. */
  struct pbl_clk clk;
  /** Pins of the clock. */
  struct pbl_pinctrl pinctrl;
  /** FPGA and panel logic supply. */
  const struct pbl_regulator *vlcd;
  /** Common electrode supply, or NULL. */
  const struct pbl_regulator *vddc;
  /** Pixel supply. */
  const struct pbl_regulator *vddp;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_display_ops pbl_display_snowy_ops;
/** @endcond */

/**
 * @brief Define a Pebble Time display.
 *
 * @param sym Symbol of the display.
 * @param _name Name.
 * @param _bus SPI bus.
 * @param _cs Chip select number.
 * @param _max_hz Clock frequency, in Hz, up to 25 MHz.
 * @param _mode SPI mode flags, @c PBL_SPI_*.
 * @param _reset CRESET_B input, from PBL_GPIO().
 * @param _cdone CDONE output, from PBL_GPIO().
 * @param _busy Busy output, from PBL_GPIO().
 * @param _clk Panel timing clock, from PBL_CLK().
 * @param _pinctrl Default pin control state, of the clock pins.
 * @param _vlcd FPGA and panel logic supply.
 * @param _vddc Common electrode supply, or NULL.
 * @param _vddp Pixel supply.
 */
#define PBL_DISPLAY_SNOWY_DEFINE(sym, _name, _bus, _cs, _max_hz, _mode, _reset, _cdone, _busy, \
                                 _clk, _pinctrl, _vlcd, _vddc, _vddp)                          \
  PBL_DISPLAY_STATE_DEFINE(sym);                                                               \
  static struct pbl_display_snowy_state sym##_snowy_state;                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_display_snowy, struct pbl_display, disp) = {             \
    .disp = PBL_DISPLAY_INIT(sym, _name, &(_bus)->dev, &pbl_display_snowy_ops,                 \
                             SNOWY_DISPLAY_WIDTH, SNOWY_DISPLAY_HEIGHT,                        \
                             PBL_DISPLAY_FORMAT_XRGB2222, false, .max_update_rows = 0U),       \
    .state = &sym##_snowy_state,                                                               \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, _mode),                                             \
    .reset = _reset,                                                                           \
    .cdone = _cdone,                                                                           \
    .busy = _busy,                                                                             \
    .clk = _clk,                                                                               \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                              \
    .vlcd = (_vlcd),                                                                           \
    .vddc = (_vddc),                                                                           \
    .vddp = (_vddp),                                                                           \
  }

/** @} */
