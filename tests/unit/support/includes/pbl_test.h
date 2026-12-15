/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/**
 * @defgroup pbl_test Unit tests
 *
 * A test binary holds one or more suites. A suite is a set of tests, run
 * in name order, with an optional setup run before each test and an
 * optional teardown run after it, even when the test failed.
 *
 * A failing assertion reports where it failed and ends the test. A failing
 * check reports it and lets the test go on.
 *
 * @{
 */

/** @cond INTERNAL_HIDDEN */

struct pbl_test__entry {
  const char *suite;
  const char *name;
  void (*fn)(void);
  struct pbl_test__entry *next;
};

enum pbl_test__kind {
  PBL_TEST__TEST,
  PBL_TEST__SETUP,
  PBL_TEST__TEARDOWN,
};

enum pbl_test__op {
  PBL_TEST__EQ,
  PBL_TEST__NE,
  PBL_TEST__LT,
  PBL_TEST__LE,
  PBL_TEST__GT,
  PBL_TEST__GE,
};

struct pbl_test__int {
  bool is_signed;
  intmax_t s;
  uintmax_t u;
};

void pbl_test__register(enum pbl_test__kind kind, struct pbl_test__entry *entry);

void pbl_test__fixture(void (**setup)(void), void (**teardown)(void));
void pbl_test__teardown(void (*teardown)(void));

[[gnu::format(printf, 4, 5)]] void pbl_test__fail(const char *file, int line, bool fatal,
                                                  const char *fmt, ...);

static inline struct pbl_test__int pbl_test__int_s(intmax_t v) {
  return (struct pbl_test__int){.is_signed = true, .s = v};
}

static inline struct pbl_test__int pbl_test__int_u(uintmax_t v) {
  return (struct pbl_test__int){.u = v};
}

/* Keeps the value's signedness, after the usual promotions. */
#define PBL_TEST__INT(v)              \
  _Generic((v) + 0,                   \
      int: pbl_test__int_s,           \
      long: pbl_test__int_s,          \
      long long: pbl_test__int_s,     \
      unsigned int: pbl_test__int_u,  \
      unsigned long: pbl_test__int_u, \
      unsigned long long: pbl_test__int_u)(v)

void pbl_test__assert_int(struct pbl_test__int a, struct pbl_test__int b, enum pbl_test__op op,
                          const char *a_str, const char *b_str, const char *file, int line);
void pbl_test__assert_within(struct pbl_test__int v, struct pbl_test__int min,
                             struct pbl_test__int max, const char *v_str, const char *file,
                             int line);
void pbl_test__assert_near(intmax_t a, intmax_t b, intmax_t tolerance, const char *a_str,
                           const char *b_str, const char *file, int line);
void pbl_test__assert_ptr_eq(const void *a, const void *b, const char *a_str, const char *b_str,
                             const char *file, int line);
void pbl_test__assert_str_eq(const char *a, const char *b, const char *a_str, const char *b_str,
                             const char *file, int line);
void pbl_test__assert_mem_eq(const void *a, const void *b, size_t len, const char *a_str,
                             const char *b_str, const char *file, int line);

void pbl_test__expect_panic(jmp_buf *jmp);

#define PBL_TEST__DEFINE(kind, suite, name, fn)                                      \
  static void fn(void);                                                              \
  static struct pbl_test__entry pbl_test__entry_##fn = {#suite, #name, fn, nullptr}; \
  [[gnu::constructor]] static void pbl_test__register_##fn(void) {                   \
    pbl_test__register(kind, &pbl_test__entry_##fn);                                 \
  }                                                                                  \
  static void fn(void)

/** @endcond */

/**
 * @brief Defines a test.
 *
 * The test is a function named test_<suite>__<name>.
 *
 * @param suite Suite the test belongs to.
 * @param name Test name, unique in the suite.
 */
#define PBL_TEST(suite, name) PBL_TEST__DEFINE(PBL_TEST__TEST, suite, name, test_##suite##__##name)

/**
 * @brief Defines what runs before each test of a suite.
 *
 * The setup is a function named test_<suite>__setup.
 *
 * @param suite Suite the setup belongs to.
 */
#define PBL_TEST_SETUP(suite) PBL_TEST__DEFINE(PBL_TEST__SETUP, suite, setup, test_##suite##__setup)

/**
 * @brief Defines what runs after each test of a suite.
 *
 * The teardown is a function named test_<suite>__teardown.
 *
 * @param suite Suite the teardown belongs to.
 */
#define PBL_TEST_TEARDOWN(suite) \
  PBL_TEST__DEFINE(PBL_TEST__TEARDOWN, suite, teardown, test_##suite##__teardown)

/**
 * @brief Fails the test.
 *
 * @param ... printf() format and arguments describing the failure.
 */
#define pbl_test_fail(...) pbl_test__fail(__FILE__, __LINE__, true, __VA_ARGS__)

/**
 * @brief Fails the test, at a location given by the caller.
 *
 * For assertion helpers, which report where they were called from.
 *
 * @param file File to report.
 * @param line Line to report.
 * @param ... printf() format and arguments describing the failure.
 */
#define pbl_test_fail_at(file, line, ...) pbl_test__fail(file, line, true, __VA_ARGS__)

/**
 * @brief Asserts that a condition holds.
 *
 * @param cond Condition.
 */
#define pbl_test_assert(cond)                                         \
  do {                                                                \
    if (!(cond)) {                                                    \
      pbl_test__fail(__FILE__, __LINE__, true, "%s is false", #cond); \
    }                                                                 \
  } while (0)

/**
 * @brief Asserts that a condition holds, describing the failure.
 *
 * @param cond Condition.
 * @param ... printf() format and arguments describing the failure.
 */
#define pbl_test_assert_msg(cond, ...)                       \
  do {                                                       \
    if (!(cond)) {                                           \
      pbl_test__fail(__FILE__, __LINE__, true, __VA_ARGS__); \
    }                                                        \
  } while (0)

/**
 * @brief Checks that a condition holds, going on with the test if not.
 *
 * @param cond Condition.
 */
#define pbl_test_check(cond)                                           \
  do {                                                                 \
    if (!(cond)) {                                                     \
      pbl_test__fail(__FILE__, __LINE__, false, "%s is false", #cond); \
    }                                                                  \
  } while (0)

/**
 * @brief Checks that a condition holds, describing the failure, going on
 * with the test if not.
 *
 * @param cond Condition.
 * @param ... printf() format and arguments describing the failure.
 */
#define pbl_test_check_msg(cond, ...)                         \
  do {                                                        \
    if (!(cond)) {                                            \
      pbl_test__fail(__FILE__, __LINE__, false, __VA_ARGS__); \
    }                                                         \
  } while (0)

/**
 * @brief Asserts that a call succeeded, i.e. returned 0 or more.
 *
 * @param expr Call.
 */
#define pbl_test_assert_ok(expr)                                                          \
  do {                                                                                    \
    const long long pbl_test__ret = (expr);                                               \
    if (pbl_test__ret < 0) {                                                              \
      pbl_test__fail(__FILE__, __LINE__, true, "%s returned %lld", #expr, pbl_test__ret); \
    }                                                                                     \
  } while (0)

#define PBL_TEST__ASSERT_INT(a, b, op, a_str, b_str) \
  pbl_test__assert_int(PBL_TEST__INT(a), PBL_TEST__INT(b), op, a_str, b_str, __FILE__, __LINE__)

/**
 * @brief Asserts that two integers are equal.
 *
 * Integers compare by value, whatever their types.
 */
#define pbl_test_assert_eq(a, b) PBL_TEST__ASSERT_INT(a, b, PBL_TEST__EQ, #a, #b)
/** @brief Asserts that two integers differ. */
#define pbl_test_assert_ne(a, b) PBL_TEST__ASSERT_INT(a, b, PBL_TEST__NE, #a, #b)
/** @brief Asserts that an integer is less than another. */
#define pbl_test_assert_lt(a, b) PBL_TEST__ASSERT_INT(a, b, PBL_TEST__LT, #a, #b)
/** @brief Asserts that an integer is less than or equal to another. */
#define pbl_test_assert_le(a, b) PBL_TEST__ASSERT_INT(a, b, PBL_TEST__LE, #a, #b)
/** @brief Asserts that an integer is greater than another. */
#define pbl_test_assert_gt(a, b) PBL_TEST__ASSERT_INT(a, b, PBL_TEST__GT, #a, #b)
/** @brief Asserts that an integer is greater than or equal to another. */
#define pbl_test_assert_ge(a, b) PBL_TEST__ASSERT_INT(a, b, PBL_TEST__GE, #a, #b)

/**
 * @brief Asserts that an integer is within an inclusive range.
 *
 * @param v Integer.
 * @param min Lowest value allowed.
 * @param max Highest value allowed.
 */
#define pbl_test_assert_within(v, min, max)                                                       \
  pbl_test__assert_within(PBL_TEST__INT(v), PBL_TEST__INT(min), PBL_TEST__INT(max), #v, __FILE__, \
                          __LINE__)

/**
 * @brief Asserts that two integers differ by no more than a tolerance.
 *
 * @param a First integer.
 * @param b Second integer.
 * @param tolerance Largest difference allowed.
 */
#define pbl_test_assert_near(a, b, tolerance) \
  pbl_test__assert_near((a), (b), (tolerance), #a, #b, __FILE__, __LINE__)

/** @brief Asserts that two pointers are equal. */
#define pbl_test_assert_ptr_eq(a, b) \
  pbl_test__assert_ptr_eq((const void *)(a), (const void *)(b), #a, #b, __FILE__, __LINE__)

/** @brief Asserts that two strings, either of which may be null, are equal. */
#define pbl_test_assert_str_eq(a, b) pbl_test__assert_str_eq((a), (b), #a, #b, __FILE__, __LINE__)

/**
 * @brief Asserts that two buffers hold the same bytes.
 *
 * @param a First buffer.
 * @param b Second buffer.
 * @param len Number of bytes to compare.
 */
#define pbl_test_assert_mem_eq(a, b, len) \
  pbl_test__assert_mem_eq((a), (b), (len), #a, #b, __FILE__, __LINE__)

/**
 * @brief Asserts that an expression panics.
 *
 * The panic returns to the test, which goes on after the assertion.
 *
 * @param expr Expression.
 */
#define pbl_test_assert_panic(expr)                                        \
  do {                                                                     \
    jmp_buf pbl_test__jmp;                                                 \
    if (setjmp(pbl_test__jmp) == 0) {                                      \
      pbl_test__expect_panic(&pbl_test__jmp);                              \
      expr;                                                                \
      pbl_test__expect_panic(nullptr);                                     \
      pbl_test__fail(__FILE__, __LINE__, true, "%s did not panic", #expr); \
    }                                                                      \
  } while (0)

/**
 * @brief Returns to the pbl_test_assert_panic() expecting a panic.
 *
 * For the panic handler of the tests. Returns if no panic is expected.
 */
void pbl_test_panic(void);

/** @} */
