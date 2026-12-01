/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/input/gpio_keys.h>
#include <pbl/input/input.h>
#include <pbl/util/misc.h>

static void prv_report(struct pbl_input_gpio_keys_key_state *state) {
  int pressed = pbl_gpio_get(&state->key->gpio);

  if (pressed < 0 || (pressed != 0) == state->pressed) {
    return;
  }

  state->pressed = pressed != 0;
  pbl_input_report_key(state->key->code, state->pressed, true);
}

static void prv_debounced(struct pbl_timer *timer) {
  prv_report(PBL_CONTAINER_OF(timer, struct pbl_input_gpio_keys_key_state, timer));
}

#ifdef CONFIG_GPIO_CAN_SLEEP
static void prv_debounced_work(struct pbl_work *work) {
  prv_report(PBL_CONTAINER_OF(work, struct pbl_input_gpio_keys_key_state, dwork.work));
}
#endif

static void prv_edge(void *arg) {
  struct pbl_input_gpio_keys_key_state *state = arg;
  pbl_timeout_t delay = PBL_MSEC(state->key->debounce_interval_ms);

#ifdef CONFIG_GPIO_CAN_SLEEP
  if (pbl_gpio_can_sleep(&state->key->gpio)) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->dwork, delay);
    return;
  }
#endif

  pbl_timer_start(&state->timer, delay);
}

static int prv_key_init(const struct pbl_input_gpio_keys_key *key,
                        struct pbl_input_gpio_keys_key_state *state) {
  struct pbl_irq_spec irq;
  int ret;

  ret = pbl_device_init(&key->gpio.port->dev);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_configure(&key->gpio, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_to_irq(&key->gpio, PBL_IRQ_TYPE_EDGE_BOTH, &irq);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_device_init(&irq.intc->dev);
  if (ret != 0) {
    return ret;
  }

  state->key = key;
  state->pressed = false;
  pbl_timer_init(&state->timer, prv_debounced);
#ifdef CONFIG_GPIO_CAN_SLEEP
  pbl_delayed_work_init(&state->dwork, prv_debounced_work);
#endif

  ret = pbl_intc_request(&irq, prv_edge, state);
  if (ret != 0) {
    return ret;
  }

  // A key wakes the system when pressed, not on its release
  if (key->wakeup_source) {
    ret = pbl_intc_set_wake(&irq, (key->gpio.flags & PBL_GPIO_ACTIVE_LOW) != 0U
                                      ? PBL_IRQ_TYPE_LEVEL_LOW
                                      : PBL_IRQ_TYPE_LEVEL_HIGH);
    if (ret != 0) {
      return ret;
    }
  }

  ret = pbl_intc_enable(&irq);
  if (ret != 0) {
    return ret;
  }

  prv_edge(state);

  return 0;
}

int pbl_input_gpio_keys_init(const struct pbl_device *dev) {
  const struct pbl_input_gpio_keys *keys =
      PBL_CONTAINER_OF(dev, const struct pbl_input_gpio_keys, dev);
  int ret;

  for (uint8_t i = 0U; i < keys->num_keys; i++) {
    ret = prv_key_init(&keys->keys[i], &keys->state[i]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

#include PBL_DT_INSTANCES(gpio_keys)
