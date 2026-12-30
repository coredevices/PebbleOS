/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/display/panel/st7789.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_panel_st7789, CONFIG_DRIVER_PANEL_LOG_LEVEL);

#define ST7789_POWER_ON_MS   10U
#define ST7789_RESET_MS      1U
#define ST7789_RESET_WAIT_MS 120U
#define ST7789_SLEEP_OUT_MS  120U
#define ST7789_SLEEP_IN_MS   120U

#define ST7789_CMD_INVON     0x21U
#define ST7789_CMD_PORCTRL   0xB2U
#define ST7789_CMD_GCTRL     0xB7U
#define ST7789_CMD_VCOMS     0xBBU
#define ST7789_CMD_LCMCTRL   0xC0U
#define ST7789_CMD_VDVVRHEN  0xC2U
#define ST7789_CMD_VDVS      0xC4U
#define ST7789_CMD_FRCTRL2   0xC6U
#define ST7789_CMD_PWCTRL1   0xD0U
#define ST7789_CMD_PVGAMCTRL 0xE0U
#define ST7789_CMD_NVGAMCTRL 0xE1U

#define ST7789_PIXEL_RGB565 0x55U
#define ST7789_TEAR_VBLANK  0x00U

#define ST7789_ADDRESS_MODE_MY PBL_BIT(7)
#define ST7789_ADDRESS_MODE_MX PBL_BIT(6)

struct prv_cmd {
  uint8_t cmd;
  uint8_t len;
  uint8_t params[14];
};

static const struct prv_cmd s_init_seq[] = {
  {PBL_MIPI_DCS_SET_PIXEL_FORMAT, 1U, {ST7789_PIXEL_RGB565}},
  {ST7789_CMD_INVON, 0U, {0U}},
  {ST7789_CMD_PORCTRL, 5U, {0x0CU, 0x0CU, 0x00U, 0x33U, 0x33U}},
  {ST7789_CMD_GCTRL, 1U, {0x35U}},
  {ST7789_CMD_VCOMS, 1U, {0x1FU}},
  {ST7789_CMD_LCMCTRL, 1U, {0x2CU}},
  {ST7789_CMD_VDVVRHEN, 2U, {0x01U, 0xC3U}},
  {ST7789_CMD_VDVS, 1U, {0x20U}},
  {ST7789_CMD_FRCTRL2, 1U, {0x0FU}},
  {ST7789_CMD_PWCTRL1, 2U, {0xA4U, 0xA1U}},
  {ST7789_CMD_PVGAMCTRL,
   14U,
   {0xD0U, 0x08U, 0x11U, 0x08U, 0x0CU, 0x15U, 0x39U, 0x33U, 0x50U, 0x36U, 0x13U, 0x14U, 0x29U,
    0x2DU}},
  {ST7789_CMD_NVGAMCTRL,
   14U,
   {0xD0U, 0x08U, 0x10U, 0x08U, 0x06U, 0x06U, 0x39U, 0x44U, 0x51U, 0x0BU, 0x16U, 0x14U, 0x2FU,
    0x31U}},
  {PBL_MIPI_DCS_SET_TEAR_ON, 1U, {ST7789_TEAR_VBLANK}},
};

static const struct pbl_panel_st7789 *prv_st7789(const struct pbl_panel *panel) {
  return PBL_CONTAINER_OF(panel, const struct pbl_panel_st7789, panel);
}

static int prv_write(const struct pbl_panel_st7789 *st7789, uint8_t cmd, const uint8_t *data,
                     size_t len) {
  return pbl_mipi_dbi_command_write(st7789->dbi, cmd, data, len);
}

static int prv_set_address_mode(const struct pbl_panel_st7789 *st7789) {
  return prv_write(st7789, PBL_MIPI_DCS_SET_ADDRESS_MODE, &st7789->state->address_mode, 1U);
}

int pbl_panel_st7789_init(const struct pbl_device *dev) {
  const struct pbl_panel_st7789 *st7789 =
      PBL_CONTAINER_OF(dev, const struct pbl_panel_st7789, panel.dev);

  return pbl_gpio_configure(&st7789->reset, PBL_GPIO_OUTPUT_ACTIVE);
}

static int prv_prepare(const struct pbl_panel *panel) {
  const struct pbl_panel_st7789 *st7789 = prv_st7789(panel);
  uint8_t id[3];
  int ret;

  ret = pbl_regulator_enable(st7789->supply);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(ST7789_POWER_ON_MS);

  ret = pbl_gpio_set(&st7789->reset, true);
  if (ret != 0) {
    goto err;
  }

  pbl_sleep_ms(ST7789_RESET_MS);

  ret = pbl_gpio_set(&st7789->reset, false);
  if (ret != 0) {
    goto err;
  }

  pbl_sleep_ms(ST7789_RESET_WAIT_MS);

  ret = pbl_mipi_dbi_command_read(st7789->dbi, PBL_MIPI_DCS_GET_DISPLAY_ID, id, sizeof(id));
  if (ret != 0) {
    goto err;
  }

  PBL_LOG_DBG("ID %02x %02x %02x", id[0], id[1], id[2]);

  ret = prv_write(st7789, PBL_MIPI_DCS_EXIT_SLEEP_MODE, nullptr, 0U);
  if (ret != 0) {
    goto err;
  }

  pbl_sleep_ms(ST7789_SLEEP_OUT_MS);

  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_init_seq); i++) {
    ret = prv_write(st7789, s_init_seq[i].cmd, s_init_seq[i].params, s_init_seq[i].len);
    if (ret != 0) {
      goto err;
    }
  }

  ret = prv_set_address_mode(st7789);
  if (ret != 0) {
    goto err;
  }

  st7789->state->awake = true;

  return 0;

err:
  (void)pbl_gpio_set(&st7789->reset, true);
  (void)pbl_regulator_disable(st7789->supply);

  return ret;
}

static int prv_enable(const struct pbl_panel *panel) {
  return prv_write(prv_st7789(panel), PBL_MIPI_DCS_SET_DISPLAY_ON, nullptr, 0U);
}

static int prv_disable(const struct pbl_panel *panel) {
  return prv_write(prv_st7789(panel), PBL_MIPI_DCS_SET_DISPLAY_OFF, nullptr, 0U);
}

static int prv_unprepare(const struct pbl_panel *panel) {
  const struct pbl_panel_st7789 *st7789 = prv_st7789(panel);
  int ret;
  int err;

  if (!st7789->state->awake) {
    return 0;
  }

  st7789->state->awake = false;

  // Powered down whatever fails
  ret = prv_write(st7789, PBL_MIPI_DCS_ENTER_SLEEP_MODE, nullptr, 0U);
  if (ret == 0) {
    pbl_sleep_ms(ST7789_SLEEP_IN_MS);
  }

  err = pbl_gpio_set(&st7789->reset, true);
  if (ret == 0) {
    ret = err;
  }

  err = pbl_regulator_disable(st7789->supply);
  if (ret == 0) {
    ret = err;
  }

  return ret;
}

static int prv_set_rotation(const struct pbl_panel *panel, uint32_t rotation) {
  const struct pbl_panel_st7789 *st7789 = prv_st7789(panel);
  struct pbl_panel_st7789_state *state = st7789->state;
  uint8_t mode = 0U;

  switch (rotation & ~(uint32_t)(PBL_PANEL_REFLECT_X | PBL_PANEL_REFLECT_Y)) {
    case PBL_PANEL_ROTATE_0:
      break;
    case PBL_PANEL_ROTATE_180:
      mode = ST7789_ADDRESS_MODE_MX | ST7789_ADDRESS_MODE_MY;
      break;
    default:
      return -ENOTSUP;
  }

  if ((rotation & PBL_PANEL_REFLECT_X) != 0U) {
    mode ^= ST7789_ADDRESS_MODE_MX;
  }
  if ((rotation & PBL_PANEL_REFLECT_Y) != 0U) {
    mode ^= ST7789_ADDRESS_MODE_MY;
  }

  state->address_mode = mode;

  // A panel that is down takes it as it comes up
  return state->awake ? prv_set_address_mode(st7789) : 0;
}

// Read from its other end, the frame memory starts with what follows the visible part
static int prv_set_window(const struct pbl_panel *panel, uint16_t x0, uint16_t y0, uint16_t x1,
                          uint16_t y1) {
  const struct pbl_panel_st7789 *st7789 = prv_st7789(panel);
  const struct pbl_panel_timing *timing = panel->props.timing;
  const uint8_t mode = st7789->state->address_mode;
  const uint16_t x =
      (mode & ST7789_ADDRESS_MODE_MX) != 0U ? timing->hfront_porch : timing->hback_porch;
  const uint16_t y =
      (mode & ST7789_ADDRESS_MODE_MY) != 0U ? timing->vfront_porch : timing->vback_porch;
  const uint8_t cols[] = {(x + x0) >> 8, (x + x0) & 0xFFU, (x + x1) >> 8, (x + x1) & 0xFFU};
  const uint8_t rows[] = {(y + y0) >> 8, (y + y0) & 0xFFU, (y + y1) >> 8, (y + y1) & 0xFFU};
  int ret;

  ret = prv_write(st7789, PBL_MIPI_DCS_SET_COLUMN_ADDRESS, cols, sizeof(cols));
  if (ret != 0) {
    return ret;
  }

  return prv_write(st7789, PBL_MIPI_DCS_SET_PAGE_ADDRESS, rows, sizeof(rows));
}

const struct pbl_panel_ops pbl_panel_st7789_ops = {
  .prepare = prv_prepare,
  .enable = prv_enable,
  .disable = prv_disable,
  .unprepare = prv_unprepare,
  .set_rotation = prv_set_rotation,
  .set_window = prv_set_window,
};

#include PBL_DT_INSTANCES(sitronix_st7789h2_panel)
