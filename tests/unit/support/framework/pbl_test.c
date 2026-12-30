/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <ctype.h>
#include <inttypes.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fnmatch.h>
#include <pbl_test.h>
#include <pthread.h>

static struct pbl_test__entry *s_tests;
static struct pbl_test__entry *s_setups;
static struct pbl_test__entry *s_teardowns;

static pthread_t s_main_thread;
static jmp_buf s_test_jmp;
static jmp_buf *s_panic_jmp;
static bool s_failed;
#ifdef PBL_SYSCALL_FUZZ
static bool s_in_teardown;
#endif

void pbl_test__register(enum pbl_test__kind kind, struct pbl_test__entry *entry) {
  struct pbl_test__entry **list = kind == PBL_TEST__SETUP      ? &s_setups
                                  : kind == PBL_TEST__TEARDOWN ? &s_teardowns
                                                               : &s_tests;

  // Tests run in name order, whatever order they register in.
  while (*list &&
         (kind != PBL_TEST__TEST || strcmp((*list)->suite, entry->suite) < 0 ||
          (strcmp((*list)->suite, entry->suite) == 0 && strcmp((*list)->name, entry->name) < 0))) {
    list = &(*list)->next;
  }
  entry->next = *list;
  *list = entry;
}

void pbl_test__fail(const char *file, int line, bool fatal, const char *fmt, ...) {
  va_list ap;

  fflush(stdout);
  fprintf(stderr, "%s:%d: ", file, line);
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fprintf(stderr, "\n");
  s_failed = true;

#ifdef PBL_SYSCALL_FUZZ
  // Under the fuzzer, a failed assertion is a finding, but in a teardown.
  if (!s_in_teardown) {
    abort();
  }
#endif

  if (!fatal) {
    return;
  }

  // Only the thread running the test can leave it.
  if (!pthread_equal(pthread_self(), s_main_thread)) {
    fprintf(stderr, "failed outside of the test's thread, aborting\n");
    abort();
  }

  s_panic_jmp = nullptr;
  longjmp(s_test_jmp, 1);
}

static void prv_int_str(struct pbl_test__int v, char *buf, size_t size) {
  if (v.is_signed) {
    snprintf(buf, size, "%" PRIdMAX " (0x%" PRIxMAX ")", v.s, (uintmax_t)v.s);
  } else {
    snprintf(buf, size, "%" PRIuMAX " (0x%" PRIxMAX ")", v.u, v.u);
  }
}

static int prv_int_cmp(struct pbl_test__int a, struct pbl_test__int b) {
  if (a.is_signed && b.is_signed) {
    return (a.s > b.s) - (a.s < b.s);
  }
  if (a.is_signed && a.s < 0) {
    return -1;
  }
  if (b.is_signed && b.s < 0) {
    return 1;
  }

  const uintmax_t ua = a.is_signed ? (uintmax_t)a.s : a.u;
  const uintmax_t ub = b.is_signed ? (uintmax_t)b.s : b.u;

  return (ua > ub) - (ua < ub);
}

void pbl_test__assert_int(struct pbl_test__int a, struct pbl_test__int b, enum pbl_test__op op,
                          const char *a_str, const char *b_str, const char *file, int line) {
  static const char *const ops[] = {
    [PBL_TEST__EQ] = "==", [PBL_TEST__NE] = "!=", [PBL_TEST__LT] = "<",
    [PBL_TEST__LE] = "<=", [PBL_TEST__GT] = ">",  [PBL_TEST__GE] = ">=",
  };
  const int cmp = prv_int_cmp(a, b);
  bool ok;

  switch (op) {
    case PBL_TEST__EQ:
      ok = cmp == 0;
      break;
    case PBL_TEST__NE:
      ok = cmp != 0;
      break;
    case PBL_TEST__LT:
      ok = cmp < 0;
      break;
    case PBL_TEST__LE:
      ok = cmp <= 0;
      break;
    case PBL_TEST__GT:
      ok = cmp > 0;
      break;
    default:
      ok = cmp >= 0;
      break;
  }

  if (!ok) {
    char a_buf[48];
    char b_buf[48];

    prv_int_str(a, a_buf, sizeof(a_buf));
    prv_int_str(b, b_buf, sizeof(b_buf));
    pbl_test__fail(file, line, true, "%s %s %s is false\n  %s: %s\n  %s: %s", a_str, ops[op], b_str,
                   a_str, a_buf, b_str, b_buf);
  }
}

void pbl_test__assert_within(struct pbl_test__int v, struct pbl_test__int min,
                             struct pbl_test__int max, const char *v_str, const char *file,
                             int line) {
  if (prv_int_cmp(v, min) < 0 || prv_int_cmp(v, max) > 0) {
    char v_buf[48];
    char min_buf[48];
    char max_buf[48];

    prv_int_str(v, v_buf, sizeof(v_buf));
    prv_int_str(min, min_buf, sizeof(min_buf));
    prv_int_str(max, max_buf, sizeof(max_buf));
    pbl_test__fail(file, line, true, "%s = %s is not within [%s, %s]", v_str, v_buf, min_buf,
                   max_buf);
  }
}

void pbl_test__assert_near(intmax_t a, intmax_t b, intmax_t tolerance, const char *a_str,
                           const char *b_str, const char *file, int line) {
  const intmax_t diff = a > b ? a - b : b - a;

  if (diff > tolerance) {
    pbl_test__fail(file, line, true,
                   "%s and %s differ by more than %" PRIdMAX "\n  %s: %" PRIdMAX
                   "\n  %s: %" PRIdMAX,
                   a_str, b_str, tolerance, a_str, a, b_str, b);
  }
}

void pbl_test__assert_ptr_eq(const void *a, const void *b, const char *a_str, const char *b_str,
                             const char *file, int line) {
  if (a != b) {
    pbl_test__fail(file, line, true, "%s == %s is false\n  %s: %p\n  %s: %p", a_str, b_str, a_str,
                   a, b_str, b);
  }
}

void pbl_test__assert_str_eq(const char *a, const char *b, const char *a_str, const char *b_str,
                             const char *file, int line) {
  if (a == b || (a && b && strcmp(a, b) == 0)) {
    return;
  }

  pbl_test__fail(file, line, true, "%s == %s is false\n  %s: \"%s\"\n  %s: \"%s\"", a_str, b_str,
                 a_str, a ? a : "(null)", b_str, b ? b : "(null)");
}

static void prv_hex_dump(const char *name, const uint8_t *buf, size_t len) {
  fprintf(stderr, "  %s:\n", name);
  for (size_t i = 0; i < len; i += 16) {
    fprintf(stderr, "    %04zx:", i);
    for (size_t j = i; j < i + 16; j++) {
      if (j < len) {
        fprintf(stderr, " %02x", buf[j]);
      } else {
        fprintf(stderr, "   ");
      }
    }
    fprintf(stderr, "  ");
    for (size_t j = i; j < i + 16 && j < len; j++) {
      fputc(isprint(buf[j]) ? buf[j] : '.', stderr);
    }
    fputc('\n', stderr);
  }
}

void pbl_test__assert_mem_eq(const void *a, const void *b, size_t len, const char *a_str,
                             const char *b_str, const char *file, int line) {
  if (len == 0 || memcmp(a, b, len) == 0) {
    return;
  }

  const uint8_t *pa = a;
  const uint8_t *pb = b;
  size_t first = 0;

  while (pa[first] == pb[first]) {
    first++;
  }

  fflush(stdout);
  prv_hex_dump(a_str, pa, len);
  prv_hex_dump(b_str, pb, len);
  pbl_test__fail(file, line, true, "%s and %s differ from byte %zu of %zu", a_str, b_str, first,
                 len);
}

void pbl_test__expect_panic(jmp_buf *jmp) {
  s_panic_jmp = jmp;
}

void pbl_test_panic(void) {
  jmp_buf *jmp = s_panic_jmp;

  if (!jmp || !pthread_equal(pthread_self(), s_main_thread)) {
    return;
  }

  s_panic_jmp = nullptr;
  longjmp(*jmp, 1);
}

static void (*prv_find(const struct pbl_test__entry *list, const char *suite))(void) {
  for (; list; list = list->next) {
    if (strcmp(list->suite, suite) == 0) {
      return list->fn;
    }
  }

  return nullptr;
}

static bool prv_call(void (*fn)(void)) {
  s_failed = false;
  if (setjmp(s_test_jmp) == 0) {
    fn();
  }

  return !s_failed;
}

// The setup and teardown of the suite of the first test, which the syscall fuzzer runs around
// each input.
void pbl_test__fixture(void (**setup)(void), void (**teardown)(void)) {
  *setup = s_tests ? prv_find(s_setups, s_tests->suite) : nullptr;
  *teardown = s_tests ? prv_find(s_teardowns, s_tests->suite) : nullptr;
}

#ifdef PBL_SYSCALL_FUZZ

// Teardowns check what the tests left, which the fuzzer's calls may not: their failures end them
// and are no findings.
void pbl_test__teardown(void (*teardown)(void)) {
  s_main_thread = pthread_self();
  s_in_teardown = true;
  prv_call(teardown);
  s_in_teardown = false;
}

#else

static bool prv_selected(const struct pbl_test__entry *test, int argc, char **argv) {
  char name[256];

  if (argc == 0) {
    return true;
  }

  snprintf(name, sizeof(name), "%s.%s", test->suite, test->name);
  for (int i = 0; i < argc; i++) {
    if (fnmatch(argv[i], name, 0) == 0) {
      return true;
    }
  }

  return false;
}

static void prv_usage(const char *prog) {
  printf(
      "Usage: %s [-l] [PATTERN...]\n"
      "Runs the tests whose suite.name matches a PATTERN, or all of them.\n"
      "  -l  list the tests instead of running them\n",
      prog);
}

int main(int argc, char **argv) {
  bool list = false;
  int arg = 1;
  unsigned int run = 0;
  unsigned int failed = 0;

  for (; arg < argc && argv[arg][0] == '-'; arg++) {
    if (strcmp(argv[arg], "-l") == 0) {
      list = true;
    } else {
      prv_usage(argv[0]);
      return strcmp(argv[arg], "-h") == 0 ? 0 : 2;
    }
  }

  s_main_thread = pthread_self();
  setvbuf(stdout, nullptr, _IOLBF, 0);

  for (const struct pbl_test__entry *test = s_tests; test; test = test->next) {
    if (!prv_selected(test, argc - arg, &argv[arg])) {
      continue;
    }

    if (list) {
      printf("%s.%s\n", test->suite, test->name);
      continue;
    }

    void (*setup)(void) = prv_find(s_setups, test->suite);
    void (*teardown)(void) = prv_find(s_teardowns, test->suite);
    bool ok;

    printf("[ RUN  ] %s.%s\n", test->suite, test->name);
    ok = !setup || prv_call(setup);
    if (ok) {
      ok = prv_call(test->fn);
    }
    if (teardown && !prv_call(teardown)) {
      ok = false;
    }
    printf("[ %s ] %s.%s\n", ok ? "PASS" : "FAIL", test->suite, test->name);

    run++;
    if (!ok) {
      failed++;
    }
  }

  if (list) {
    return 0;
  }

  if (run == 0) {
    fprintf(stderr, "no test matches\n");
    return 1;
  }

  printf("%u tests, %u failed\n", run, failed);

  return failed ? 1 : 0;
}

#endif
