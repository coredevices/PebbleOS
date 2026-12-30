/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/display/ili9320.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#define REG_DRIVER_CODE    0x00U
#define REG_DRIVER_OUTPUT  0x01U
#define REG_LCD_DRIVING    0x02U
#define REG_ENTRY_MODE     0x03U
#define REG_DISPLAY_CTRL1  0x07U
#define REG_DISPLAY_CTRL2  0x08U
#define REG_POWER_CTRL1    0x10U
#define REG_POWER_CTRL2    0x11U
#define REG_POWER_CTRL3    0x12U
#define REG_POWER_CTRL4    0x13U
#define REG_GRAM_ADDR_H    0x20U
#define REG_GRAM_ADDR_V    0x21U
#define REG_GRAM_DATA      0x22U
#define REG_POWER_CTRL7    0x29U
#define REG_FRAME_RATE     0x2BU
#define REG_WINDOW_H_START 0x50U
#define REG_WINDOW_H_END   0x51U
#define REG_WINDOW_V_START 0x52U
#define REG_WINDOW_V_END   0x53U
#define REG_GATE_SCAN      0x60U
#define REG_BASE_IMAGE     0x61U
#define REG_PANEL_IF_CTRL1 0x90U
#define REG_PANEL_IF_CTRL4 0x95U

#define DRIVER_CODE 0x9320U

#define DRIVER_CODE_OSC PBL_BIT(0)

#define DRIVER_OUTPUT_SS PBL_BIT(8)

// Line inversion
#define LCD_DRIVING_LINE (PBL_BIT(10) | PBL_BIT(9) | PBL_BIT(8))

// Pixels are BGR on the glass, addresses go up in both directions
#define ENTRY_MODE (PBL_BIT(12) | PBL_BIT(5) | PBL_BIT(4))

// The steps to and from a blank panel, each held for a couple of frames
#define DISPLAY_CTRL1_OFF     0x0000U
#define DISPLAY_CTRL1_GATES   0x0101U
#define DISPLAY_CTRL1_BLANK   0x0130U
#define DISPLAY_CTRL1_BLANKED 0x0131U
#define DISPLAY_CTRL1_ON      0x0173U

// Front and back porches of 2 lines
#define DISPLAY_CTRL2 0x0202U

// Source and step-up circuits on, at their medium currents
#define POWER_CTRL1 0x10C0U
// Reference voltage of the step-up circuits
#define POWER_CTRL2 0x0007U
// Power supply on, gray scale reference
#define POWER_CTRL3 0x0110U
// VCOM amplitude
#define POWER_CTRL4 0x0B00U
// VCOMH
#define POWER_CTRL7 0x0000U
#define FRAME_RATE  0x4010U

#define GATE_SCAN_GS PBL_BIT(15)
// 320 lines
#define GATE_SCAN_NL (0x27U << 8)

// Normally white glass
#define BASE_IMAGE_REV PBL_BIT(0)

// 16 clocks per line
#define PANEL_IF_CTRL1 0x0010U
#define PANEL_IF_CTRL4 0x0110U

// A window is at least this many pixels wide, and 2 rows high
#define WINDOW_MIN_WIDTH 5U

#define OSC_START_MS 10U
#define POWER_ON_MS  50U
#define FRAMES_MS    40U

static const struct pbl_display_ili9320 *prv_ili(const struct pbl_display *disp) {
  return PBL_CONTAINER_OF(disp, const struct pbl_display_ili9320, disp);
}

static void prv_write(const struct pbl_display_ili9320 *ili, uint16_t reg, uint16_t val) {
  pbl_writew(reg, ili->index);
  pbl_writew(val, ili->data);
}

static uint16_t prv_read(const struct pbl_display_ili9320 *ili, uint16_t reg) {
  pbl_writew(reg, ili->index);

  return pbl_readw(ili->data);
}

static void prv_window(const struct pbl_display_ili9320 *ili, uint16_t x0, uint16_t y0, uint16_t x1,
                       uint16_t y1) {
  prv_write(ili, REG_WINDOW_H_START, x0);
  prv_write(ili, REG_WINDOW_H_END, x1);
  prv_write(ili, REG_WINDOW_V_START, y0);
  prv_write(ili, REG_WINDOW_V_END, y1);
}

// Pixels written next go from x, y on
static void prv_seek(const struct pbl_display_ili9320 *ili, uint16_t x, uint16_t y) {
  prv_write(ili, REG_GRAM_ADDR_H, x);
  prv_write(ili, REG_GRAM_ADDR_V, y);
  pbl_writew(REG_GRAM_DATA, ili->index);
}

static int prv_clear(const struct pbl_display *disp) {
  const struct pbl_display_ili9320 *ili = prv_ili(disp);

  prv_window(ili, 0U, 0U, disp->props.width - 1U, disp->props.height - 1U);
  prv_seek(ili, 0U, 0U);
  for (uint32_t i = 0U; i < (uint32_t)disp->props.width * disp->props.height; i++) {
    pbl_writew(0U, ili->data);
  }

  return 0;
}

static int prv_enable(const struct pbl_display *disp) {
  const struct pbl_display_ili9320 *ili = prv_ili(disp);

  prv_write(ili, REG_DISPLAY_CTRL1, DISPLAY_CTRL1_GATES);
  pbl_sleep_ms(FRAMES_MS);
  prv_write(ili, REG_DISPLAY_CTRL1, DISPLAY_CTRL1_ON);

  return 0;
}

// The glass is left discharged, white
static int prv_disable(const struct pbl_display *disp) {
  const struct pbl_display_ili9320 *ili = prv_ili(disp);

  prv_write(ili, REG_DISPLAY_CTRL1, DISPLAY_CTRL1_BLANKED);
  pbl_sleep_ms(FRAMES_MS);
  prv_write(ili, REG_DISPLAY_CTRL1, DISPLAY_CTRL1_BLANK);
  pbl_sleep_ms(FRAMES_MS);
  prv_write(ili, REG_DISPLAY_CTRL1, DISPLAY_CTRL1_OFF);

  return 0;
}

// The sources and the gates are scanned the other way
static void prv_scan(const struct pbl_display_ili9320 *ili, bool rotated) {
  prv_write(ili, REG_DRIVER_OUTPUT, rotated ? 0U : DRIVER_OUTPUT_SS);
  prv_write(ili, REG_GATE_SCAN, GATE_SCAN_NL | (rotated ? GATE_SCAN_GS : 0U));
}

// The image in the frame memory would show mirrored
static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  prv_scan(prv_ili(disp), rotated);

  return 0;
}

static int prv_init(const struct pbl_display *disp) {
  const struct pbl_display_ili9320 *ili = prv_ili(disp);

  if (prv_read(ili, REG_DRIVER_CODE) != DRIVER_CODE) {
    return -ENODEV;
  }

  prv_write(ili, REG_DRIVER_CODE, DRIVER_CODE_OSC);
  pbl_sleep_ms(OSC_START_MS);

  prv_write(ili, REG_LCD_DRIVING, LCD_DRIVING_LINE);
  prv_write(ili, REG_ENTRY_MODE, ENTRY_MODE);
  prv_write(ili, REG_DISPLAY_CTRL2, DISPLAY_CTRL2);

  prv_write(ili, REG_POWER_CTRL1, POWER_CTRL1);
  prv_write(ili, REG_POWER_CTRL2, POWER_CTRL2);
  prv_write(ili, REG_POWER_CTRL3, POWER_CTRL3);
  prv_write(ili, REG_POWER_CTRL4, POWER_CTRL4);
  prv_write(ili, REG_POWER_CTRL7, POWER_CTRL7);
  prv_write(ili, REG_FRAME_RATE, FRAME_RATE);
  pbl_sleep_ms(POWER_ON_MS);

  prv_scan(ili, false);
  prv_write(ili, REG_BASE_IMAGE, BASE_IMAGE_REV);
  prv_write(ili, REG_PANEL_IF_CTRL1, PANEL_IF_CTRL1);
  prv_write(ili, REG_PANEL_IF_CTRL4, PANEL_IF_CTRL4);

  // The frame memory holds anything after power on
  (void)prv_clear(disp);

  return prv_enable(disp);
}

static uint16_t prv_rgb565(uint8_t xrgb2222) {
  uint16_t r = (xrgb2222 >> 4) & 0x3U;
  uint16_t g = (xrgb2222 >> 2) & 0x3U;
  uint16_t b = xrgb2222 & 0x3U;

  r = (uint16_t)((r << 3) | (r << 1) | (r >> 1));
  g = (uint16_t)((g << 4) | (g << 2) | g);
  b = (uint16_t)((b << 3) | (b << 1) | (b >> 1));

  return (uint16_t)((r << 11) | (g << 5) | b);
}

// An area, from its first pixel at data
static void prv_send(const struct pbl_display *disp, const uint8_t *data, uint32_t pitch,
                     uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  const struct pbl_display_ili9320 *ili = prv_ili(disp);
  uint16_t width = x1 - x0 + 1U;
  // An area too small for a window has the address of each of its rows set
  bool windowed = width >= WINDOW_MIN_WIDTH && y1 > y0;

  if (windowed) {
    prv_window(ili, x0, y0, x1, y1);
    prv_seek(ili, x0, y0);
  } else {
    prv_window(ili, 0U, 0U, disp->props.width - 1U, disp->props.height - 1U);
  }

  for (uint16_t y = y0; y <= y1; y++) {
    const uint8_t *row = &data[(uint32_t)(y - y0) * pitch];

    if (!windowed) {
      prv_seek(ili, x0, y);
    }

    for (uint16_t x = 0U; x < width; x++) {
      if (disp->props.format == PBL_DISPLAY_FORMAT_XRGB2222) {
        pbl_writew(prv_rgb565(row[x]), ili->data);
      } else {
        pbl_writew((uint16_t)(row[2U * x] | ((uint16_t)row[2U * x + 1U] << 8)), ili->data);
      }
    }
  }
}

static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  prv_send(disp, &buf->data[y0 * buf->pitch], buf->pitch, 0U, y0, disp->props.width - 1U, y1);

  pbl_display_complete(disp, 0);

  return 0;
}

static int prv_write_area(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                          uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  prv_send(disp, buf->data, buf->pitch, x0, y0, x1, y1);

  return 0;
}

const struct pbl_display_ops pbl_display_ili9320_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .write = prv_write_area,
  .clear = prv_clear,
};

#include PBL_DT_INSTANCES(ilitek_ili9320)
