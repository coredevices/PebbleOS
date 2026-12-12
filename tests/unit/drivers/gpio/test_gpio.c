/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/intc/driver.h>

#include <pbl_test.h>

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

PBL_TEST_SETUP(gpio) {
  s_flags = 0U;
  s_level = false;
  pbl_test_assert_eq(pbl_device_init(&s_port.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_port_noirq.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_port_hogs.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_port_hogs_noinit.dev), 0);
}

PBL_TEST(gpio, hogs_configured_at_init) {
  pbl_test_assert_eq(s_hog_flags[1], PBL_GPIO_ACTIVE_LOW | PBL_GPIO_OUTPUT_LOW);
  pbl_test_assert_eq(s_hog_flags[2], PBL_GPIO_OUTPUT_LOW);
  pbl_test_assert_eq(s_hog_flags[3], PBL_GPIO_ACTIVE_LOW | PBL_GPIO_PULL_UP | PBL_GPIO_INPUT);
}

PBL_TEST(gpio, hogs_follow_driver_init) {
  pbl_test_assert(s_hog_init_called);
  pbl_test_assert_eq(s_hog_calls_at_init, 0);
}

PBL_TEST(gpio, hogs_without_driver_init) {
  pbl_test_assert_eq(s_hog_flags[7], PBL_GPIO_OUTPUT_HIGH);
}

PBL_TEST(gpio, hogs_of_the_port_only) {
  // The table also has the hogs of the ports that fail
  pbl_test_assert_eq(s_hog_calls, 4);
}

PBL_TEST(gpio, failing_hog_fails_init) {
  pbl_test_assert_eq(pbl_device_init(&s_port_bad_hog.dev), -EINVAL);
  pbl_test_assert(!pbl_device_is_ready(&s_port_bad_hog.dev));
}

PBL_TEST(gpio, failing_driver_init_skips_hogs) {
  pbl_test_assert_eq(pbl_device_init(&s_port_bad_init.dev), -EIO);
  pbl_test_assert_eq(s_hog_flags[6], 0U);
}

PBL_TEST(gpio, configure_pin_range) {
  const struct pbl_gpio last = PBL_GPIO(&s_port, 7, 0);
  const struct pbl_gpio beyond = PBL_GPIO(&s_port, 8, 0);

  pbl_test_assert_eq(pbl_gpio_configure(&last, PBL_GPIO_INPUT), 0);
  pbl_test_assert_eq(pbl_gpio_configure(&beyond, PBL_GPIO_INPUT), -EINVAL);
}

PBL_TEST(gpio, configure_logical_init) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 2, PBL_GPIO_ACTIVE_LOW);

  pbl_test_assert_eq(pbl_gpio_configure(&gpio, PBL_GPIO_OUTPUT_ACTIVE), 0);
  pbl_test_assert_eq(s_flags, PBL_GPIO_ACTIVE_LOW | PBL_GPIO_OUTPUT | PBL_GPIO_OUTPUT_INIT_LOW);
}

PBL_TEST(gpio, configure_disconnected) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 3, PBL_GPIO_PULL_DOWN);

  s_flags = PBL_GPIO_INPUT;
  pbl_test_assert_eq(pbl_gpio_configure(&gpio, PBL_GPIO_DISCONNECTED), 0);
  pbl_test_assert_eq(s_flags, PBL_GPIO_PULL_DOWN);
}

PBL_TEST(gpio, logical_levels) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 2, PBL_GPIO_ACTIVE_LOW);

  pbl_test_assert_eq(pbl_gpio_set(&gpio, true), 0);
  pbl_test_assert(!s_level);
  pbl_test_assert_eq(pbl_gpio_get(&gpio), 1);
  pbl_test_assert_eq(pbl_gpio_get_raw(&gpio), 0);
}

PBL_TEST(gpio, to_irq) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port, 5, PBL_GPIO_ACTIVE_LOW);
  struct pbl_irq_spec spec;

  pbl_test_assert_eq(pbl_gpio_to_irq(&gpio, PBL_IRQ_TYPE_EDGE_FALLING, &spec), 0);
  pbl_test_assert_ptr_eq(spec.intc, &s_intc);
  pbl_test_assert_eq(spec.hwirq, 5);
  pbl_test_assert_eq(spec.type, PBL_IRQ_TYPE_EDGE_FALLING);
}

PBL_TEST(gpio, to_irq_unsupported) {
  const struct pbl_gpio gpio = PBL_GPIO(&s_port_noirq, 5, 0);
  struct pbl_irq_spec spec;

  pbl_test_assert_eq(pbl_gpio_to_irq(&gpio, PBL_IRQ_TYPE_EDGE_RISING, &spec), -ENOTSUP);
}

PBL_TEST(gpio, none_does_nothing) {
  const struct pbl_gpio gpio = PBL_GPIO_NONE;
  struct pbl_irq_spec spec;

  s_level = true;
  pbl_test_assert(!pbl_gpio_is_connected(&gpio));
  pbl_test_assert_eq(pbl_gpio_init(&gpio), 0);
  pbl_test_assert(!pbl_gpio_can_sleep(&gpio));
  pbl_test_assert_eq(pbl_gpio_configure(&gpio, PBL_GPIO_OUTPUT_ACTIVE), 0);
  pbl_test_assert_eq(pbl_gpio_set(&gpio, false), 0);
  pbl_test_assert_eq(pbl_gpio_set_raw(&gpio, false), 0);
  pbl_test_assert_eq(pbl_gpio_get(&gpio), 0);
  pbl_test_assert_eq(pbl_gpio_get_raw(&gpio), 0);
  pbl_test_assert_eq(pbl_gpio_to_irq(&gpio, PBL_IRQ_TYPE_EDGE_RISING, &spec), -ENOTSUP);
  pbl_test_assert_eq(s_flags, 0U);
  pbl_test_assert(s_level);
}

PBL_TEST(gpio, class) {
  pbl_test_assert_ptr_eq(pbl_device_find(&pbl_gpio_port_class, "port_noirq"), &s_port_noirq.dev);
}

PBL_TEST(gpio, array_in_one_call) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 5, 0),
    PBL_GPIO(&s_port_multiple, 1, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO(&s_port_multiple, 3, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1U << 7) | (1U << 5) | (1U << 1);
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get_raw(&array, &values), 0);
  pbl_test_assert_eq(values, 0x3);
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x1);
  pbl_test_assert_eq(s_get_mask, (1U << 5) | (1U << 1) | (1U << 3));

  s_bits = 0U;
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x4), 0);
  pbl_test_assert_eq(s_bits, (1U << 3) | (1U << 1));
  pbl_test_assert_eq(s_set_mask, (1U << 5) | (1U << 1) | (1U << 3));
  pbl_test_assert_eq(s_multiple_calls, 3);
}

PBL_TEST(gpio, array_in_order) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 4, 0),
    PBL_GPIO(&s_port_multiple, 5, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO(&s_port_multiple, 6, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1U << 7) | (1U << 6) | (1U << 2);
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x6);

  s_bits = 0xffU;
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), 0);
  pbl_test_assert_eq(s_bits, 0xffU & ~(1U << 6));
}

PBL_TEST(gpio, array_one_by_one) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_single, 2, 0),
    PBL_GPIO(&s_port_multiple, 0, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO_NONE,
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = 1U << 2;
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x3);

  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x6), 0);
  pbl_test_assert_eq(s_bits, 0U);
  pbl_test_assert_eq(s_multiple_calls, 0);
}

PBL_TEST(gpio, array_upper_bank) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 40, 0),
    PBL_GPIO(&s_port_multiple, 41, PBL_GPIO_ACTIVE_LOW),
    PBL_GPIO(&s_port_multiple, 42, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1ULL << 42) | (1ULL << 10) | (1ULL << 9);
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x6);
  pbl_test_assert_eq(s_bank, 1);
  pbl_test_assert_eq(s_get_mask, 0x7U << 8);

  s_bits = 0U;
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), 0);
  pbl_test_assert(s_bits == ((1ULL << 41) | (1ULL << 40)));
  pbl_test_assert_eq(s_multiple_calls, 2);
}

PBL_TEST(gpio, array_across_banks) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 31, 0),
    PBL_GPIO(&s_port_multiple, 32, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 2), 0);

  s_bits = 1ULL << 32;
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x2);

  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), 0);
  pbl_test_assert(s_bits == (1ULL << 31));
  pbl_test_assert_eq(s_multiple_calls, 0);
}

PBL_TEST(gpio, array_full_bank) {
  struct pbl_gpio gpios[PBL_GPIO_ARRAY_MAX];
  struct pbl_gpio_array array;
  uint32_t values;

  for (uint8_t n = 0U; n < PBL_GPIO_ARRAY_MAX; n++) {
    gpios[n] = (struct pbl_gpio)PBL_GPIO(&s_port_multiple, n, 0);
  }

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, PBL_GPIO_ARRAY_MAX), 0);

  s_bits = (1ULL << 32) | 0x80000001U;
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert(values == 0x80000001U);
  pbl_test_assert(s_get_mask == UINT32_MAX);

  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x40000002U), 0);
  pbl_test_assert(s_bits == ((1ULL << 32) | 0x40000002U));
  pbl_test_assert_eq(s_multiple_calls, 2);
}

PBL_TEST(gpio, array_absent_pin) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_multiple, 4, 0),
    PBL_GPIO_NONE,
    PBL_GPIO(&s_port_multiple, 6, PBL_GPIO_ACTIVE_LOW),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 3), 0);

  s_bits = (1U << 4) | (1U << 0);
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x5);
  pbl_test_assert_eq(s_get_mask, (1U << 4) | (1U << 6));

  s_bits = 0U;
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x3), 0);
  pbl_test_assert_eq(s_bits, (1U << 6) | (1U << 4));
  pbl_test_assert_eq(s_multiple_calls, 2);
}

PBL_TEST(gpio, array_get_only) {
  const struct pbl_gpio gpios[] = {
    PBL_GPIO(&s_port_get_multiple, 1, 0),
    PBL_GPIO(&s_port_get_multiple, 2, 0),
  };
  struct pbl_gpio_array array;
  uint32_t values;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, 2), 0);

  s_bits = 1U << 2;
  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0x2);
  pbl_test_assert_eq(s_multiple_calls, 1);

  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), 0);
  pbl_test_assert_eq(s_bits, 1U << 1);
  pbl_test_assert_eq(s_multiple_calls, 1);
}

PBL_TEST(gpio, array_error) {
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

  pbl_test_assert_eq(pbl_gpio_array_init(&array, in_order, 2), 0);
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), -EIO);
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), -EIO);

  pbl_test_assert_eq(pbl_gpio_array_init(&array, any, 2), 0);
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), -EIO);
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), -EIO);
  pbl_test_assert_eq(values, 0xa5);

  s_multiple_ret = 0;
}

PBL_TEST(gpio, array_empty) {
  struct pbl_gpio_array array;
  uint32_t values = 0xa5U;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, nullptr, 0), 0);

  s_multiple_calls = 0;
  pbl_test_assert_eq(pbl_gpio_array_get(&array, &values), 0);
  pbl_test_assert_eq(values, 0);
  pbl_test_assert_eq(pbl_gpio_array_set(&array, 0x1), 0);
  pbl_test_assert_eq(s_multiple_calls, 0);
}

PBL_TEST(gpio, array_too_long) {
  struct pbl_gpio gpios[PBL_GPIO_ARRAY_MAX + 1U] = {0};
  struct pbl_gpio_array array;

  pbl_test_assert_eq(pbl_gpio_array_init(&array, gpios, PBL_GPIO_ARRAY_MAX + 1U), -EINVAL);
}
