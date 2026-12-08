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
