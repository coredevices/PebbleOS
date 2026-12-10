/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/intc/driver.h>

#include <clar.h>

static uint32_t s_flags;
static bool s_level;

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  s_flags = flags;
  return 0;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  return s_level;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  s_level = level;
  return 0;
}

static const struct pbl_gpio_port_ops s_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
};

static const struct pbl_intc s_intc;

PBL_DEVICE_STATE_DEFINE(s_port);
static const struct pbl_gpio_port s_port =
    PBL_GPIO_PORT_INIT(s_port, "port", nullptr, nullptr, &s_ops, 8U, &s_intc);
PBL_DEVICE_REGISTER(s_port, &s_port.dev);

static uint64_t s_bits;
static uint8_t s_bank;
static uint32_t s_get_mask;
static uint32_t s_set_mask;
static int s_multiple_calls;
static int s_multiple_ret;

static int prv_get_pin(const struct pbl_gpio_port *port, uint8_t pin) {
  return (s_bits >> pin) & 1U;
}

static int prv_set_pin(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  s_bits = level ? (s_bits | (1ULL << pin)) : (s_bits & ~(1ULL << pin));
  return 0;
}

static int prv_get_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t *bits) {
  s_multiple_calls++;
  s_bank = bank;
  s_get_mask = mask;
  if (s_multiple_ret != 0) {
    return s_multiple_ret;
  }
  *bits = (uint32_t)(s_bits >> (32U * bank));
  return 0;
}

static int prv_set_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t bits) {
  unsigned int shift = 32U * bank;

  s_multiple_calls++;
  s_bank = bank;
  s_set_mask = mask;
  if (s_multiple_ret != 0) {
    return s_multiple_ret;
  }
  s_bits = (s_bits & ~((uint64_t)mask << shift)) | ((uint64_t)(bits & mask) << shift);
  return 0;
}

static const struct pbl_gpio_port_ops s_multiple_ops = {
  .configure = prv_configure,
  .get = prv_get_pin,
  .set = prv_set_pin,
  .get_multiple = prv_get_multiple,
  .set_multiple = prv_set_multiple,
};

static const struct pbl_gpio_port_ops s_single_ops = {
  .configure = prv_configure,
  .get = prv_get_pin,
  .set = prv_set_pin,
};

PBL_DEVICE_STATE_DEFINE(s_port_multiple);
static const struct pbl_gpio_port s_port_multiple = PBL_GPIO_PORT_INIT(
    s_port_multiple, "port_multiple", nullptr, nullptr, &s_multiple_ops, 48U, nullptr);
PBL_DEVICE_REGISTER(s_port_multiple, &s_port_multiple.dev);

static const struct pbl_gpio_port_ops s_get_multiple_ops = {
  .configure = prv_configure,
  .get = prv_get_pin,
  .set = prv_set_pin,
  .get_multiple = prv_get_multiple,
};

PBL_DEVICE_STATE_DEFINE(s_port_get_multiple);
static const struct pbl_gpio_port s_port_get_multiple = PBL_GPIO_PORT_INIT(
    s_port_get_multiple, "port_get_multiple", nullptr, nullptr, &s_get_multiple_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_get_multiple, &s_port_get_multiple.dev);

PBL_DEVICE_STATE_DEFINE(s_port_single);
static const struct pbl_gpio_port s_port_single =
    PBL_GPIO_PORT_INIT(s_port_single, "port_single", nullptr, nullptr, &s_single_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_single, &s_port_single.dev);

PBL_DEVICE_STATE_DEFINE(s_port_noirq);
static const struct pbl_gpio_port s_port_noirq =
    PBL_GPIO_PORT_INIT(s_port_noirq, "port_noirq", nullptr, nullptr, &s_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_noirq, &s_port_noirq.dev);

// Devices are initialized once: what the hogs did is kept across tests
static uint32_t s_hog_flags[8];
static uint8_t s_hog_calls;
static uint8_t s_hog_calls_at_init;
static bool s_hog_init_called;

static int prv_hog_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  s_hog_flags[pin] = flags;
  s_hog_calls++;
  return 0;
}

static const struct pbl_gpio_port_ops s_hog_ops = {
  .configure = prv_hog_configure,
  .get = prv_get,
  .set = prv_set,
};

static int prv_hog_init(const struct pbl_device *dev) {
  s_hog_init_called = true;
  s_hog_calls_at_init = s_hog_calls;
  return 0;
}

static int prv_failing_init(const struct pbl_device *dev) {
  return -EIO;
}

PBL_DEVICE_STATE_DEFINE(s_port_hogs);
static const struct pbl_gpio_port s_port_hogs =
    PBL_GPIO_PORT_INIT(s_port_hogs, "port_hogs", prv_hog_init, nullptr, &s_hog_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_hogs, &s_port_hogs.dev);
PBL_GPIO_HOG_DEFINE(s_port_hogs, 0, 1, 0x1, PBL_GPIO_OUTPUT_ACTIVE);
PBL_GPIO_HOG_DEFINE(s_port_hogs, 1, 2, 0x0, PBL_GPIO_OUTPUT_INACTIVE);
PBL_GPIO_HOG_DEFINE(s_port_hogs, 2, 3, 0x11, PBL_GPIO_INPUT);

PBL_DEVICE_STATE_DEFINE(s_port_hogs_noinit);
static const struct pbl_gpio_port s_port_hogs_noinit = PBL_GPIO_PORT_INIT(
    s_port_hogs_noinit, "port_hogs_noinit", nullptr, nullptr, &s_hog_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_hogs_noinit, &s_port_hogs_noinit.dev);
PBL_GPIO_HOG_DEFINE(s_port_hogs_noinit, 0, 7, 0x0, PBL_GPIO_OUTPUT_ACTIVE);

PBL_DEVICE_STATE_DEFINE(s_port_bad_hog);
static const struct pbl_gpio_port s_port_bad_hog =
    PBL_GPIO_PORT_INIT(s_port_bad_hog, "port_bad_hog", nullptr, nullptr, &s_hog_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_bad_hog, &s_port_bad_hog.dev);
PBL_GPIO_HOG_DEFINE(s_port_bad_hog, 0, 8, 0x0, PBL_GPIO_INPUT);

PBL_DEVICE_STATE_DEFINE(s_port_bad_init);
static const struct pbl_gpio_port s_port_bad_init = PBL_GPIO_PORT_INIT(
    s_port_bad_init, "port_bad_init", prv_failing_init, nullptr, &s_hog_ops, 8U, nullptr);
PBL_DEVICE_REGISTER(s_port_bad_init, &s_port_bad_init.dev);
PBL_GPIO_HOG_DEFINE(s_port_bad_init, 0, 6, 0x0, PBL_GPIO_INPUT);

void test_gpio__initialize(void) {
  s_flags = 0U;
  s_level = false;
  cl_assert_equal_i(pbl_device_init(&s_port.dev), 0);
  cl_assert_equal_i(pbl_device_init(&s_port_noirq.dev), 0);
  cl_assert_equal_i(pbl_device_init(&s_port_hogs.dev), 0);
  cl_assert_equal_i(pbl_device_init(&s_port_hogs_noinit.dev), 0);
}

void test_gpio__hogs_configured_at_init(void) {
  cl_assert_equal_i(s_hog_flags[1], PBL_GPIO_ACTIVE_LOW | PBL_GPIO_OUTPUT_LOW);
  cl_assert_equal_i(s_hog_flags[2], PBL_GPIO_OUTPUT_LOW);
  cl_assert_equal_i(s_hog_flags[3], PBL_GPIO_ACTIVE_LOW | PBL_GPIO_PULL_UP | PBL_GPIO_INPUT);
}

void test_gpio__hogs_follow_driver_init(void) {
  cl_assert(s_hog_init_called);
  cl_assert_equal_i(s_hog_calls_at_init, 0);
}

void test_gpio__hogs_without_driver_init(void) {
  cl_assert_equal_i(s_hog_flags[7], PBL_GPIO_OUTPUT_HIGH);
}

void test_gpio__hogs_of_the_port_only(void) {
  // The table also has the hogs of the ports that fail
  cl_assert_equal_i(s_hog_calls, 4);
}

void test_gpio__failing_hog_fails_init(void) {
  cl_assert_equal_i(pbl_device_init(&s_port_bad_hog.dev), -EINVAL);
  cl_assert(!pbl_device_is_ready(&s_port_bad_hog.dev));
}

void test_gpio__failing_driver_init_skips_hogs(void) {
  cl_assert_equal_i(pbl_device_init(&s_port_bad_init.dev), -EIO);
  cl_assert_equal_i(s_hog_flags[6], 0U);
}

void test_gpio__configure_pin_range(void) {
  const struct pbl_gpio last = PBL_GPIO(&s_port, 7, 0);
  const struct pbl_gpio beyond = PBL_GPIO(&s_port, 8, 0);

  cl_assert_equal_i(pbl_gpio_configure(&last, PBL_GPIO_INPUT), 0);
  cl_assert_equal_i(pbl_gpio_configure(&beyond, PBL_GPIO_INPUT), -EINVAL);
}

void test_gpio__configure_logical_init(void) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 2, PBL_GPIO_ACTIVE_LOW);

  cl_assert_equal_i(pbl_gpio_configure(&gpio, PBL_GPIO_OUTPUT_ACTIVE), 0);
  cl_assert_equal_i(s_flags, PBL_GPIO_ACTIVE_LOW | PBL_GPIO_OUTPUT | PBL_GPIO_OUTPUT_INIT_LOW);
}

void test_gpio__configure_disconnected(void) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 3, PBL_GPIO_PULL_DOWN);

  s_flags = PBL_GPIO_INPUT;
  cl_assert_equal_i(pbl_gpio_configure(&gpio, PBL_GPIO_DISCONNECTED), 0);
  cl_assert_equal_i(s_flags, PBL_GPIO_PULL_DOWN);
}

void test_gpio__logical_levels(void) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 2, PBL_GPIO_ACTIVE_LOW);

  cl_assert_equal_i(pbl_gpio_set(&gpio, true), 0);
  cl_assert(!s_level);
  cl_assert_equal_i(pbl_gpio_get(&gpio), 1);
  cl_assert_equal_i(pbl_gpio_get_raw(&gpio), 0);
}

void test_gpio__to_irq(void) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 5, PBL_GPIO_ACTIVE_LOW);
  struct pbl_irq_spec spec;

  cl_assert_equal_i(pbl_gpio_to_irq(&gpio, PBL_IRQ_TYPE_EDGE_FALLING, &spec), 0);
  cl_assert_equal_p(spec.intc, &s_intc);
  cl_assert_equal_i(spec.hwirq, 5);
  cl_assert_equal_i(spec.type, PBL_IRQ_TYPE_EDGE_FALLING);
}

void test_gpio__to_irq_unsupported(void) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port_noirq, 5, 0);
  struct pbl_irq_spec spec;

  cl_assert_equal_i(pbl_gpio_to_irq(&gpio, PBL_IRQ_TYPE_EDGE_RISING, &spec), -ENOTSUP);
}

void test_gpio__none_does_nothing(void) {
  const struct pbl_gpio gpio = PBL_GPIO_NONE;
  struct pbl_irq_spec spec;

  s_level = true;
  cl_assert(!pbl_gpio_is_connected(&gpio));
  cl_assert_equal_i(pbl_gpio_init(&gpio), 0);
  cl_assert(!pbl_gpio_can_sleep(&gpio));
  cl_assert_equal_i(pbl_gpio_configure(&gpio, PBL_GPIO_OUTPUT_ACTIVE), 0);
  cl_assert_equal_i(pbl_gpio_set(&gpio, false), 0);
  cl_assert_equal_i(pbl_gpio_set_raw(&gpio, false), 0);
  cl_assert_equal_i(pbl_gpio_get(&gpio), 0);
  cl_assert_equal_i(pbl_gpio_get_raw(&gpio), 0);
  cl_assert_equal_i(pbl_gpio_to_irq(&gpio, PBL_IRQ_TYPE_EDGE_RISING, &spec), -ENOTSUP);
  cl_assert_equal_i(s_flags, 0U);
  cl_assert(s_level);
}

void test_gpio__class(void) {
  cl_assert_equal_p(pbl_device_find(&pbl_gpio_port_class, "port_noirq"), &s_port_noirq.dev);
}

void test_gpio__array_in_one_call(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 5, 0),
    PBL_GPIO(&s_port_multiple, 1, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO(&s_port_multiple, 3, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1U << 7) | (1U << 5) | (1U << 1);
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get_raw(&array, &values), 0);
  cl_assert_equal_i(values, 0x3);
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x1);
  cl_assert_equal_i(s_get_mask, (1U << 5) | (1U << 1) | (1U << 3));

  s_bits = 0U;
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x4), 0);
  cl_assert_equal_i(s_bits, (1U << 3) | (1U << 1));
  cl_assert_equal_i(s_set_mask, (1U << 5) | (1U << 1) | (1U << 3));
  cl_assert_equal_i(s_multiple_calls, 3);
}

void test_gpio__array_in_order(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 4, 0),
    PBL_GPIO(&s_port_multiple, 5, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO(&s_port_multiple, 6, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1U << 7) | (1U << 6) | (1U << 2);
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x6);

  s_bits = 0xffU;
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), 0);
  cl_assert_equal_i(s_bits, 0xffU & ~(1U << 6));
}

void test_gpio__array_one_by_one(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_single, 2, 0),
    PBL_GPIO(&s_port_multiple, 0, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO_NONE,
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = 1U << 2;
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x3);

  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x6), 0);
  cl_assert_equal_i(s_bits, 0U);
  cl_assert_equal_i(s_multiple_calls, 0);
}

void test_gpio__array_upper_bank(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 40, 0),
    PBL_GPIO(&s_port_multiple, 41, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO(&s_port_multiple, 42, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1ULL << 42) | (1ULL << 10) | (1ULL << 9);
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x6);
  cl_assert_equal_i(s_bank, 1);
  cl_assert_equal_i(s_get_mask, 0x7U << 8);

  s_bits = 0U;
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), 0);
  cl_assert(s_bits == ((1ULL << 41) | (1ULL << 40)));
  cl_assert_equal_i(s_multiple_calls, 2);
}

void test_gpio__array_across_banks(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 31, 0),
    PBL_GPIO(&s_port_multiple, 32, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 2), 0);

  s_bits = 1ULL << 32;
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x2);

  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), 0);
  cl_assert(s_bits == (1ULL << 31));
  cl_assert_equal_i(s_multiple_calls, 0);
}

void test_gpio__array_full_bank(void) {
  struct pbl_gpio gpios[PBL_GPIO_ARRAY_MAX];
  struct pbl_gpio_array array;
  uint32_t values;

  for (uint8_t n = 0U; n < PBL_GPIO_ARRAY_MAX; n++) {
    gpios[n] = (struct pbl_gpio)PBL_GPIO(&s_port_multiple, n, 0);
  }

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, PBL_GPIO_ARRAY_MAX), 0);

  s_bits = (1ULL << 32) | 0x80000001U;
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert(values == 0x80000001U);
  cl_assert(s_get_mask == UINT32_MAX);

  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x40000002U), 0);
  cl_assert(s_bits == ((1ULL << 32) | 0x40000002U));
  cl_assert_equal_i(s_multiple_calls, 2);
}

void test_gpio__array_absent_pin(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 4, 0),
    PBL_GPIO_NONE,
    PBL_GPIO(&s_port_multiple, 6, PBL_GPIO_ACTIVE_LOW),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1U << 4) | (1U << 0);
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x5);
  cl_assert_equal_i(s_get_mask, (1U << 4) | (1U << 6));

  s_bits = 0U;
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x3), 0);
  cl_assert_equal_i(s_bits, (1U << 6) | (1U << 4));
  cl_assert_equal_i(s_multiple_calls, 2);
}

void test_gpio__array_get_only(void) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_get_multiple, 1, 0),
    PBL_GPIO(&s_port_get_multiple, 2, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, 2), 0);

  s_bits = 1U << 2;
  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0x2);
  cl_assert_equal_i(s_multiple_calls, 1);

  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), 0);
  cl_assert_equal_i(s_bits, 1U << 1);
  cl_assert_equal_i(s_multiple_calls, 1);
}

void test_gpio__array_error(void) {
  const struct pbl_gpio in_order[] = {
    PBL_GPIO(&s_port_multiple, 0, 0),
    PBL_GPIO(&s_port_multiple, 1, 0),
  };
  const struct pbl_gpio any[] = {
    PBL_GPIO(&s_port_multiple, 1, 0),
    PBL_GPIO(&s_port_multiple, 0, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values = 0xa5U;

  s_multiple_ret = -EIO;

  cl_assert_equal_i(pbl_gpio_array_init(&array, in_order, 2), 0);
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), -EIO);
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), -EIO);

  cl_assert_equal_i(pbl_gpio_array_init(&array, any, 2), 0);
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), -EIO);
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), -EIO);
  cl_assert_equal_i(values, 0xa5);

  s_multiple_ret = 0;
}

void test_gpio__array_empty(void) {
  struct pbl_gpio_array array;
  uint32_t values = 0xa5U;

  cl_assert_equal_i(pbl_gpio_array_init(&array, nullptr, 0), 0);

  s_multiple_calls = 0;
  cl_assert_equal_i(pbl_gpio_array_get(&array, &values), 0);
  cl_assert_equal_i(values, 0);
  cl_assert_equal_i(pbl_gpio_array_set(&array, 0x1), 0);
  cl_assert_equal_i(s_multiple_calls, 0);
}

void test_gpio__array_too_long(void) {
  struct pbl_gpio gpios[PBL_GPIO_ARRAY_MAX + 1U] = {0};
  struct pbl_gpio_array array;

  cl_assert_equal_i(pbl_gpio_array_init(&array, gpios, PBL_GPIO_ARRAY_MAX + 1U), -EINVAL);
}
