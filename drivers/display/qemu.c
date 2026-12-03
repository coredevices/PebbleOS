/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/display/qemu.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#define DISP_CTRL       0x000
#define DISP_WIDTH      0x008
#define DISP_HEIGHT     0x00C
#define DISP_FORMAT     0x010
#define DISP_FLAGS      0x014
#define DISP_INT_STATUS 0x01C
#define DISP_PITCH      0x030
#define DISP_MASK       0x400
#define DISP_MASK_SIZE  512U
#define DISP_PALETTE    0x800

#define CTRL_ENABLE         (1 << 0)
#define CTRL_UPDATE_REQUEST (1 << 1)

#define INT_UPDATE_DONE_PENDING (1 << 0)

#define FLAGS_ROUND (1 << 0)

static const struct pbl_display_qemu *prv_qemu(const struct pbl_display *disp) {
  return PBL_CONTAINER_OF(disp, const struct pbl_display_qemu, disp);
}

static uint32_t prv_pitch(const struct pbl_display *disp) {
  return pbl_display_format_pitch(disp->props.format, disp->props.width);
}

// The peripheral's codes of the formats
static uint32_t prv_format(enum pbl_display_format format) {
  switch (format) {
    case PBL_DISPLAY_FORMAT_MONO:
      return 1U;
    case PBL_DISPLAY_FORMAT_L2:
      return 2U;
    case PBL_DISPLAY_FORMAT_XRGB1111:
      return 3U;
    case PBL_DISPLAY_FORMAT_L4:
      return 4U;
    case PBL_DISPLAY_FORMAT_L8:
      return 9U;
    case PBL_DISPLAY_FORMAT_I8:
      return 10U;
    case PBL_DISPLAY_FORMAT_RGB565:
      return 16U;
    case PBL_DISPLAY_FORMAT_RGB565_BE:
      return 17U;
    case PBL_DISPLAY_FORMAT_RGB888:
      return 24U;
    case PBL_DISPLAY_FORMAT_XRGB8888:
      return 32U;
    default:
      return 8U;
  }
}

static void prv_refresh(const struct pbl_display_qemu *qemu) {
  pbl_writel(pbl_readl(qemu->base + DISP_CTRL) | CTRL_UPDATE_REQUEST, qemu->base + DISP_CTRL);
}

// The peripheral takes the geometry while disabled, and applies it on enable
static int prv_set_geometry(const struct pbl_display_qemu *qemu) {
  const struct pbl_display_props *props = &qemu->disp.props;
  const uint32_t format = prv_format(props->format);
  const uint32_t pitch = prv_pitch(&qemu->disp);
  const uint32_t flags = (props->round_mask != nullptr) ? FLAGS_ROUND : 0U;
  const uint32_t rows = props->height / 2U;

  if (rows > DISP_MASK_SIZE) {
    return -EINVAL;
  }

  pbl_writel(props->width, qemu->base + DISP_WIDTH);
  pbl_writel(props->height, qemu->base + DISP_HEIGHT);
  pbl_writel(format, qemu->base + DISP_FORMAT);
  pbl_writel(pitch, qemu->base + DISP_PITCH);
  pbl_writel(flags, qemu->base + DISP_FLAGS);
  for (uint32_t row = 0U; row < DISP_MASK_SIZE; row += 4U) {
    uint32_t word = 0U;

    for (uint32_t i = 0U; i < 4U; i++) {
      if (props->round_mask != nullptr && row + i < rows) {
        word |= (uint32_t)props->round_mask[row + i] << (8U * i);
      }
    }
    pbl_writel(word, qemu->base + DISP_MASK + row);
  }

  pbl_writel(CTRL_ENABLE, qemu->base + DISP_CTRL);

  // A peripheral that keeps its own geometry would show the framebuffer wrong
  if (pbl_readl(qemu->base + DISP_WIDTH) != props->width ||
      pbl_readl(qemu->base + DISP_HEIGHT) != props->height ||
      pbl_readl(qemu->base + DISP_FORMAT) != format ||
      pbl_readl(qemu->base + DISP_PITCH) != pitch || pbl_readl(qemu->base + DISP_FLAGS) != flags) {
    return -ENODEV;
  }

  return 0;
}

static int prv_init(const struct pbl_display *disp) {
  const struct pbl_display_qemu *qemu = prv_qemu(disp);

  if (qemu->round_mask != nullptr) {
    pbl_display_round_mask_circle(qemu->round_mask, disp->props.width, disp->props.height);
  }

  pbl_writel(INT_UPDATE_DONE_PENDING, qemu->base + DISP_INT_STATUS);
  pbl_writel(0U, qemu->base + DISP_CTRL);

  return prv_set_geometry(qemu);
}

static int prv_enable(const struct pbl_display *disp) {
  const struct pbl_display_qemu *qemu = prv_qemu(disp);

  pbl_writel(pbl_readl(qemu->base + DISP_CTRL) | CTRL_ENABLE, qemu->base + DISP_CTRL);

  return 0;
}

static int prv_disable(const struct pbl_display *disp) {
  const struct pbl_display_qemu *qemu = prv_qemu(disp);

  pbl_writel(pbl_readl(qemu->base + DISP_CTRL) & ~CTRL_ENABLE, qemu->base + DISP_CTRL);

  return 0;
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  return 0;
}

static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  const struct pbl_display_qemu *qemu = prv_qemu(disp);
  const uint32_t pitch = prv_pitch(disp);

  // A frame drawn in the peripheral's own framebuffer only has to be shown
  for (uint16_t y = y0; buf->data != disp->framebuffer && y <= y1; y++) {
    memcpy(&disp->framebuffer[y * pitch], &buf->data[y * buf->pitch], pitch);
  }

  prv_refresh(qemu);
  pbl_display_complete(disp, 0);

  return 0;
}

static int prv_clear(const struct pbl_display *disp) {
  const struct pbl_display_qemu *qemu = prv_qemu(disp);

  memset(disp->framebuffer, 0, prv_pitch(disp) * disp->props.height);
  prv_refresh(qemu);

  return 0;
}

static int prv_set_palette(const struct pbl_display *disp, const uint32_t *colors, size_t count) {
  const struct pbl_display_qemu *qemu = prv_qemu(disp);

  for (size_t i = 0U; i < count; i++) {
    pbl_writel(colors[i], qemu->base + DISP_PALETTE + (i * 4U));
  }

  return 0;
}

const struct pbl_display_ops pbl_display_qemu_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .set_palette = prv_set_palette,
  .update = prv_update,
  .clear = prv_clear,
};

#include PBL_DT_INSTANCES(qemu_pebble_display_display)
