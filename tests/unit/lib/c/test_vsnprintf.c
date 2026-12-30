/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl_test.h>

static char s_buf[64];

// A format that is not a literal escapes the compiler's checks, for what libc would reject.
static int prv_fmt(const char *fmt, ...) {
  va_list args;
  int ret;

  va_start(args, fmt);
  ret = vsnprintf(s_buf, sizeof(s_buf), fmt, args);
  va_end(args);

  return ret;
}

#define CHECK(expected, fmt, ...)                    \
  do {                                               \
    int _ret = prv_fmt(fmt, ##__VA_ARGS__);          \
    pbl_test_assert_str_eq(s_buf, expected);         \
    pbl_test_assert_eq(_ret, (int)strlen(expected)); \
  } while (0)

PBL_TEST_SETUP(vsnprintf) {
  memset(s_buf, 0x55, sizeof(s_buf));
}

// libc would print the whole pointer and "%y": these are the firmware's.
PBL_TEST(vsnprintf, firmware_implementation) {
  CHECK("0x23456789", "%p", (void *)(uintptr_t)0x123456789ULL);
  CHECK("y", "%y");
}

PBL_TEST(vsnprintf, plain_text) {
  CHECK("", "");
  CHECK("hello", "hello");
  CHECK("100%", "100%%");
  CHECK("a%b", "a%%b");
}

PBL_TEST(vsnprintf, signed_decimal) {
  CHECK("0", "%d", 0);
  CHECK("42", "%d", 42);
  CHECK("-42", "%i", -42);
  CHECK("2147483647", "%d", INT32_MAX);
  CHECK("-2147483648", "%d", INT32_MIN);
  CHECK("+5", "%+d", 5);
  CHECK("-5", "%+d", -5);
  CHECK(" 5", "% d", 5);
  CHECK("+5", "%+ d", 5);
  CHECK("   42", "%5d", 42);
  CHECK("42   |", "%-5d|", 42);
  CHECK("00042", "%05d", 42);
  CHECK("-0042", "%05d", -42);
  CHECK("+0042", "%+05d", 42);
  CHECK("42   |", "%-05d|", 42);
  CHECK("  042", "%05.3d", 42);
  CHECK("00042", "%.5d", 42);
  CHECK("-00042", "%.5d", -42);
  CHECK("42", "%1d", 42);
}

PBL_TEST(vsnprintf, zero_precision) {
  CHECK("", "%.0d", 0);
  CHECK("", "%.d", 0);
  CHECK("   ", "%3.0d", 0);
  CHECK("7", "%.0d", 7);
  CHECK("", "%.0x", 0);
  CHECK("0", "%#.0o", 0);
}

PBL_TEST(vsnprintf, unsigned_conversions) {
  CHECK("4294967295", "%u", UINT32_MAX);
  CHECK("ff", "%x", 255);
  CHECK("FF", "%X", 255);
  CHECK("deadbeef", "%x", 0xdeadbeefU);
  CHECK("17", "%o", 15);
  CHECK("0xff", "%#x", 255);
  CHECK("0XFF", "%#X", 255);
  CHECK("0", "%#x", 0);
  CHECK("017", "%#o", 15);
  CHECK("0", "%#o", 0);
  CHECK("0017", "%#.4o", 15);
  CHECK("0x00ff", "%#06x", 255);
  CHECK("  0xff", "%#6x", 255);
  CHECK("0xff  |", "%-#6x|", 255);
  CHECK("0x00ff", "%#.4x", 255);
  // Flags for signs mean nothing to unsigned conversions.
  CHECK("5", "%+u", 5U);
  CHECK("5", "% u", 5U);
}

PBL_TEST(vsnprintf, length_modifiers) {
  CHECK("-1", "%hhd", 255);
  CHECK("127", "%hhd", 127);
  CHECK("255", "%hhu", 0x1ff);
  CHECK("-1", "%hd", 0xffff);
  CHECK("65535", "%hu", 0x1ffff);
  CHECK("ffff", "%hx", 0x1ffff);
  CHECK("-7", "%ld", -7L);
  CHECK("4294967295", "%lu", 0xffffffffUL);
  CHECK("-9223372036854775807", "%lld", -INT64_MAX);
  CHECK("18446744073709551615", "%llu", UINT64_MAX);
  CHECK("ffffffffffffffff", "%llx", UINT64_MAX);
  CHECK("1777777777777777777777", "%llo", UINT64_MAX);
  CHECK("123", "%zu", (size_t)123);
  CHECK("-3", "%zd", (ptrdiff_t)-3);
  CHECK("-9", "%td", (ptrdiff_t)-9);
  CHECK("9", "%tu", (ptrdiff_t)9);
  CHECK("-12345678901", "%jd", (intmax_t)-12345678901LL);
  CHECK("12345678901", "%ju", (uintmax_t)12345678901ULL);
}

PBL_TEST(vsnprintf, int64_min) {
  CHECK("-9223372036854775808", "%lld", INT64_MIN);
  CHECK("-9223372036854775808", "%jd", INTMAX_MIN);
}

PBL_TEST(vsnprintf, chars) {
  CHECK("a", "%c", 'a');
  CHECK("  a", "%3c", 'a');
  CHECK("xyz", "%c%c%c", 'x', 'y', 'z');
  CHECK("A", "%c", 0x141);
}

PBL_TEST(vsnprintf, strings) {
  CHECK("abc", "%s", "abc");
  CHECK("  abc", "%5s", "abc");
  CHECK("abc  |", "%-5s|", "abc");
  CHECK("ab", "%.2s", "abc");
  CHECK("abc", "%.9s", "abc");
  CHECK("", "%.0s", "abc");
  CHECK("   ab", "%5.2s", "abc");
  CHECK("(null)", "%s", (char *)NULL);
  CHECK("(nu", "%.3s", (char *)NULL);
  CHECK("abc", "%1s", "abc");
}

PBL_TEST(vsnprintf, pointers) {
  CHECK("0x1234", "%p", (void *)0x1234);
  CHECK("0", "%p", (void *)NULL);
  CHECK("  0x1234", "%8p", (void *)0x1234);
  CHECK("0xabcdef01", "%p", (void *)0xabcdef01);
}

PBL_TEST(vsnprintf, star_width_and_precision) {
  CHECK("   42", "%*d", 5, 42);
  CHECK("42   |", "%*d|", -5, 42);
  CHECK("00042", "%.*d", 5, 42);
  CHECK("ab", "%.*s", 2, "abcd");
  CHECK("  ab", "%*.*s", 4, 2, "abcd");
  // A negative precision is an empty one here, unlike C99.
  CHECK("", "%.*d", -1, 0);
  CHECK("", "%.-3d", 0);
  CHECK("5", "%.-3d", 5);
}

PBL_TEST(vsnprintf, unknown_conversion) {
  CHECK("[y]", "[%y]");
  CHECK("k", "%5k");
}

PBL_TEST(vsnprintf, count) {
  int8_t n8 = -1;
  int16_t n16 = -1;
  int32_t n32 = -1;
  int64_t n64 = -1;
  int32_t nz = -1;
  int64_t nj = -1;
  int32_t nt = -1;
  int32_t nl = -1;

  pbl_test_assert_eq(prv_fmt("ab%hhn", &n8), 2);
  pbl_test_assert_eq(n8, 2);
  pbl_test_assert_eq(prv_fmt("abc%hn", &n16), 3);
  pbl_test_assert_eq(n16, 3);
  pbl_test_assert_eq(prv_fmt("abcd%n", &n32), 4);
  pbl_test_assert_eq(n32, 4);
  pbl_test_assert_eq(prv_fmt("a%lln", &n64), 1);
  pbl_test_assert_eq(n64, 1);
  pbl_test_assert_eq(prv_fmt("%zn", &nz), 0);
  pbl_test_assert_eq(nz, 0);
  pbl_test_assert_eq(prv_fmt("%d%jn", 123, &nj), 3);
  pbl_test_assert_eq(nj, 3);
  pbl_test_assert_eq(prv_fmt("xy%tn", &nt), 2);
  pbl_test_assert_eq(nt, 2);
  pbl_test_assert_eq(prv_fmt("xyz%ln", &nl), 3);
  pbl_test_assert_eq(nl, 3);
  pbl_test_assert_str_eq(s_buf, "xyz");
}

PBL_TEST(vsnprintf, truncation) {
  char buf[8];

  memset(buf, 'x', sizeof(buf));
  pbl_test_assert_eq(snprintf(buf, 4, "%s", "abcdef"), 6);
  pbl_test_assert_str_eq(buf, "abc");
  pbl_test_assert_eq(buf[4], 'x');

  pbl_test_assert_eq(snprintf(buf, 4, "%d", 123456), 6);
  pbl_test_assert_str_eq(buf, "123");

  pbl_test_assert_eq(snprintf(buf, 4, "%5s|", "ab"), 6);
  pbl_test_assert_str_eq(buf, "   ");

  pbl_test_assert_eq(snprintf(buf, 4, "abc"), 3);
  pbl_test_assert_str_eq(buf, "abc");

  pbl_test_assert_eq(snprintf(buf, 1, "abc"), 3);
  pbl_test_assert_str_eq(buf, "");
}

PBL_TEST(vsnprintf, size_zero_and_null) {
  char buf[4] = {'x', 'x', 'x', 'x'};

  pbl_test_assert_eq(snprintf(buf, 0, "abc%d", 12), 5);
  pbl_test_assert_eq(buf[0], 'x');

  pbl_test_assert_eq(snprintf(NULL, 0, "%s", "hello"), 5);
  pbl_test_assert_eq(snprintf(NULL, 10, "%s", "hello"), 5);
}

PBL_TEST(vsnprintf, overflowing_width_or_precision) {
  pbl_test_assert_eq(prv_fmt("%99999999999d", 1), -1);
  pbl_test_assert_eq(prv_fmt("%.99999999999d", 1), -1);
  pbl_test_assert_eq(prv_fmt("%2147483648d", 1), -1);
}

static int prv_vsprintf(char *buf, const char *fmt, ...) {
  va_list args;
  int ret;

  va_start(args, fmt);
  ret = vsprintf(buf, fmt, args);
  va_end(args);

  return ret;
}

PBL_TEST(vsnprintf, sprintf_variants) {
  char buf[32];

  pbl_test_assert_eq(sprintf(buf, "%s-%d", "id", 7), 4);
  pbl_test_assert_str_eq(buf, "id-7");

  pbl_test_assert_eq(prv_vsprintf(buf, "%04x", 0xbeef), 4);
  pbl_test_assert_str_eq(buf, "beef");

  pbl_test_assert_eq(snprintf(buf, sizeof(buf), "%c%s%u", '<', "x", 9U), 3);
  pbl_test_assert_str_eq(buf, "<x9");
}
