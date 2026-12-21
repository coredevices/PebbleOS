/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/display/panel.h>
#include <pbl/drivers/display/sf32lb_lcdc.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_lcdc.h>

PBL_LOG_MODULE_DECLARE(driver_display, CONFIG_DRIVER_DISPLAY_LOG_LEVEL);

#define LCDC_BUSY_TIMEOUT_US 100000U

// XRST to the first VST, and the start of the transfer once enabled
#define LCDC_XRST_DELAY_US  35U
#define LCDC_START_DELAY_US 1U

static const struct pbl_display_sf32lb_lcdc *prv_lcdc(const struct pbl_display *disp) {
  return PBL_CONTAINER_OF(disp, const struct pbl_display_sf32lb_lcdc, disp);
}

static uint32_t prv_read(const struct pbl_display_sf32lb_lcdc *lcdc, uint32_t offset) {
  return pbl_readl(lcdc->base + offset);
}

static void prv_write(const struct pbl_display_sf32lb_lcdc *lcdc, uint32_t offset, uint32_t value) {
  pbl_writel(value, lcdc->base + offset);
}

static void prv_modify(const struct pbl_display_sf32lb_lcdc *lcdc, uint32_t offset, uint32_t clear,
                       uint32_t set) {
  pbl_modifyl(clear, set, lcdc->base + offset);
}

static int prv_wait_idle(const struct pbl_display_sf32lb_lcdc *lcdc) {
  return PBL_POLL_BUSY_US(
      (prv_read(lcdc, SF32LB52_LCDC_STATUS_OFFSET) & LCDC_STATUS_LCD_BUSY) == 0U &&
          (prv_read(lcdc, SF32LB52_LCDC_LCD_SINGLE_OFFSET) & LCDC_LCD_SINGLE_LCD_BUSY) == 0U,
      1U, LCDC_BUSY_TIMEOUT_US);
}

static int prv_hw_init(const struct pbl_display_sf32lb_lcdc *lcdc) {
  const struct pbl_panel_timing *timing = pbl_panel_get_props(lcdc->panel)->timing;
  uint32_t max_col = (timing->hback_porch + timing->hactive + timing->hfront_porch) / 2U;
  uint32_t max_line = (timing->vback_porch + timing->vactive + timing->vfront_porch) * 2U;
  uint64_t rate_mhz;
  uint32_t hck;
  uint32_t vck;
  int ret;

  ret = pbl_clk_get_rate(&lcdc->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  hck = PBL_DIV_ROUND_UP((uint32_t)(rate_mhz / 1000U), timing->clock_hz) / 2U;
  vck = hck * max_col;

  if (hck == 0U || vck > PBL_FIELD_GET(LCDC_JDI_PAR_CONF5_VCK_WIDTH_MASK, UINT32_MAX)) {
    return -EINVAL;
  }

  ret = pbl_clk_enable(&lcdc->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_reset(&lcdc->rst);
  if (ret != 0) {
    return ret;
  }

  lcdc->state->max_line = max_line;

  prv_modify(lcdc, SF32LB52_LCDC_SETTING_OFFSET, 0U, LCDC_SETTING_AUTO_GATE_EN);

  prv_modify(lcdc, SF32LB52_LCDC_LCD_CONF_OFFSET,
             LCDC_LCD_CONF_TARGET_LCD_MASK | LCDC_LCD_CONF_LCD_INTF_SEL_MASK |
                 LCDC_LCD_CONF_LCD_FORMAT_MASK | LCDC_LCD_CONF_AHB_FORMAT_MASK |
                 LCDC_LCD_CONF_SPI_LCD_FORMAT_MASK | LCDC_LCD_CONF_DPI_LCD_FORMAT_MASK |
                 LCDC_LCD_CONF_JDI_SER_FORMAT_MASK,
             PBL_FIELD_PREP(LCDC_LCD_CONF_LCD_INTF_SEL_MASK, LCDC_LCD_CONF_LCD_INTF_SEL_JDI_PAR) |
                 PBL_FIELD_PREP(LCDC_LCD_CONF_LCD_FORMAT_MASK, LCDC_LCD_CONF_LCD_FORMAT_RGB332) |
                 PBL_FIELD_PREP(LCDC_LCD_CONF_AHB_FORMAT_MASK, LCDC_LCD_CONF_AHB_FORMAT_RGB332));

  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF1_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF1_MAX_COL_MASK, max_col - 1U) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF1_MAX_LINE_MASK, max_line - 1U));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF4_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF4_HST_WIDTH_MASK, hck) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF4_HCK_WIDTH_MASK, hck));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF5_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF5_VST_WIDTH_MASK, vck) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF5_VCK_WIDTH_MASK, vck));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF6_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF6_HST_DLY_MASK, hck) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF6_VCK_DLY_MASK, vck / 2U));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF7_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF7_HCK_DLY_MASK, hck / 2U) | LCDC_JDI_PAR_CONF7_DP_MODE);
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF8_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF8_ENB_ST_COL_MASK, timing->enable_start) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF8_ENB_END_COL_MASK, timing->enable_end));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET, 0U);

  prv_modify(lcdc, SF32LB52_LCDC_TE_CONF_OFFSET, LCDC_TE_CONF_ENABLE, 0U);
  prv_modify(lcdc, SF32LB52_LCDC_LCD_IF_CONF_OFFSET, 0U, LCDC_LCD_IF_CONF_LCD_RSTB);

  return 0;
}

static int prv_panel_on(const struct pbl_display_sf32lb_lcdc *lcdc) {
  int ret;

  ret = pbl_panel_prepare(lcdc->panel);
  if (ret != 0) {
    return ret;
  }

  return pbl_panel_enable(lcdc->panel);
}

static int prv_panel_off(const struct pbl_display_sf32lb_lcdc *lcdc) {
  int ret;

  (void)prv_wait_idle(lcdc);

  ret = pbl_panel_disable(lcdc->panel);
  if (ret != 0) {
    return ret;
  }

  return pbl_panel_unprepare(lcdc->panel);
}

// 222: XX RR GG BB, 332: RR 0G GG BB
static PBL_ALWAYS_INLINE uint32_t prv_to_332(uint32_t p) {
  return ((p & 0x30303030) << 2) | ((p & 0x0C0C0C0C) << 1) | (p & 0x03030303);
}

static PBL_ALWAYS_INLINE uint32_t prv_to_222(uint32_t p) {
  return ((p >> 2) & 0x30303030) | ((p >> 1) & 0x0C0C0C0C) | (p & 0x03030303);
}

static PBL_ALWAYS_INLINE void prv_row_convert(uint32_t *row, uint32_t words,
                                              uint32_t (*conv)(uint32_t)) {
  for (uint32_t i = 0; i < words; i++) {
    row[i] = conv(row[i]);
  }
}

// HMirror is done in software, VMirror by the LCDC
static PBL_ALWAYS_INLINE void prv_row_convert_mirror(uint32_t *row, uint32_t words,
                                                     uint32_t (*conv)(uint32_t)) {
  uint32_t i = 0;
  uint32_t j = words - 1;
  for (; i < j; i++, j--) {
    uint32_t a = row[i];
    uint32_t b = row[j];
    row[i] = PBL_BSWAP32(conv(b));
    row[j] = PBL_BSWAP32(conv(a));
  }
  if (i == j) {
    row[i] = PBL_BSWAP32(conv(row[i]));
  }
}

static void prv_rows_convert(const struct pbl_display_sf32lb_lcdc *lcdc,
                             uint32_t (*conv)(uint32_t)) {
  struct pbl_display_sf32lb_lcdc_state *state = lcdc->state;
  uint32_t words = lcdc->disp.props.width / 4U;

  for (uint16_t y = state->y0; y <= state->y1; y++) {
    uint32_t *row = (uint32_t *)&state->fb[y * state->pitch];

    if (state->rotated) {
      prv_row_convert_mirror(row, words, conv);
    } else {
      prv_row_convert(row, words, conv);
    }
  }
}

static uint32_t prv_bus_addr(const struct pbl_display_sf32lb_lcdc *lcdc, const uint8_t *p) {
  return (uint32_t)pbl_dma_window_addr(&lcdc->window, (uintptr_t)p);
}

static int prv_update_start(const struct pbl_display_sf32lb_lcdc *lcdc) {
  struct pbl_display_sf32lb_lcdc_state *state = lcdc->state;
  const struct pbl_panel_timing *timing = pbl_panel_get_props(lcdc->panel)->timing;
  uint16_t width = lcdc->disp.props.width;
  uint16_t height = lcdc->disp.props.height;
  uint8_t *first = &state->fb[state->y0 * state->pitch];
  uint32_t src = prv_bus_addr(lcdc, first);
  uint32_t layer;
  int ret;

  pbl_dcache_flush_range(first, (size_t)(state->y1 - state->y0 + 1) * state->pitch);

  uint16_t roi_y0 = state->y0;
  uint16_t roi_y1 = state->y1;
  if (state->rotated) {
    roi_y0 = height - 1 - state->y1;
    roi_y1 = height - 1 - state->y0;
  }

  ret = prv_wait_idle(lcdc);
  if (ret != 0) {
    return -EBUSY;
  }

  // Each line takes two scans on the JDI parallel interface
  uint32_t y1_doubled = roi_y0 + (roi_y1 - roi_y0 + 1U) * 2U - 1U;

  prv_write(lcdc, SF32LB52_LCDC_CANVAS_BG_OFFSET, 0U);
  prv_write(lcdc, SF32LB52_LCDC_CANVAS_TL_POS_OFFSET,
            PBL_FIELD_PREP(LCDC_CANVAS_TL_POS_X0_MASK, 0U) |
                PBL_FIELD_PREP(LCDC_CANVAS_TL_POS_Y0_MASK, roi_y0));
  prv_write(lcdc, SF32LB52_LCDC_CANVAS_BR_POS_OFFSET,
            PBL_FIELD_PREP(LCDC_CANVAS_BR_POS_X1_MASK, width - 1U) |
                PBL_FIELD_PREP(LCDC_CANVAS_BR_POS_Y1_MASK, y1_doubled));

  layer = PBL_FIELD_PREP(LCDC_LAYER0_CONFIG_FORMAT_MASK, LCDC_LAYER0_CONFIG_FORMAT_RGB332) |
          PBL_FIELD_PREP(LCDC_LAYER0_CONFIG_ALPHA_MASK, 255U) | LCDC_LAYER0_CONFIG_ACTIVE |
          LCDC_LAYER0_CONFIG_PREFETCH_EN | LCDC_LAYER0_CONFIG_LINE_FETCH_MODE |
          PBL_FIELD_PREP(LCDC_LAYER0_CONFIG_WIDTH_MASK, width);
  if (state->rotated) {
    // Read from the last line up
    layer |= LCDC_LAYER0_CONFIG_V_MIRROR;
    src += (uint32_t)width * (roi_y1 - roi_y0);
  }

  prv_write(lcdc, SF32LB52_LCDC_LAYER0_CONFIG_OFFSET, layer);
  prv_write(lcdc, SF32LB52_LCDC_LAYER0_DECOMP_OFFSET, 0U);
  prv_write(lcdc, SF32LB52_LCDC_LAYER0_TL_POS_OFFSET,
            PBL_FIELD_PREP(LCDC_LAYER0_TL_POS_X0_MASK, 0U) |
                PBL_FIELD_PREP(LCDC_LAYER0_TL_POS_Y0_MASK, roi_y0));
  prv_write(lcdc, SF32LB52_LCDC_LAYER0_BR_POS_OFFSET,
            PBL_FIELD_PREP(LCDC_LAYER0_BR_POS_X1_MASK, width - 1U) |
                PBL_FIELD_PREP(LCDC_LAYER0_BR_POS_Y1_MASK, y1_doubled));
  prv_write(lcdc, SF32LB52_LCDC_LAYER0_SRC_OFFSET, src);
  prv_write(lcdc, SF32LB52_LCDC_LAYER0_FILTER_OFFSET, 0U);
  prv_write(lcdc, SF32LB52_LCDC_LAYER0_FILL_OFFSET, 0U);

  uint32_t start_line = (timing->vback_porch + roi_y0) * 2U + 1U;
  uint32_t end_line = (timing->vback_porch + roi_y1 + 1U) * 2U;
  uint32_t start_col = timing->hback_porch / 2U;
  uint32_t end_col = (timing->hback_porch + width) / 2U - 1U;

  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF2_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF2_ST_LINE_MASK, start_line) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF2_END_LINE_MASK, end_line));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF9_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF9_ENB_ST_LINE_MASK, start_line + 1U) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF9_ENB_END_LINE_MASK, end_line + 1U));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF3_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF3_ST_COL_MASK, start_col) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF3_END_COL_MASK, end_col));
  prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CONF10_OFFSET,
            PBL_FIELD_PREP(LCDC_JDI_PAR_CONF10_HC_ST_LINE_MASK, start_line) |
                PBL_FIELD_PREP(LCDC_JDI_PAR_CONF10_HC_END_LINE_MASK, end_line + 2U));

  // First interrupt halfway through the frame
  prv_modify(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET, LCDC_JDI_PAR_CTRL_INT_LINE_NUM_MASK,
             PBL_FIELD_PREP(LCDC_JDI_PAR_CTRL_INT_LINE_NUM_MASK, state->max_line / 2U - 1U));
  prv_modify(lcdc, SF32LB52_LCDC_SETTING_OFFSET, 0U,
             LCDC_SETTING_JDI_PARL_INTR_MASK | LCDC_SETTING_EOF_MASK);

  prv_modify(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET, 0U, LCDC_JDI_PAR_CTRL_XRST);
  pbl_busy_wait_us(LCDC_XRST_DELAY_US);
  prv_modify(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET, 0U, LCDC_JDI_PAR_CTRL_ENABLE);
  pbl_busy_wait_us(LCDC_START_DELAY_US);

  return 0;
}

static void prv_update_end(const struct pbl_display_sf32lb_lcdc *lcdc, int status) {
  prv_rows_convert(lcdc, prv_to_222);
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);
  pbl_display_complete(&lcdc->disp, status);
}

// Returns true at the end of the frame
static bool prv_handle_irq(const struct pbl_display_sf32lb_lcdc *lcdc, uint32_t irq, int *status) {
  if ((irq & LCDC_IRQ_JDI_PAR_UDR_RAW_STAT) != 0U) {
    *status = -EIO;
  }

  if ((irq & LCDC_IRQ_JDI_PARL_INTR_RAW_STAT) != 0U) {
    uint32_t ctrl = prv_read(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET);
    uint32_t max_line = PBL_FIELD_GET(LCDC_JDI_PAR_CONF1_MAX_LINE_MASK,
                                      prv_read(lcdc, SF32LB52_LCDC_JDI_PAR_CONF1_OFFSET));

    if (PBL_FIELD_GET(LCDC_JDI_PAR_CTRL_INT_LINE_NUM_MASK, ctrl) != max_line) {
      // Halfway: interrupt again at the end, and send the frame only once
      ctrl &= ~(LCDC_JDI_PAR_CTRL_INT_LINE_NUM_MASK | LCDC_JDI_PAR_CTRL_ENABLE);
      ctrl |= PBL_FIELD_PREP(LCDC_JDI_PAR_CTRL_INT_LINE_NUM_MASK, max_line);
      prv_write(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET, ctrl);
      return false;
    }

    prv_modify(lcdc, SF32LB52_LCDC_SETTING_OFFSET, LCDC_SETTING_JDI_PARL_INTR_MASK, 0U);
    prv_modify(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET, LCDC_JDI_PAR_CTRL_XRST, 0U);
    prv_modify(lcdc, SF32LB52_LCDC_JDI_PAR_EX_CTRL_OFFSET, 0U, LCDC_JDI_PAR_EX_CTRL_CNT_EN);
  }

  if ((irq & LCDC_IRQ_EOF_STAT) == 0U) {
    return false;
  }

  prv_modify(lcdc, SF32LB52_LCDC_SETTING_OFFSET, LCDC_SETTING_EOF_MASK, 0U);

  return true;
}

void pbl_display_sf32lb_lcdc_irq_handler(const struct pbl_display_sf32lb_lcdc *lcdc) {
  struct pbl_display_sf32lb_lcdc_state *state = lcdc->state;
  uint32_t irq;
  int status = 0;
  bool ended;

  // The update may be aborted from an interrupt of a higher priority
  pbl_irq_lock();
  irq = prv_read(lcdc, SF32LB52_LCDC_IRQ_OFFSET);
  prv_write(lcdc, SF32LB52_LCDC_IRQ_OFFSET, irq);
  ended = state->updating && prv_handle_irq(lcdc, irq, &status);
  if (ended) {
    state->updating = false;
  }
  pbl_irq_unlock();

  if (ended) {
    prv_update_end(lcdc, status);
  }
}

static int prv_init(const struct pbl_display *disp) {
  const struct pbl_display_sf32lb_lcdc *lcdc = prv_lcdc(disp);
  const struct pbl_panel_props *panel = pbl_panel_get_props(lcdc->panel);
  const struct pbl_panel_timing *timing = panel->timing;
  int ret;

  if (panel->bus_format != PBL_PANEL_BUS_FORMAT_JDI_RGB222 ||
      timing->hactive != disp->props.width || timing->vactive != disp->props.height ||
      (disp->props.width % 4U) != 0U) {
    return -EINVAL;
  }

  // Power cycle the panel with its inputs as the sleep state leaves them, e.g. driven low
  ret = pbl_pinctrl_select_state(&lcdc->pinctrl, PBL_PINCTRL_STATE_SLEEP);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_panel_unprepare(lcdc->panel);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&lcdc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = prv_hw_init(lcdc);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_enable(lcdc->irq);

  return prv_panel_on(lcdc);
}

static int prv_enable(const struct pbl_display *disp) {
  return prv_panel_on(prv_lcdc(disp));
}

static int prv_disable(const struct pbl_display *disp) {
  return prv_panel_off(prv_lcdc(disp));
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  const struct pbl_display_sf32lb_lcdc *lcdc = prv_lcdc(disp);

  lcdc->state->rotated = rotated;

  return 0;
}

static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  const struct pbl_display_sf32lb_lcdc *lcdc = prv_lcdc(disp);
  struct pbl_display_sf32lb_lcdc_state *state = lcdc->state;
  int ret;

  if (buf->pitch != disp->props.width) {
    return -EINVAL;
  }

  state->fb = buf->data;
  state->pitch = buf->pitch;
  state->y0 = y0;
  state->y1 = y1;

  // Converted in place, to save a framebuffer of RAM
  prv_rows_convert(lcdc, prv_to_332);

  pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPWFI);

  state->updating = true;
  ret = prv_update_start(lcdc);
  if (ret != 0) {
    PBL_LOG_ERR("display: update start failed (%d)", ret);
    state->updating = false;
    prv_rows_convert(lcdc, prv_to_222);
    pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);
    return ret;
  }

  return 0;
}

static void prv_abort(const struct pbl_display *disp) {
  const struct pbl_display_sf32lb_lcdc *lcdc = prv_lcdc(disp);
  struct pbl_display_sf32lb_lcdc_state *state = lcdc->state;

  // The interrupt handler is ending it
  if (!state->updating) {
    return;
  }
  state->updating = false;

  prv_modify(lcdc, SF32LB52_LCDC_SETTING_OFFSET,
             LCDC_SETTING_JDI_PARL_INTR_MASK | LCDC_SETTING_EOF_MASK, 0U);
  prv_modify(lcdc, SF32LB52_LCDC_JDI_PAR_CTRL_OFFSET,
             LCDC_JDI_PAR_CTRL_ENABLE | LCDC_JDI_PAR_CTRL_XRST, 0U);
  prv_write(lcdc, SF32LB52_LCDC_IRQ_OFFSET, prv_read(lcdc, SF32LB52_LCDC_IRQ_OFFSET));

  prv_rows_convert(lcdc, prv_to_222);
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);
}

const struct pbl_display_ops pbl_display_sf32lb_lcdc_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .abort = prv_abort,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_lcdc_display)
