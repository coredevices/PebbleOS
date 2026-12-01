/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/input/tca8418.h>
#include <pbl/input/input.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#define TCA8418_CFG          0x01U
#define TCA8418_CFG_KE_IEN   PBL_BIT(0)
#define TCA8418_CFG_OVR_IEN  PBL_BIT(3)
#define TCA8418_CFG_INT_CFG  PBL_BIT(4)
#define TCA8418_INT_STAT     0x02U
#define TCA8418_INT_STAT_ALL 0x1FU
#define TCA8418_KEY_LCK_EC   0x03U
#define TCA8418_KEC_MASK     PBL_GENMASK(3, 0)
#define TCA8418_KEY_EVENT_A  0x04U
#define TCA8418_EVENT_PRESS  PBL_BIT(7)
#define TCA8418_EVENT_KEY    PBL_GENMASK(6, 0)
// GPIO registers, three each: ROW0-7, COL0-7, COL8-9
#define TCA8418_GPIO_DAT_STAT1 0x14U
#define TCA8418_GPIO_DAT_OUT1  0x17U
#define TCA8418_KP_GPIO1       0x1DU
#define TCA8418_GPI_EM1        0x20U
#define TCA8418_GPIO_DIR1      0x23U
#define TCA8418_DEBOUNCE_DIS1  0x29U
#define TCA8418_GPIO_PULL1     0x2CU

#define TCA8418_MAX_ROWS 8U
#define TCA8418_MAX_COLS 10U

// Key numbers 1-80 are row * 10 + column + 1, 97-114 GPI events of pins 0-17
#define TCA8418_KEY_NUM_MAX 80U
#define TCA8418_KEY_GPI     97U

#define MATRIX_ROW(entry)  (((entry) >> 24) & 0xFFU)
#define MATRIX_COL(entry)  (((entry) >> 16) & 0xFFU)
#define MATRIX_CODE(entry) ((entry) & 0xFFFFU)

static uint16_t prv_code(const struct pbl_input_tca8418 *tca, uint8_t row, uint8_t col) {
  for (uint8_t i = 0U; i < tca->keymap_len; i++) {
    uint32_t entry = tca->keymap[i];

    if (MATRIX_ROW(entry) == row && MATRIX_COL(entry) == col) {
      return MATRIX_CODE(entry);
    }
  }

  return PBL_INPUT_KEY_UNKNOWN;
}

static void prv_report(const struct pbl_input_tca8418 *tca, uint8_t event) {
  uint8_t key = PBL_FIELD_GET(TCA8418_EVENT_KEY, event);
  uint8_t row;
  uint8_t col;

  // The handler reads the level: both edges are events
  if (key >= TCA8418_KEY_GPI && key < TCA8418_KEY_GPI + PBL_INPUT_TCA8418_NUM_PINS) {
    if ((tca->state->gpi_enabled & PBL_BIT(key - TCA8418_KEY_GPI)) != 0U) {
      pbl_intc_dispatch(tca->intc, key - TCA8418_KEY_GPI);
    }
    return;
  }

  if (key == 0U || key > TCA8418_KEY_NUM_MAX) {
    return;
  }

  row = (key - 1U) / TCA8418_MAX_COLS;
  col = (key - 1U) % TCA8418_MAX_COLS;

  pbl_input_report(PBL_INPUT_EV_MSC, PBL_INPUT_MSC_SCAN, (row << 8) | col, false);
  pbl_input_report_key(prv_code(tca, row, col), (event & TCA8418_EVENT_PRESS) != 0U, true);
}

static int prv_drain(const struct pbl_input_tca8418 *tca) {
  uint8_t count;
  uint8_t event;
  int ret;

  ret = pbl_i2c_reg_read_byte(&tca->i2c, TCA8418_KEY_LCK_EC, &count);
  if (ret != 0) {
    return ret;
  }

  for (count = PBL_FIELD_GET(TCA8418_KEC_MASK, count); count > 0U; count--) {
    ret = pbl_i2c_reg_read_byte(&tca->i2c, TCA8418_KEY_EVENT_A, &event);
    if (ret != 0) {
      return ret;
    }

    if (event == 0U) {
      break;
    }

    prv_report(tca, event);
  }

  // The line reasserts if events came in meanwhile (INT_CFG)
  return pbl_i2c_reg_write_byte(&tca->i2c, TCA8418_INT_STAT, TCA8418_INT_STAT_ALL);
}

static int prv_write_banks(const struct pbl_input_tca8418 *tca, uint8_t reg, uint32_t bits) {
  for (uint8_t bank = 0U; bank < 3U; bank++) {
    int ret = pbl_i2c_reg_write_byte(&tca->i2c, reg + bank, (uint8_t)(bits >> (bank * 8U)));

    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

// Puts the events of the enabled GPIO interrupts in the FIFO, from outside the interrupt lock
static int prv_sync_gpi(const struct pbl_input_tca8418 *tca) {
  struct pbl_input_tca8418_state *state = tca->state;
  uint32_t enabled = state->gpi_enabled;
  int ret;

  if (enabled == state->gpi_written) {
    return 0;
  }

  ret = prv_write_banks(tca, TCA8418_GPI_EM1, enabled);
  if (ret == 0) {
    state->gpi_written = enabled;
  }

  return ret;
}

static void prv_work(struct pbl_work *work) {
  struct pbl_input_tca8418_state *state =
      PBL_CONTAINER_OF(work, struct pbl_input_tca8418_state, work);

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  (void)prv_sync_gpi(state->tca);
  // On a failed read the scanner pulses its line again for the events left
  (void)prv_drain(state->tca);
  pbl_mutex_unlock(&state->lock);
}

static void prv_isr(void *arg) {
  const struct pbl_input_tca8418 *tca = arg;

  (void)pbl_work_submit(&pbl_sys_workq, &tca->state->work);
}

int pbl_input_tca8418_init(const struct pbl_device *dev) {
  const struct pbl_input_tca8418 *tca = PBL_CONTAINER_OF(dev, const struct pbl_input_tca8418, dev);
  uint32_t keypad = (PBL_BIT(tca->num_rows) - 1U) | ((PBL_BIT(tca->num_cols) - 1U) << 8);
  int ret;

  if (tca->num_rows == 0U || tca->num_rows > TCA8418_MAX_ROWS || tca->num_cols == 0U ||
      tca->num_cols > TCA8418_MAX_COLS) {
    return -EINVAL;
  }

  tca->state->tca = tca;
  pbl_work_init(&tca->state->work, prv_work);

  ret = prv_write_banks(tca, TCA8418_KP_GPIO1, keypad);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_write_byte(&tca->i2c, TCA8418_CFG,
                               TCA8418_CFG_KE_IEN | TCA8418_CFG_OVR_IEN | TCA8418_CFG_INT_CFG);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_device_init(&tca->irq.intc->dev);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&tca->irq, prv_isr, (void *)tca);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_enable(&tca->irq);
  if (ret != 0) {
    return ret;
  }

  // Events from before the interrupt was enabled
  return prv_drain(tca);
}

static bool prv_is_gpio(const struct pbl_input_tca8418 *tca, uint8_t pin) {
  if (pin < 8U) {
    return pin >= tca->num_rows;
  }

  return pin < PBL_INPUT_TCA8418_NUM_PINS && (pin - 8U) >= tca->num_cols;
}

static int prv_update(const struct pbl_input_tca8418 *tca, uint8_t reg, uint8_t pin, bool set) {
  uint8_t bit = (uint8_t)PBL_BIT(pin % 8U);

  return pbl_i2c_reg_update_byte(&tca->i2c, reg + pin / 8U, bit, set ? bit : 0U);
}

static const struct pbl_input_tca8418 *prv_port_tca(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_input_tca8418_gpio, port)->tca;
}

static int prv_gpio_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_input_tca8418 *tca = prv_port_tca(port);
  bool output = (flags & PBL_GPIO_OUTPUT) != 0U;
  int ret;

  if (!prv_is_gpio(tca, pin)) {
    return -EINVAL;
  }

  // Pull-ups only, push-pull outputs
  if ((flags & (PBL_GPIO_PULL_DOWN | PBL_GPIO_OPEN_DRAIN)) != 0U) {
    return -ENOTSUP;
  }

  pbl_mutex_lock(&tca->state->lock, PBL_FOREVER);

  ret = prv_update(tca, TCA8418_GPIO_PULL1, pin, (flags & PBL_GPIO_PULL_UP) == 0U);
  // The data status only follows an input whose debounce is off; keys debounce in software
  if (ret == 0) {
    ret = prv_update(tca, TCA8418_DEBOUNCE_DIS1, pin, !output);
  }
  if (ret == 0 && output &&
      (flags & (PBL_GPIO_OUTPUT_INIT_LOW | PBL_GPIO_OUTPUT_INIT_HIGH)) != 0U) {
    ret = prv_update(tca, TCA8418_GPIO_DAT_OUT1, pin, (flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U);
  }
  if (ret == 0) {
    ret = prv_update(tca, TCA8418_GPIO_DIR1, pin, output);
  }

  pbl_mutex_unlock(&tca->state->lock);

  return ret;
}

static int prv_gpio_get(const struct pbl_gpio_port *port, uint8_t pin) {
  const struct pbl_input_tca8418 *tca = prv_port_tca(port);
  uint8_t val;
  int ret;

  if (!prv_is_gpio(tca, pin)) {
    return -EINVAL;
  }

  ret = pbl_i2c_reg_read_byte(&tca->i2c, TCA8418_GPIO_DAT_STAT1 + pin / 8U, &val);
  if (ret != 0) {
    return ret;
  }

  return (val & PBL_BIT(pin % 8U)) != 0U ? 1 : 0;
}

static int prv_gpio_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  const struct pbl_input_tca8418 *tca = prv_port_tca(port);
  int ret;

  if (!prv_is_gpio(tca, pin)) {
    return -EINVAL;
  }

  pbl_mutex_lock(&tca->state->lock, PBL_FOREVER);
  ret = prv_update(tca, TCA8418_GPIO_DAT_OUT1, pin, level);
  pbl_mutex_unlock(&tca->state->lock);

  return ret;
}

const struct pbl_gpio_port_ops pbl_input_tca8418_gpio_ops = {
  .configure = prv_gpio_configure,
  .get = prv_gpio_get,
  .set = prv_gpio_set,
  .can_sleep = true,
};

static const struct pbl_input_tca8418 *prv_intc_tca(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_input_tca8418_intc, intc)->tca;
}

// The FIFO has both edges of a pin
static int prv_intc_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  if (hwirq >= PBL_INPUT_TCA8418_NUM_PINS || !prv_is_gpio(prv_intc_tca(intc), (uint8_t)hwirq)) {
    return -EINVAL;
  }

  return type == PBL_IRQ_TYPE_EDGE_BOTH ? 0 : -ENOTSUP;
}

// Called with interrupts locked: GPI_EM is written by the work
static int prv_intc_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_input_tca8418 *tca = prv_intc_tca(intc);

  tca->state->gpi_enabled |= PBL_BIT(hwirq);
  (void)pbl_work_submit(&pbl_sys_workq, &tca->state->work);

  return 0;
}

static int prv_intc_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_input_tca8418 *tca = prv_intc_tca(intc);

  tca->state->gpi_enabled &= ~PBL_BIT(hwirq);
  (void)pbl_work_submit(&pbl_sys_workq, &tca->state->work);

  return 0;
}

const struct pbl_intc_ops pbl_input_tca8418_intc_ops = {
  .configure = prv_intc_configure,
  .enable = prv_intc_enable,
  .disable = prv_intc_disable,
};

#include PBL_DT_INSTANCES(ti_tca8418)
