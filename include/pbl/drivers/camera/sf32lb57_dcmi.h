/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/camera/driver.h>
#include <pbl/drivers/camera/sensor.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_camera_sf32lb57_dcmi SiFli SF32LB57 DCMI
 * @ingroup drivers_camera
 * @brief @ref drivers_camera driver for the digital camera interface of the SiFli SF32LB57.
 *
 * The interface samples an 8-bit parallel video bus with its line and frame synchronization
 * signals, and packs the bytes of a frame, in the order they arrive, into the words a DMA channel
 * moves to the buffer: a channel with a FIFO, as it moves them @ref CAMERA_SF32LB57_DCMI_BURST at
 * a time. The modes are those of the image sensor on the bus.
 *
 * @code{.c}
 * PBL_CAMERA_SF32LB57_DCMI_DEFINE(s_dcmi, "dcmi", 0x50040000, 97,
 *                                 PBL_CLK(&s_hpsys_rcc, SF32LB57_HPSYS_RCC_CLK_DCMI),
 *                                 PBL_RESET(&s_hpsys_rcc_reset, SF32LB57_HPSYS_RCC_RST_DCMI),
 *                                 s_dcmi_pins, &s_dcmi_dma, &s_sensor, 0, 0, 1);
 * @endcode
 * @{
 */

/** @brief Words the interface asks the DMA channel to move at a time. */
#define CAMERA_SF32LB57_DCMI_BURST 16U

/** @cond INTERNAL_HIDDEN */
struct pbl_camera_sf32lb57_dcmi;

struct pbl_camera_sf32lb57_dcmi_state {
  struct pbl_mutex lock;
  struct pbl_work recover;
  const struct pbl_camera_sf32lb57_dcmi *dcmi;
  struct pbl_camera_mode mode;
  size_t frame_size;
  size_t armed;
  struct pbl_camera_buffer *cur;
  bool started;
  bool starved;
  bool clocked;
  bool jpeg;
  bool overflow;
};
/** @endcond */

/** @brief SiFli SF32LB57 digital camera interface. */
struct pbl_camera_sf32lb57_dcmi {
  /** Camera. */
  struct pbl_camera cam;
  /** Driver runtime state. */
  struct pbl_camera_sf32lb57_dcmi_state *state;
  /** Image sensor on the bus. */
  const struct pbl_camera_sensor *sensor;
  /** Pixel clock, synchronization and data pins. */
  struct pbl_pinctrl pinctrl;
  /** Interface clock. */
  struct pbl_clk clk;
  /** Interface reset. */
  struct pbl_reset rst;
  /** DMA channel, one with a FIFO. */
  const struct pbl_dma_chan *dma;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** HSYNC is high between lines. */
  bool hsync_active_high;
  /** VSYNC is high between frames. */
  bool vsync_active_high;
  /** The bus is sampled on the rising edge of the pixel clock. */
  bool pclk_sample_rising;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_camera_ops pbl_camera_sf32lb57_dcmi_ops;
void pbl_camera_sf32lb57_dcmi_irq_handler(const struct pbl_camera_sf32lb57_dcmi *dcmi);
void pbl_camera_sf32lb57_dcmi_recover(struct pbl_work *work);
/** @endcond */

/**
 * @brief Define a SiFli SF32LB57 digital camera interface.
 *
 * @param sym Symbol of the camera.
 * @param _name Name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _clk Interface clock, from PBL_CLK().
 * @param _rst Interface reset, from PBL_RESET().
 * @param _pinctrl Pin states.
 * @param _dma DMA channel, one with a FIFO.
 * @param _sensor Image sensor on the bus.
 * @param _hsync_active Level of HSYNC between lines: 0 or 1.
 * @param _vsync_active Level of VSYNC between frames: 0 or 1.
 * @param _pclk_sample Edge of the pixel clock the bus is sampled on: 0 falling, 1 rising.
 */
#define PBL_CAMERA_SF32LB57_DCMI_DEFINE(sym, _name, _base, _irq, _clk, _rst, _pinctrl, _dma, \
                                        _sensor, _hsync_active, _vsync_active, _pclk_sample) \
  PBL_CAMERA_STATE_DEFINE(sym);                                                              \
  static struct pbl_camera_sf32lb57_dcmi_state sym##_dcmi_state = {                          \
    .lock = PBL_MUTEX_INITIALIZER,                                                           \
    .recover = PBL_WORK_INITIALIZER(pbl_camera_sf32lb57_dcmi_recover),                       \
  };                                                                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_camera_sf32lb57_dcmi, struct pbl_camera, cam) = {      \
    .cam = PBL_CAMERA_INIT(sym, _name, nullptr, &pbl_camera_sf32lb57_dcmi_ops),              \
    .state = &sym##_dcmi_state,                                                              \
    .sensor = (_sensor),                                                                     \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                            \
    .clk = _clk,                                                                             \
    .rst = _rst,                                                                             \
    .dma = (_dma),                                                                           \
    .base = (_base),                                                                         \
    .irq = (_irq),                                                                           \
    .hsync_active_high = (_hsync_active) != 0,                                               \
    .vsync_active_high = (_vsync_active) != 0,                                               \
    .pclk_sample_rising = (_pclk_sample) != 0,                                               \
  };                                                                                         \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_CAMERA_SF32LB57_DCMI_IRQ_PRIO,                            \
                      pbl_camera_sf32lb57_dcmi_irq_handler, &sym##_inst, 0)

/** @} */
