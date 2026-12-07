/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/device.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <clar.h>

struct test_dev {
  struct pbl_device dev;
  int res;
  char tag;
};

static char s_order[16];
static bool s_initializing_seen;

static int prv_init(const struct pbl_device *dev) {
  const struct test_dev *td = PBL_CONTAINER_OF(dev, const struct test_dev, dev);
  size_t n = strlen(s_order);

  s_order[n] = td->tag;
  s_order[n + 1] = '\0';
  s_initializing_seen = pbl_device_is_initializing(dev) && !pbl_device_is_ready(dev);

  return td->res;
}

#define TEST_DEV(sym, _tag, _init, _parent)            \
  PBL_DEVICE_STATE_DEFINE(sym);                        \
  static struct test_dev sym = {                       \
    .dev = PBL_DEVICE_INIT(sym, #sym, _init, _parent), \
    .tag = _tag,                                       \
  }

#define TEST_DEV_REGISTERED(sym, _tag, _init, _parent) \
  TEST_DEV(sym, _tag, _init, _parent);                 \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

// gpio <- i2c <- pmic <- mfd (MFD bringing its child up), sensor on i2c using gpio, absent on i2c
static struct test_dev s_gpio, s_i2c, s_pmic, s_mfd;

static int prv_mfd_init(const struct pbl_device *dev) {
  int res = prv_init(dev);

  return (res != 0) ? res : pbl_device_init_children(dev);
}

TEST_DEV_REGISTERED(s_sensor, 's', prv_init, &s_i2c.dev);
PBL_DEVICE_DEPENDS(s_sensor, &s_sensor.dev, &s_gpio.dev);
TEST_DEV_REGISTERED(s_gpio, 'g', prv_init, nullptr);
TEST_DEV_REGISTERED(s_pmic, 'p', prv_init, &s_i2c.dev);
PBL_DEVICE_EARLY(s_pmic, &s_pmic.dev);
TEST_DEV_REGISTERED(s_i2c, 'i', prv_init, nullptr);
PBL_DEVICE_DEPENDS(s_i2c, &s_i2c.dev, &s_gpio.dev);
TEST_DEV_REGISTERED(s_mfd_child, 'c', prv_init, &s_mfd.dev);
TEST_DEV_REGISTERED(s_mfd, 'm', prv_mfd_init, &s_pmic.dev);
TEST_DEV_REGISTERED(s_absent, 'a', prv_init, &s_i2c.dev);
TEST_DEV_REGISTERED(s_noinit, 'n', nullptr, nullptr);

// a <-> b, not registered
TEST_DEV(s_cycle_a, 'x', prv_init, nullptr);
TEST_DEV(s_cycle_b, 'y', prv_init, nullptr);
PBL_DEVICE_DEPENDS(s_cycle_a, &s_cycle_a.dev, &s_cycle_b.dev);
PBL_DEVICE_DEPENDS(s_cycle_b, &s_cycle_b.dev, &s_cycle_a.dev);

// child <-> dep, with the child brought up by its parent, not registered
static struct test_dev s_cycle_child;

static int prv_cycle_parent_init(const struct pbl_device *dev) {
  return pbl_device_init(&s_cycle_child.dev);
}

TEST_DEV(s_cycle_parent, 'P', prv_cycle_parent_init, nullptr);
TEST_DEV(s_cycle_child, 'C', prv_init, &s_cycle_parent.dev);
TEST_DEV(s_cycle_dep, 'D', prv_init, nullptr);
PBL_DEVICE_DEPENDS(s_cycle_child, &s_cycle_child.dev, &s_cycle_dep.dev);
PBL_DEVICE_DEPENDS(s_cycle_dep, &s_cycle_dep.dev, &s_cycle_child.dev);

// listed needs gpio and absent's sibling pmic without naming them in its definition
TEST_DEV(s_listed, 'l', prv_init, nullptr);
PBL_DEVICE_DEPENDS(s_listed, &s_listed.dev, &s_gpio.dev, &s_pmic.dev);

// Two registered devices of a class and an unregistered one
static PBL_DEVICE_CLASS_DEFINE(s_port_class, "port");
static PBL_DEVICE_CLASS_DEFINE(s_empty_class, "empty");

#define TEST_CLASS_DEV(sym, _name)                                             \
  PBL_DEVICE_STATE_DEFINE(sym);                                                \
  static struct test_dev sym = {                                               \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, nullptr, &s_port_class), \
  }

TEST_CLASS_DEV(s_port_a, "port_a");
PBL_DEVICE_REGISTER(s_port_a, &s_port_a.dev);
TEST_CLASS_DEV(s_port_b, "port_b");
PBL_DEVICE_REGISTER(s_port_b, &s_port_b.dev);
TEST_CLASS_DEV(s_port_unregistered, "port_c");

static struct test_dev *const s_all[] = {
  &s_sensor, &s_gpio,    &s_pmic,    &s_i2c,          &s_mfd_child,   &s_mfd,       &s_absent,
  &s_noinit, &s_cycle_a, &s_cycle_b, &s_cycle_parent, &s_cycle_child, &s_cycle_dep, &s_listed,
};

void test_device__initialize(void) {
  s_order[0] = '\0';
  s_initializing_seen = false;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_all); i++) {
    *s_all[i]->dev.state = (struct pbl_device_state){};
    s_all[i]->res = 0;
  }
  s_absent.res = -ENODEV;
}

void test_device__deps_first(void) {
  cl_assert_equal_i(pbl_device_init(&s_pmic.dev), 0);
  cl_assert_equal_s(s_order, "gip");
  cl_assert(pbl_device_is_ready(&s_gpio.dev));
  cl_assert(pbl_device_is_ready(&s_i2c.dev));
  cl_assert(pbl_device_is_ready(&s_pmic.dev));
  cl_assert(!pbl_device_is_ready(&s_sensor.dev));
}

void test_device__initializing_during_init(void) {
  cl_assert(!pbl_device_is_initializing(&s_gpio.dev));
  cl_assert_equal_i(pbl_device_init(&s_gpio.dev), 0);
  cl_assert(s_initializing_seen);
  cl_assert(!pbl_device_is_initializing(&s_gpio.dev));
}

void test_device__init_is_idempotent(void) {
  cl_assert_equal_i(pbl_device_init(&s_i2c.dev), 0);
  cl_assert_equal_i(pbl_device_init(&s_i2c.dev), 0);
  cl_assert_equal_i(pbl_device_init(&s_gpio.dev), 0);
  cl_assert_equal_s(s_order, "gi");
}

void test_device__init_all(void) {
  cl_assert_equal_i(pbl_device_init_all(), 1);
  cl_assert_equal_i(strlen(s_order), 7);
  cl_assert(strchr(s_order, 'g') < strchr(s_order, 'i'));
  cl_assert(strchr(s_order, 'i') < strchr(s_order, 's'));
  cl_assert(strchr(s_order, 'i') < strchr(s_order, 'p'));
  cl_assert(strchr(s_order, 'p') < strchr(s_order, 'm'));
  cl_assert(strchr(s_order, 'm') < strchr(s_order, 'c'));
  cl_assert(strchr(s_order, 'a') != nullptr);
  cl_assert(pbl_device_is_ready(&s_noinit.dev));
  cl_assert(!pbl_device_is_ready(&s_absent.dev));
  cl_assert(!pbl_device_is_ready(&s_cycle_a.dev));
}

void test_device__init_early(void) {
  cl_assert_equal_i(pbl_device_init_early(), 0);
  cl_assert_equal_s(s_order, "gip");
  cl_assert(pbl_device_is_ready(&s_pmic.dev));
  cl_assert(!pbl_device_is_ready(&s_mfd.dev));
  cl_assert_equal_i(pbl_device_init_all(), 1);
  cl_assert_equal_i(strlen(s_order), 7);
}

void test_device__parent_inits_children(void) {
  cl_assert_equal_i(pbl_device_init(&s_mfd.dev), 0);
  cl_assert_equal_s(s_order, "gipmc");
  cl_assert(pbl_device_is_ready(&s_mfd_child.dev));
}

void test_device__child_pulls_parent(void) {
  cl_assert_equal_i(pbl_device_init(&s_mfd_child.dev), 0);
  cl_assert_equal_s(s_order, "gipmc");
  cl_assert(pbl_device_is_ready(&s_mfd.dev));
}

void test_device__failed_parent_fails_children(void) {
  s_pmic.res = -EIO;
  cl_assert_equal_i(pbl_device_init(&s_mfd_child.dev), -ENODEV);
  cl_assert_equal_i(pbl_device_init(&s_mfd.dev), -ENODEV);
  cl_assert_equal_i(pbl_device_init(&s_pmic.dev), -EIO);
  cl_assert_equal_s(s_order, "gip");
}

void test_device__failed_dep_fails_dependents(void) {
  s_gpio.res = -EIO;
  cl_assert_equal_i(pbl_device_init(&s_sensor.dev), -ENODEV);
  cl_assert_equal_i(pbl_device_init(&s_i2c.dev), -ENODEV);
  cl_assert_equal_s(s_order, "g");
}

void test_device__listed_deps_first(void) {
  cl_assert_equal_i(pbl_device_init(&s_listed.dev), 0);
  cl_assert_equal_s(s_order, "gipl");
}

void test_device__failed_listed_dep_fails_dependents(void) {
  s_pmic.res = -EIO;
  cl_assert_equal_i(pbl_device_init(&s_listed.dev), -ENODEV);
  cl_assert_equal_s(s_order, "gip");
  cl_assert(!pbl_device_is_ready(&s_listed.dev));
}

void test_device__absent(void) {
  cl_assert_equal_i(pbl_device_init(&s_absent.dev), -ENODEV);
  cl_assert_equal_s(s_order, "gia");
  cl_assert(!pbl_device_is_ready(&s_absent.dev));
  cl_assert(pbl_device_is_ready(&s_i2c.dev));
}

void test_device__cycle_asserts(void) {
  cl_assert_panic(pbl_device_init(&s_cycle_a.dev));
}

void test_device__cycle_under_initializing_parent_asserts(void) {
  cl_assert_panic(pbl_device_init(&s_cycle_parent.dev));
}

void test_device__class_foreach(void) {
  const struct pbl_device *dev;
  int count = 0;
  bool a = false, b = false;

  PBL_DEVICE_CLASS_FOREACH(&s_port_class, dev) {
    cl_assert_equal_p(dev->cls, &s_port_class);
    a |= (dev == &s_port_a.dev);
    b |= (dev == &s_port_b.dev);
    count++;
  }

  cl_assert_equal_i(count, 2);
  cl_assert(a && b);

  PBL_DEVICE_CLASS_FOREACH(&s_empty_class, dev) {
    cl_fail("empty class has a device");
  }
}

void test_device__find(void) {
  cl_assert_equal_p(pbl_device_find(&s_port_class, "port_b"), &s_port_b.dev);
  cl_assert_equal_p(pbl_device_find(&s_port_class, "port_c"), nullptr);
  cl_assert_equal_p(pbl_device_find(&s_port_class, "s_gpio"), nullptr);
  cl_assert_equal_p(pbl_device_find(&s_empty_class, "port_a"), nullptr);
  cl_assert_equal_p(s_port_unregistered.dev.cls, &s_port_class);
}
