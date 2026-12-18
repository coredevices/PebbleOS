/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/input/adbs_a320.h>
#include <pbl/input/input.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#define ADBS_A320_PID        0x00U
#define ADBS_A320_MOTION     0x02U
#define ADBS_A320_MOTION_MOT PBL_BIT(7)
#define ADBS_A320_DELTA_X    0x03U
#define ADBS_A320_DELTA_Y    0x04U

// NRST pulse, then the time to come up and take its TWI address
#define ADBS_A320_RESET_MS   1U
#define ADBS_A320_STARTUP_MS 100U
// Reports read per run of the work, and the wait before the next while MOTION stays asserted
#define ADBS_A320_READS_MAX 8U
#define ADBS_A320_POLL_MS   5U

static int prv_read_motion(const struct pbl_input_adbs_a320 *ofn, bool *moved, int8_t *dx,
                           int8_t *dy) {
  uint8_t motion;
  uint8_t x;
  uint8_t y;
  int ret;

  // Motion latches Delta_X and Delta_Y; the address does not advance, so one read each
  ret = pbl_i2c_reg_read_byte(&ofn->i2c, ADBS_A320_MOTION, &motion);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_read_byte(&ofn->i2c, ADBS_A320_DELTA_X, &x);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_read_byte(&ofn->i2c, ADBS_A320_DELTA_Y, &y);
  if (ret != 0) {
    return ret;
  }

  *moved = (motion & ADBS_A320_MOTION_MOT) != 0U;
  *dx = (int8_t)x;
  *dy = (int8_t)y;

  return 0;
}

// MOTION is active low; its line reads back the physical level
static bool prv_motion_asserted(const struct pbl_input_adbs_a320 *ofn) {
  return pbl_gpio_get(&ofn->motion) == 0;
}

static void prv_work(struct pbl_work *work) {
  struct pbl_input_adbs_a320_state *state =
      PBL_CONTAINER_OF(work, struct pbl_input_adbs_a320_state, work.work);
  const struct pbl_input_adbs_a320 *ofn = state->ofn;

  for (uint8_t i = 0U; i < ADBS_A320_READS_MAX; i++) {
    bool moved;
    int8_t dx;
    int8_t dy;

    if (prv_read_motion(ofn, &moved, &dx, &dy) != 0 || !moved) {
      break;
    }

    pbl_input_report_rel(PBL_INPUT_REL_X, ofn->inverted_x ? -dx : dx, false);
    pbl_input_report_rel(PBL_INPUT_REL_Y, ofn->inverted_y ? -dy : dy, true);

    if (!prv_motion_asserted(ofn)) {
      return;
    }
  }

  // MOTION held: more to read than the edge told
  if (prv_motion_asserted(ofn)) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->work, PBL_MSEC(ADBS_A320_POLL_MS));
  }
}

static void prv_isr(void *arg) {
  const struct pbl_input_adbs_a320 *ofn = arg;

  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &ofn->state->work, PBL_NO_WAIT);
}

static int prv_inhibit(const struct pbl_input *input) {
  const struct pbl_input_adbs_a320 *ofn =
      PBL_CONTAINER_OF(input, const struct pbl_input_adbs_a320, input);
  int ret;

  ret = pbl_intc_disable(&ofn->irq);
  if (ret != 0) {
    return ret;
  }

  (void)pbl_delayed_work_cancel_sync(&ofn->state->work);

  // Stops the LED; registers are kept
  ret = pbl_gpio_set(&ofn->shutdown, true);
  if (ret != 0) {
    (void)pbl_intc_enable(&ofn->irq);
    return ret;
  }

  return 0;
}

static int prv_uninhibit(const struct pbl_input *input) {
  const struct pbl_input_adbs_a320 *ofn =
      PBL_CONTAINER_OF(input, const struct pbl_input_adbs_a320, input);
  bool moved;
  int8_t dx;
  int8_t dy;
  int ret;

  if (pbl_gpio_is_connected(&ofn->shutdown)) {
    ret = pbl_gpio_set(&ofn->shutdown, false);
    if (ret != 0) {
      return ret;
    }

    pbl_sleep_ms(ADBS_A320_STARTUP_MS);
  }

  // Motion from before, read once whatever MOTION says
  ret = prv_read_motion(ofn, &moved, &dx, &dy);
  if (ret != 0) {
    (void)pbl_gpio_set(&ofn->shutdown, true);
    return ret;
  }

  ret = pbl_intc_enable(&ofn->irq);
  if (ret != 0) {
    (void)pbl_gpio_set(&ofn->shutdown, true);
    return ret;
  }

  return 0;
}

const struct pbl_input_ops pbl_input_adbs_a320_ops = {
  .inhibit = prv_inhibit,
  .uninhibit = prv_uninhibit,
};

int pbl_input_adbs_a320_init(const struct pbl_device *dev) {
  const struct pbl_input_adbs_a320 *ofn =
      PBL_CONTAINER_OF(dev, const struct pbl_input_adbs_a320, input.dev);
  uint8_t pid;
  bool moved;
  int8_t dx;
  int8_t dy;
  int ret;

  ofn->state->ofn = ofn;
  pbl_delayed_work_init(&ofn->state->work, prv_work);

  ret = pbl_gpio_configure(&ofn->shutdown, PBL_GPIO_OUTPUT_INACTIVE);
  if (ret != 0) {
    return ret;
  }

  // The address straps are taken on the release of NRST
  ret = pbl_gpio_configure(&ofn->reset, PBL_GPIO_OUTPUT_ACTIVE);
  if (ret != 0) {
    return ret;
  }

  if (pbl_gpio_is_connected(&ofn->reset)) {
    pbl_sleep_ms(ADBS_A320_RESET_MS);
    ret = pbl_gpio_set(&ofn->reset, false);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_sleep_ms(ADBS_A320_STARTUP_MS);

  // Some parts report another product ID, with the same motion registers
  ret = pbl_i2c_reg_read_byte(&ofn->i2c, ADBS_A320_PID, &pid);
  if (ret != 0) {
    return ret;
  }

  // Motion from before, read once whatever MOTION says
  ret = prv_read_motion(ofn, &moved, &dx, &dy);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_configure(&ofn->motion, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&ofn->irq, prv_isr, (void *)ofn);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_enable(&ofn->irq);
}

#include PBL_DT_INSTANCES(avago_adbs_a320)
