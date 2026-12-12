/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdarg.h>
#include <stdio.h>

#include <pbl/util/string.h>

#include <pbl_test.h>
#include <regex.h>

// make sure we can unit-test log output
#define CUSTOM_LOG_INTERNAL

const char **s_log_internal__expected;
const char **s_log_internal__expected_regex;

static void log_internal(uint8_t log_level, const char *src_filename, int src_line_number,
                         const char *fmt, va_list args) {
  // this implementation for log_internal constructs the logged string inside of a static buffer
  // so we can compare it against some test expectation

  printf("%s:%d> ", PBL_BASENAME(src_filename), src_line_number);

  static char buffer[256];
  const int written = vsprintf(buffer, fmt, args);
  pbl_test_assert(written < sizeof(buffer)); // there's no vsnprintf()
  buffer[written] = '\0';

  // compare log message against array of expectations
  if (s_log_internal__expected) {
    if (*s_log_internal__expected == nullptr) {
      pbl_test_assert_str_eq("Did not expect another logged string, but got", buffer);
      pbl_test_fail("Should only happen if the log statement exactly matches the message above.");
    }
    pbl_test_assert_str_eq(*s_log_internal__expected, buffer);
    s_log_internal__expected++;
  } else if (s_log_internal__expected_regex) {
    if (*s_log_internal__expected_regex == nullptr) {
      pbl_test_assert_str_eq("Did not expect another logged string, but got", buffer);
      pbl_test_fail("Should only happen if the log statement exactly matches the message above.");
    }
    regex_t regex = {};

    // Compile regex:
    pbl_test_assert_eq(0, regcomp(&regex, *s_log_internal__expected_regex, REG_EXTENDED));

    // Match regex:
    const int rv = regexec(&regex, buffer, 0, nullptr, 0);
    if (rv) {
      // Check REG_... #defines in regex.h for what these values mean.
      char msgbuf[256];
      char regexerr[128];
      regerror(rv, &regex, regexerr, sizeof(regexerr));
      snprintf(msgbuf, sizeof(msgbuf),
               "Regex match failed (rv=%i): %s\n \"%s\" didn't match pattern \"%s\"", rv, regexerr,
               buffer, *s_log_internal__expected_regex);
      pbl_test_fail("%s", msgbuf);
    }
    regfree(&regex);

    s_log_internal__expected_regex++;
  }

  printf("%s", buffer);
  printf("\n");
}
