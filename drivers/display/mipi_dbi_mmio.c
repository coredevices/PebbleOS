/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/display/mipi_dbi_mmio.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

static const struct pbl_display_mipi_dbi_mmio *prv_mmio(const struct pbl_display *disp) {
  return PBL_CONTAINER_OF(disp, const struct pbl_display_mipi_dbi_mmio, disp);
}

static int prv_window(const struct pbl_display_mipi_dbi_mmio *mmio, uint16_t y0, uint16_t y1) {
  int ret;

  ret = pbl_panel_set_window(mmio->panel, 0U, y0, mmio->disp.props.width - 1U, y1);
  if (ret != 0) {
    return ret;
  }

  pbl_writew(PBL_MIPI_DCS_WRITE_MEMORY_START, mmio->cmd);

  return 0;
}

static int prv_clear(const struct pbl_display *disp) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_mmio(disp);
  int ret;

  ret = prv_window(mmio, 0U, disp->props.height - 1U);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < (uint32_t)disp->props.width * disp->props.height; i++) {
    pbl_writew(0U, mmio->data);
  }

  return 0;
}

static int prv_rotate(const struct pbl_display_mipi_dbi_mmio *mmio, bool rotated) {
  uint16_t deg = rotated ? (mmio->rotation + 180U) % 360U : mmio->rotation;

  return pbl_panel_set_rotation(mmio->panel, PBL_PANEL_ROTATION(deg));
}

// The frame memory of a panel that was down holds anything
static int prv_enable(const struct pbl_display *disp) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_mmio(disp);
  int ret;

  ret = pbl_panel_prepare(mmio->panel);
  if (ret != 0) {
    return ret;
  }

  ret = prv_clear(disp);
  if (ret != 0) {
    (void)pbl_panel_unprepare(mmio->panel);
    return ret;
  }

  ret = pbl_panel_enable(mmio->panel);
  if (ret != 0) {
    (void)pbl_panel_unprepare(mmio->panel);
    return ret;
  }

  return 0;
}

static int prv_disable(const struct pbl_display *disp) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_mmio(disp);
  int ret;

  ret = pbl_panel_disable(mmio->panel);
  if (ret != 0) {
    return ret;
  }

  return pbl_panel_unprepare(mmio->panel);
}

static int prv_init(const struct pbl_display *disp) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_mmio(disp);
  int ret;

  if (pbl_panel_get_props(mmio->panel)->bus_format != PBL_PANEL_BUS_FORMAT_MIPI_DBI_B16_RGB565) {
    return -ENOTSUP;
  }

  ret = prv_rotate(mmio, false);
  if (ret != 0) {
    return ret;
  }

  return prv_enable(disp);
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  return prv_rotate(prv_mmio(disp), rotated);
}

static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_mmio(disp);
  int ret;

  ret = prv_window(mmio, y0, y1);
  if (ret != 0) {
    return ret;
  }

  for (uint16_t y = y0; y <= y1; y++) {
    const uint16_t *row = (const uint16_t *)(const void *)&buf->data[y * buf->pitch];

    for (uint16_t x = 0U; x < disp->props.width; x++) {
      pbl_writew(row[x], mmio->data);
    }
  }

  pbl_display_complete(disp, 0);

  return 0;
}

static const struct pbl_display_mipi_dbi_mmio *prv_dbi_mmio(const struct pbl_mipi_dbi *dbi) {
  return PBL_CONTAINER_OF(dbi, const struct pbl_display_mipi_dbi_mmio_dbi, dbi)->mmio;
}

static int prv_dbi_write(const struct pbl_mipi_dbi *dbi, uint8_t cmd, const uint8_t *data,
                         size_t len) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_dbi_mmio(dbi);

  pbl_writew(cmd, mmio->cmd);
  for (size_t i = 0U; i < len; i++) {
    pbl_writew(data[i], mmio->data);
  }

  return 0;
}

// The first read after a command is a dummy one
static int prv_dbi_read(const struct pbl_mipi_dbi *dbi, uint8_t cmd, uint8_t *data, size_t len) {
  const struct pbl_display_mipi_dbi_mmio *mmio = prv_dbi_mmio(dbi);

  pbl_writew(cmd, mmio->cmd);
  (void)pbl_readw(mmio->data);
  for (size_t i = 0U; i < len; i++) {
    data[i] = (uint8_t)pbl_readw(mmio->data);
  }

  return 0;
}

const struct pbl_mipi_dbi_ops pbl_display_mipi_dbi_mmio_dbi_ops = {
  .command_write = prv_dbi_write,
  .command_read = prv_dbi_read,
};

const struct pbl_display_ops pbl_display_mipi_dbi_mmio_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .clear = prv_clear,
};

#include PBL_DT_INSTANCES(sitronix_st7789h2_display)
