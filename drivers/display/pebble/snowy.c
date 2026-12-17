/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/display/snowy.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_display_snowy, CONFIG_DRIVER_DISPLAY_LOG_LEVEL);

#define CMD_FRAME_BEGIN 0x05U

#define PROGRAM_ATTEMPTS      3U
#define RESET_LOW_US          10U
#define RESET_TIMEOUT_US      500000U
#define HOUSEKEEPING_US       1000U
#define CDONE_TIMEOUT_MS      100U
#define CS_SETUP_US           5U
#define FRAME_DRAW_TIMEOUT_MS 40U
#define RAIL_DELAY_MS         2U

// The framebuffer bitstream the FPGA is configured with, its zero runs encoded: the escape
// byte, then bytes as they are but for the escape byte, followed by 0x00 at the end, 0x01 for
// itself, or a run of zeros, of 2-127 in one byte or of 128 and more in two with the top bit set
static const uint8_t s_bitstream[] = {
#embed "snowy/display.fpga.sle"
};

#define SLE_END     0x00U
#define SLE_LITERAL 0x01U
#define SLE_LONG    0x80U

static const struct pbl_display_snowy *prv_snowy(const struct pbl_display *disp) {
  return PBL_CONTAINER_OF(disp, const struct pbl_display_snowy, disp);
}

// A panel line is a column of the frame, from its bottom: the most significant bits of every
// pixel, then the least significant ones, each byte holding a pair of pixels
static void prv_encode(const struct pbl_display_snowy *snowy, uint16_t col, uint8_t *line) {
  const struct pbl_display_snowy_state *state = snowy->state;
  const uint8_t *fb = state->fb.data;
  uint32_t pitch = state->fb.pitch;

  for (uint16_t i = 0U; i < SNOWY_DISPLAY_HEIGHT / 2U; i++) {
    uint8_t odd;
    uint8_t even;

    if (state->rotated) {
      uint16_t x = SNOWY_DISPLAY_WIDTH - 1U - col;

      odd = fb[pitch * (2U * i) + x];
      even = fb[pitch * (2U * i + 1U) + x];
    } else {
      odd = fb[pitch * (SNOWY_DISPLAY_HEIGHT - 1U - 2U * i) + col];
      even = fb[pitch * (SNOWY_DISPLAY_HEIGHT - 2U - 2U * i) + col];
    }

    line[i] = (odd & 0x2aU) | ((even & 0x2aU) >> 1);
    line[i + SNOWY_DISPLAY_HEIGHT / 2U] = ((odd & 0x15U) << 1) | (even & 0x15U);
  }
}

static void prv_finish(const struct pbl_display_snowy *snowy, int status) {
  (void)pbl_intc_disable(&snowy->state->busy_irq);
  pbl_spi_release(&snowy->spi);
  pbl_display_complete(&snowy->disp, status);
}

static void prv_line_done(int status, void *arg);

// Sends the line encoded last, then encodes the one after it in the other buffer
static void prv_send_next(const struct pbl_display_snowy *snowy) {
  struct pbl_display_snowy_state *state = snowy->state;
  int ret;

  state->xfer =
      (struct pbl_spi_xfer){.tx_buf = state->line[state->idx], .len = SNOWY_DISPLAY_HEIGHT};
  ret = pbl_spi_transfer_async(&snowy->spi, &state->xfer, 1U, prv_line_done, (void *)snowy);
  if (ret != 0) {
    prv_finish(snowy, ret);
    return;
  }

  state->idx ^= 1U;
  state->next++;
  if (state->next < SNOWY_DISPLAY_WIDTH) {
    prv_encode(snowy, state->next, state->line[state->idx]);
  }
}

// The FPGA takes the next line once it releases busy
static void prv_line_done(int status, void *arg) {
  const struct pbl_display_snowy *snowy = arg;
  struct pbl_display_snowy_state *state = snowy->state;
  bool send;

  if (state->aborted) {
    pbl_spi_release(&snowy->spi);
    return;
  }

  if (status != 0 || state->next == SNOWY_DISPLAY_WIDTH) {
    prv_finish(snowy, status);
    return;
  }

  pbl_irq_lock();
  state->waiting = pbl_gpio_get(&snowy->busy) == 1;
  send = !state->waiting;
  pbl_irq_unlock();

  if (send) {
    prv_send_next(snowy);
  }
}

static void prv_busy_isr(void *arg) {
  const struct pbl_display_snowy *snowy = arg;
  struct pbl_display_snowy_state *state = snowy->state;

  // An edge from before the wait
  if (!state->waiting || pbl_gpio_get(&snowy->busy) == 1) {
    return;
  }

  state->waiting = false;
  prv_send_next(snowy);
}

// Decoded into a line buffer, which nothing draws from while the FPGA is not configured
static int prv_write_bitstream(const struct pbl_display_snowy *snowy) {
  uint8_t *buf = snowy->state->line[0];
  const uint8_t escape = s_bitstream[0];
  size_t pos = 1U;
  size_t len = 0U;
  uint32_t zeros = 0U;
  int ret;

  while (true) {
    uint8_t byte = 0U;

    if (zeros > 0U) {
      zeros--;
    } else {
      if (pos + 1U >= sizeof(s_bitstream)) {
        return -EINVAL;
      }
      byte = s_bitstream[pos++];
      if (byte == escape) {
        uint8_t code = s_bitstream[pos++];

        if (code == SLE_END) {
          break;
        }

        if (code == SLE_LITERAL) {
          byte = escape;
        } else {
          zeros = code;
          if ((code & SLE_LONG) != 0U) {
            if (pos >= sizeof(s_bitstream)) {
              return -EINVAL;
            }
            zeros = ((((uint32_t)code & ~SLE_LONG) << 8) | s_bitstream[pos++]) + SLE_LONG;
          }
          zeros--;
          byte = 0U;
        }
      }
    }

    buf[len++] = byte;
    if (len == sizeof(snowy->state->line[0])) {
      ret = pbl_spi_write(&snowy->spi, buf, len);
      if (ret != 0) {
        return ret;
      }
      len = 0U;
    }
  }

  return (len > 0U) ? pbl_spi_write(&snowy->spi, buf, len) : 0;
}

static int prv_program(const struct pbl_display_snowy *snowy) {
  static const uint8_t zeros[9] = {0};
  int ret;

  ret = pbl_spi_hold(&snowy->spi);
  if (ret != 0) {
    return ret;
  }

  // Configuration from the host starts with the chip select asserted out of reset
  pbl_spi_cs_set(&snowy->spi, true);
  (void)pbl_gpio_set(&snowy->reset, true);
  pbl_busy_wait_us(RESET_LOW_US);
  (void)pbl_gpio_set(&snowy->reset, false);

  // Open drain: the pull-up takes its time
  ret = PBL_POLL_BUSY_US(pbl_gpio_get(&snowy->reset) == 0, 100U, RESET_TIMEOUT_US);
  if (ret != 0) {
    goto out;
  }
  pbl_busy_wait_us(HOUSEKEEPING_US);

  ret = prv_write_bitstream(snowy);
  if (ret != 0) {
    goto out;
  }

  // 49 clocks or more end the configuration, with the chip select inactive
  pbl_spi_cs_set(&snowy->spi, false);
  ret = pbl_spi_write(&snowy->spi, zeros, sizeof(zeros));

out:
  pbl_spi_release(&snowy->spi);
  if (ret != 0) {
    return ret;
  }

  return PBL_POLL_SLEEP_MS(pbl_gpio_get(&snowy->cdone) == 1, 1U, CDONE_TIMEOUT_MS);
}

static int prv_rails_on(const struct pbl_display_snowy *snowy) {
  int ret;

  pbl_sleep_ms(RAIL_DELAY_MS);
  if (snowy->vddc != nullptr) {
    ret = pbl_regulator_enable(snowy->vddc);
    if (ret != 0) {
      return ret;
    }
    pbl_sleep_ms(RAIL_DELAY_MS);
  }

  return pbl_regulator_enable(snowy->vddp);
}

static int prv_rails_off(const struct pbl_display_snowy *snowy) {
  int ret;

  ret = pbl_regulator_disable(snowy->vddp);
  if (ret != 0 || snowy->vddc == nullptr) {
    return ret;
  }

  pbl_sleep_ms(RAIL_DELAY_MS);

  return pbl_regulator_disable(snowy->vddc);
}

static int prv_init(const struct pbl_display *disp) {
  const struct pbl_display_snowy *snowy = prv_snowy(disp);
  struct pbl_display_snowy_state *state = snowy->state;
  int ret;

  *state = (struct pbl_display_snowy_state){0};

  ret = pbl_spi_setup(&snowy->spi);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_configure(&snowy->reset, PBL_GPIO_OUTPUT_INACTIVE);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_configure(&snowy->cdone, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_configure(&snowy->busy, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_to_irq(&snowy->busy, PBL_IRQ_TYPE_EDGE_FALLING, &state->busy_irq);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&state->busy_irq, prv_busy_isr, (void *)snowy);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_init(&snowy->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&snowy->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&snowy->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_regulator_enable(snowy->vlcd);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < PROGRAM_ATTEMPTS; i++) {
    ret = prv_program(snowy);
    if (ret == 0) {
      break;
    }
    PBL_LOG_WRN("FPGA configuration failed (%d)", ret);
  }
  if (ret != 0) {
    return ret;
  }

  return prv_rails_on(snowy);
}

static int prv_enable(const struct pbl_display *disp) {
  return prv_rails_on(prv_snowy(disp));
}

static int prv_disable(const struct pbl_display *disp) {
  return prv_rails_off(prv_snowy(disp));
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  prv_snowy(disp)->state->rotated = rotated;

  return 0;
}

// The FPGA takes whole frames, which the framebuffer holds
static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  const struct pbl_display_snowy *snowy = prv_snowy(disp);
  struct pbl_display_snowy_state *state = snowy->state;
  static const uint8_t cmd = CMD_FRAME_BEGIN;
  int ret;

  (void)y0;
  (void)y1;

  // Drawing the previous frame. Starting a frame resets a stuck FPGA.
  (void)PBL_POLL_SLEEP_MS(pbl_gpio_get(&snowy->busy) == 0, 1U, FRAME_DRAW_TIMEOUT_MS);

  ret = pbl_spi_hold(&snowy->spi);
  if (ret != 0) {
    return ret;
  }

  state->fb = *buf;
  state->aborted = false;
  state->waiting = false;
  state->idx = 0U;
  state->next = 0U;
  prv_encode(snowy, 0U, state->line[0]);

  pbl_spi_cs_set(&snowy->spi, true);
  pbl_busy_wait_us(CS_SETUP_US);

  ret = pbl_spi_write(&snowy->spi, &cmd, 1U);
  if (ret != 0) {
    pbl_spi_release(&snowy->spi);
    return ret;
  }

  ret = pbl_intc_enable(&state->busy_irq);
  if (ret != 0) {
    pbl_spi_release(&snowy->spi);
    return ret;
  }

  pbl_irq_lock();
  prv_send_next(snowy);
  pbl_irq_unlock();

  return 0;
}

// A line in flight releases the bus when done, else it is released here
static void prv_abort(const struct pbl_display *disp) {
  const struct pbl_display_snowy *snowy = prv_snowy(disp);
  struct pbl_display_snowy_state *state = snowy->state;

  (void)pbl_intc_disable(&state->busy_irq);
  if (state->waiting) {
    state->waiting = false;
    pbl_spi_release(&snowy->spi);
  } else {
    state->aborted = true;
  }
}

const struct pbl_display_ops pbl_display_snowy_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .abort = prv_abort,
};

#include PBL_DT_INSTANCES(pebble_snowy_display)
