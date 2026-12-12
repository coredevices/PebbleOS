/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/intc/driver.h>

#include <pbl_test.h>

static int s_lock_depth;
static uint32_t s_types[4];
static uint32_t s_unmasked;
static int s_configure_ret;
static int s_enable_calls;
static int s_disable_calls;
static uint32_t s_wake;
static uint32_t s_wake_type;
static uint32_t s_freed;
static int s_handler_calls;
static void *s_handler_arg;

void pbl_irq_lock(void) {
  s_lock_depth++;
}

void pbl_irq_unlock(void) {
  s_lock_depth--;
}

static int prv_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  pbl_test_assert(s_lock_depth > 0);
  pbl_test_assert((s_unmasked & (1U << hwirq)) == 0U);
  if (s_configure_ret == 0) {
    s_types[hwirq] = type;
  }
  return s_configure_ret;
}

static int prv_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  pbl_test_assert(s_lock_depth > 0);
  s_enable_calls++;
  s_unmasked |= 1U << hwirq;
  return 0;
}

static int prv_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  pbl_test_assert(s_lock_depth > 0);
  s_disable_calls++;
  s_unmasked &= ~(1U << hwirq);
  return 0;
}

static int prv_set_wake(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  pbl_test_assert(s_lock_depth > 0);
  s_wake_type = type;
  if (type != 0U) {
    s_wake |= 1U << hwirq;
  } else {
    s_wake &= ~(1U << hwirq);
  }
  return 0;
}

static void prv_free(const struct pbl_intc *intc, uint32_t hwirq) {
  pbl_test_assert(s_lock_depth > 0);
  // Released after being masked
  pbl_test_assert((s_unmasked & (1U << hwirq)) == 0U);
  s_freed |= 1U << hwirq;
}

static const struct pbl_intc_ops s_ops = {
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_wake = prv_set_wake,
  .free = prv_free,
};

static const struct pbl_intc_ops s_ops_no_wake = {
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
};

PBL_INTC_STATE_DEFINE(s_intc, 4);
static const struct pbl_intc s_intc = PBL_INTC_INIT(s_intc, "intc", nullptr, nullptr, &s_ops);
PBL_DEVICE_REGISTER(s_intc, &s_intc.dev);

PBL_INTC_STATE_DEFINE(s_intc_no_wake, 4);
static const struct pbl_intc s_intc_no_wake =
    PBL_INTC_INIT(s_intc_no_wake, "intc_no_wake", nullptr, nullptr, &s_ops_no_wake);
PBL_DEVICE_REGISTER(s_intc_no_wake, &s_intc_no_wake.dev);

// Two controllers sharing their lines, a line one of them takes being busy for the other
static struct pbl_intc_line s_shared_lines[4];
static uint32_t s_shared_enabled[1];
static const struct pbl_intc *s_shared_owners[4];

PBL_DEVICE_STATE_DEFINE(s_intc_a);
static const struct pbl_intc s_intc_a =
    PBL_INTC_INIT_LINES(s_intc_a, "intc_a", nullptr, nullptr, &s_ops, s_shared_lines,
                        s_shared_enabled, s_shared_owners);
PBL_DEVICE_REGISTER(s_intc_a, &s_intc_a.dev);

PBL_DEVICE_STATE_DEFINE(s_intc_b);
static const struct pbl_intc s_intc_b =
    PBL_INTC_INIT_LINES(s_intc_b, "intc_b", nullptr, nullptr, &s_ops, s_shared_lines,
                        s_shared_enabled, s_shared_owners);
PBL_DEVICE_REGISTER(s_intc_b, &s_intc_b.dev);

// A controller of four lines with state for lines 1 and 3 alone
static struct pbl_intc_line s_slot_lines[2];
static uint32_t s_slot_enabled[1];
static const uint8_t s_slot_map[] = {PBL_INTC_NO_SLOT, 0, PBL_INTC_NO_SLOT, 1};

PBL_DEVICE_STATE_DEFINE(s_intc_slots);
static const struct pbl_intc s_intc_slots = PBL_INTC_INIT_SLOTS(
    s_intc_slots, "intc_slots", nullptr, nullptr, &s_ops, s_slot_lines, s_slot_enabled, s_slot_map);
PBL_DEVICE_REGISTER(s_intc_slots, &s_intc_slots.dev);

static const struct pbl_irq_spec s_line1 = PBL_IRQ_SPEC(&s_intc, 1, PBL_IRQ_TYPE_EDGE_FALLING);
static const struct pbl_irq_spec s_line3 = PBL_IRQ_SPEC(&s_intc, 3, PBL_IRQ_TYPE_LEVEL_LOW);
static const struct pbl_irq_spec s_line_bad = PBL_IRQ_SPEC(&s_intc, 4, PBL_IRQ_TYPE_EDGE_RISING);

static void prv_handler(void *arg) {
  s_handler_calls++;
  s_handler_arg = arg;
}

PBL_TEST_SETUP(intc) {
  s_lock_depth = 0;
  memset(s_types, 0, sizeof(s_types));
  s_unmasked = 0U;
  s_configure_ret = 0;
  s_enable_calls = 0;
  s_disable_calls = 0;
  s_wake = 0U;
  s_wake_type = 0U;
  s_freed = 0U;
  s_handler_calls = 0;
  s_handler_arg = nullptr;
  memset(s_intc_intc_lines, 0, sizeof(s_intc_intc_lines));
  memset(s_intc_intc_enabled, 0, sizeof(s_intc_intc_enabled));
  pbl_test_assert_eq(pbl_device_init(&s_intc.dev), 0);
}

PBL_TEST(intc, num_irqs) {
  pbl_test_assert_eq(s_intc.num_irqs, 4);
}

PBL_TEST(intc, request) {
  int arg;

  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, &arg), 0);
  pbl_test_assert_eq(s_types[1], PBL_IRQ_TYPE_EDGE_FALLING);
  pbl_test_assert_eq(s_unmasked, 0x0);
  pbl_test_assert((s_intc.enabled[0] & (1U << 1)) == 0U);

  pbl_intc_dispatch(&s_intc, 1);
  pbl_test_assert_eq(s_handler_calls, 1);
  pbl_test_assert_ptr_eq(s_handler_arg, &arg);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, request_busy) {
  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), 0);
  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), -EBUSY);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, request_invalid) {
  const struct pbl_irq_spec no_type = PBL_IRQ_SPEC(&s_intc, 1, 0);
  const struct pbl_irq_spec mixed =
      PBL_IRQ_SPEC(&s_intc, 1, PBL_IRQ_TYPE_EDGE_RISING | PBL_IRQ_TYPE_LEVEL_HIGH);

  pbl_test_assert_eq(pbl_intc_request(&s_line_bad, prv_handler, nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_intc_request(&no_type, prv_handler, nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_intc_request(&mixed, prv_handler, nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_intc_request(&s_line1, nullptr, nullptr), -EINVAL);
}

PBL_TEST(intc, request_unsupported) {
  s_configure_ret = -ENOTSUP;
  pbl_test_assert_eq(pbl_intc_request(&s_line3, prv_handler, nullptr), -ENOTSUP);
  pbl_test_assert(s_intc.lines[3].handler == nullptr);

  s_configure_ret = 0;
  pbl_test_assert_eq(pbl_intc_request(&s_line3, prv_handler, nullptr), 0);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, enable_disable) {
  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), 0);
  pbl_test_assert_eq(pbl_intc_request(&s_line3, prv_handler, nullptr), 0);

  pbl_test_assert_eq(pbl_intc_enable(&s_line1), 0);
  pbl_test_assert_eq(pbl_intc_enable(&s_line1), 0);
  pbl_test_assert_eq(s_enable_calls, 1);
  pbl_test_assert_eq(s_unmasked, 0x2);

  pbl_test_assert_eq(pbl_intc_enable(&s_line3), 0);
  pbl_test_assert_eq(s_unmasked, 0xa);

  pbl_test_assert_eq(pbl_intc_disable(&s_line1), 0);
  pbl_test_assert_eq(pbl_intc_disable(&s_line1), 0);
  pbl_test_assert_eq(s_disable_calls, 1);
  pbl_test_assert_eq(s_unmasked, 0x8);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, not_requested) {
  pbl_test_assert_eq(pbl_intc_enable(&s_line1), -EINVAL);
  pbl_test_assert_eq(pbl_intc_disable(&s_line1), -EINVAL);
  pbl_test_assert_eq(pbl_intc_free(&s_line1), -EINVAL);
  pbl_test_assert_eq(pbl_intc_enable(&s_line_bad), -EINVAL);
  pbl_test_assert_eq(s_enable_calls, 0);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, free) {
  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), 0);
  pbl_test_assert_eq(pbl_intc_enable(&s_line1), 0);

  pbl_test_assert_eq(pbl_intc_free(&s_line1), 0);
  pbl_test_assert_eq(s_unmasked, 0x0);
  pbl_test_assert_eq(s_freed, 1U << 1);
  pbl_test_assert(s_intc.lines[1].handler == nullptr);

  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), 0);
  pbl_test_assert((s_intc.enabled[0] & (1U << 1)) == 0U);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, dispatch_spurious) {
  s_unmasked = 0x2;

  pbl_intc_dispatch(&s_intc, 1);
  pbl_test_assert_eq(s_handler_calls, 0);
  pbl_test_assert_eq(s_unmasked, 0x0);

  pbl_intc_dispatch(&s_intc, 4);
  pbl_test_assert_eq(s_disable_calls, 1);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, spec_connected) {
  const struct pbl_irq_spec none = {0};

  pbl_test_assert(pbl_irq_spec_is_connected(&s_line1));
  pbl_test_assert(!pbl_irq_spec_is_connected(&none));
}

PBL_TEST(intc, set_wake) {
  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), 0);

  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, PBL_IRQ_TYPE_LEVEL_LOW), 0);
  pbl_test_assert_eq(s_wake, 1U << 1);
  pbl_test_assert_eq(s_wake_type, PBL_IRQ_TYPE_LEVEL_LOW);
  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, PBL_IRQ_TYPE_LEVEL_HIGH), 0);
  pbl_test_assert_eq(s_wake_type, PBL_IRQ_TYPE_LEVEL_HIGH);
  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, PBL_IRQ_TYPE_EDGE_BOTH), 0);
  pbl_test_assert_eq(s_wake_type, PBL_IRQ_TYPE_EDGE_BOTH);
  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, 0U), 0);
  pbl_test_assert_eq(s_wake, 0U);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, set_wake_invalid_type) {
  pbl_test_assert_eq(pbl_intc_request(&s_line1, prv_handler, nullptr), 0);

  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, PBL_IRQ_TYPE_EDGE_RISING), -EINVAL);
  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, PBL_IRQ_TYPE_EDGE_FALLING), -EINVAL);
  pbl_test_assert_eq(pbl_intc_set_wake(&s_line1, PBL_IRQ_TYPE_LEVEL_HIGH | PBL_IRQ_TYPE_LEVEL_LOW),
                     -EINVAL);
  pbl_test_assert_eq(s_wake, 0U);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, set_wake_not_requested) {
  pbl_test_assert_eq(pbl_intc_set_wake(&s_line3, PBL_IRQ_TYPE_LEVEL_LOW), -EINVAL);
  pbl_test_assert_eq(s_wake, 0U);
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(intc, set_wake_unsupported) {
  const struct pbl_irq_spec line = PBL_IRQ_SPEC(&s_intc_no_wake, 1, PBL_IRQ_TYPE_EDGE_BOTH);

  pbl_test_assert_eq(pbl_device_init(&s_intc_no_wake.dev), 0);
  pbl_test_assert_eq(pbl_intc_request(&line, prv_handler, nullptr), 0);
  pbl_test_assert_eq(pbl_intc_set_wake(&line, PBL_IRQ_TYPE_EDGE_BOTH), -ENOTSUP);
}

PBL_TEST(intc, free_without_driver_release) {
  const struct pbl_irq_spec line = PBL_IRQ_SPEC(&s_intc_no_wake, 1, PBL_IRQ_TYPE_EDGE_FALLING);

  memset(s_intc_no_wake_intc_lines, 0, sizeof(s_intc_no_wake_intc_lines));
  pbl_test_assert_eq(pbl_device_init(&s_intc_no_wake.dev), 0);
  pbl_test_assert_eq(pbl_intc_request(&line, prv_handler, nullptr), 0);

  pbl_test_assert_eq(pbl_intc_free(&line), 0);
  pbl_test_assert_eq(s_freed, 0U);
  pbl_test_assert(s_intc_no_wake.lines[1].handler == nullptr);
}

PBL_TEST(intc, shared_lines) {
  static int s_arg_a;
  static int s_arg_b;

  const struct pbl_irq_spec line_a = PBL_IRQ_SPEC(&s_intc_a, 2, PBL_IRQ_TYPE_EDGE_RISING);
  const struct pbl_irq_spec line_b = PBL_IRQ_SPEC(&s_intc_b, 2, PBL_IRQ_TYPE_EDGE_RISING);
  const struct pbl_irq_spec other_b = PBL_IRQ_SPEC(&s_intc_b, 3, PBL_IRQ_TYPE_EDGE_RISING);

  pbl_test_assert_eq(s_intc_a.num_irqs, 4);
  pbl_test_assert_eq(pbl_device_init(&s_intc_a.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_intc_b.dev), 0);

  pbl_test_assert_eq(pbl_intc_request(&line_a, prv_handler, &s_arg_a), 0);
  pbl_test_assert_eq(pbl_intc_request(&line_b, prv_handler, &s_arg_b), -EBUSY);
  pbl_test_assert_eq(pbl_intc_request(&other_b, prv_handler, &s_arg_b), 0);

  // The line reaches the handler of the controller that took it, whichever dispatches it
  pbl_intc_dispatch(&s_intc_b, 2U);
  pbl_test_assert_eq(s_handler_calls, 1);
  pbl_test_assert(s_handler_arg == &s_arg_a);

  // The other controller cannot act on the line
  pbl_test_assert_eq(pbl_intc_enable(&line_b), -EINVAL);
  pbl_test_assert_eq(pbl_intc_disable(&line_b), -EINVAL);
  pbl_test_assert_eq(pbl_intc_free(&line_b), -EINVAL);
  pbl_test_assert_eq(pbl_intc_enable(&line_a), 0);
  pbl_intc_dispatch(&s_intc_a, 2U);
  pbl_test_assert_eq(s_handler_calls, 2);
  pbl_test_assert(s_handler_arg == &s_arg_a);

  pbl_test_assert_eq(pbl_intc_free(&line_a), 0);
  pbl_test_assert_eq(pbl_intc_request(&line_b, prv_handler, &s_arg_b), 0);
}

PBL_TEST(intc, slots) {
  static int s_arg;
  const struct pbl_irq_spec none = PBL_IRQ_SPEC(&s_intc_slots, 2, PBL_IRQ_TYPE_EDGE_RISING);
  const struct pbl_irq_spec line = PBL_IRQ_SPEC(&s_intc_slots, 3, PBL_IRQ_TYPE_EDGE_RISING);

  pbl_test_assert_eq(s_intc_slots.num_irqs, 4);
  pbl_test_assert_eq(pbl_device_init(&s_intc_slots.dev), 0);

  // A line without a slot cannot be requested, nor dispatched
  pbl_test_assert_eq(pbl_intc_request(&none, prv_handler, &s_arg), -EINVAL);
  pbl_test_assert(pbl_intc_line(&s_intc_slots, 2U) == nullptr);

  pbl_test_assert_eq(pbl_intc_request(&line, prv_handler, &s_arg), 0);
  pbl_test_assert(s_slot_lines[1].handler == prv_handler);
  pbl_test_assert_eq(pbl_intc_enable(&line), 0);
  pbl_test_assert((s_slot_enabled[0] & (1U << 3)) != 0U);

  pbl_intc_dispatch(&s_intc_slots, 3U);
  pbl_test_assert_eq(s_handler_calls, 1);
  pbl_test_assert(s_handler_arg == &s_arg);

  pbl_test_assert_eq(pbl_intc_disable(&line), 0);
  pbl_test_assert_eq(pbl_intc_free(&line), 0);
  pbl_test_assert(s_slot_lines[1].handler == nullptr);
}
