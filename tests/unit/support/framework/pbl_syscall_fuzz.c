/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/syscall.h>

#include <pbl_syscall_fuzz.h>
#include <pbl_test.h>
#include <sanitizer/asan_interface.h>

// The input drives a run of syscalls, each made by the same caller: which one, then what its
// arguments are made of. The caller's memory is a heap block, so that an access past either end
// of it is a sanitizer error; the kernel's is a poisoned block, so that touching it is one too. A
// syscall failing its caller ends the run, as the caller is then gone.

#define USER_SIZE   4096U
#define KERNEL_SIZE 256U
#define MAX_CALLS   16U

static struct pbl_syscall_fuzz__entry *s_entries;
static size_t s_num_entries;

static const uint8_t *s_data;
static size_t s_size;

static uint8_t *s_user;
static uint8_t *s_kernel;

static bool s_from_user;
static bool s_in_call;
static jmp_buf s_fail_jmp;

void pbl_syscall_fuzz__register(struct pbl_syscall_fuzz__entry *entry) {
  struct pbl_syscall_fuzz__entry **list = &s_entries;

  // In name order, whatever order the constructors run in, so that inputs replay the same.
  while (*list && strcmp((*list)->name, entry->name) < 0) {
    list = &(*list)->next;
  }
  entry->next = *list;
  *list = entry;
  s_num_entries++;
}

// Only the syscall the caller makes is from user code, not those its body makes.
bool pbl_syscall_fuzz__from_user(void) {
  const bool from_user = s_from_user;

  s_from_user = false;
  return from_user;
}

static void prv_bytes(void *buf, size_t size) {
  const size_t n = size < s_size ? size : s_size;

  memcpy(buf, s_data, n);
  memset((uint8_t *)buf + n, 0, size - n);
  s_data += n;
  s_size -= n;
}

static uint8_t prv_u8(void) {
  uint8_t v;

  prv_bytes(&v, sizeof(v));
  return v;
}

static uint16_t prv_u16(void) {
  uint16_t v;

  prv_bytes(&v, sizeof(v));
  return v;
}

static void *prv_user_ptr(size_t size) {
  const size_t fit = size < USER_SIZE ? size : USER_SIZE;

  return s_user + prv_u16() % (USER_SIZE - fit + 1U);
}

void *pbl_syscall_fuzz__ptr(size_t size) {
  const size_t fit = size < USER_SIZE ? size : USER_SIZE;
  uintptr_t any;

  switch (prv_u8() % 8U) {
    case 0:
      return nullptr;
    case 1:
      return s_kernel + prv_u8() % KERNEL_SIZE;
    case 2:
      // Ends right at the end of the caller's memory
      return s_user + USER_SIZE - fit;
    case 3:
      // Runs past it
      return s_user + USER_SIZE - fit + 1U + prv_u8() % 16U;
    case 4:
      prv_bytes(&any, sizeof(any));
      return (void *)any;
    default:
      return prv_user_ptr(size);
  }
}

void *pbl_syscall_fuzz__array(size_t count, size_t size) {
  size_t total;

  return pbl_syscall_fuzz__ptr(ckd_mul(&total, count, size) ? SIZE_MAX : total);
}

char *pbl_syscall_fuzz__str(void) {
  char *str = pbl_syscall_fuzz__ptr(1U);

  // Ended within the caller's memory, or left to run to its end
  if ((uint8_t *)str >= s_user && (uint8_t *)str < s_user + USER_SIZE) {
    const size_t room = s_user + USER_SIZE - (uint8_t *)str;
    const size_t len = prv_u16();

    if (len < room) {
      str[len] = '\0';
    }
  }
  return str;
}

void pbl_syscall_fuzz__val(void *val, size_t size) {
  uint8_t *dst = val;

  while (size > 0U) {
    const size_t n = size < sizeof(uintptr_t) ? size : sizeof(uintptr_t);
    uintptr_t word;

    switch (prv_u8() % 8U) {
      case 0:
        word = 0U;
        break;
      case 1:
        word = prv_u8();
        break;
      case 2:
        word = UINTPTR_MAX - prv_u8() % 4U;
        break;
      case 3:
        word = (uintptr_t)prv_user_ptr(sizeof(uintptr_t));
        break;
      case 4:
        word = (uintptr_t)(s_kernel + prv_u8() % KERNEL_SIZE);
        break;
      default:
        prv_bytes(&word, sizeof(word));
        break;
    }
    memcpy(dst, &word, n);
    dst += n;
    size -= n;
  }
}

void pbl_syscall_fuzz__bool(void *val) {
  *(bool *)val = (*(uint8_t *)val & 1U) != 0U;
}

void pbl_syscall_fuzz__keep(void *val) {
}

// The caller's memory as the kernel checks it: [s_user, s_user + USER_SIZE].

bool pbl_user_access_ok(const void *buf, size_t num_bytes) {
  const uintptr_t start = (uintptr_t)buf;
  const uintptr_t lower = (uintptr_t)s_user;
  const uintptr_t upper = lower + USER_SIZE;

  return start >= lower && start <= upper && num_bytes <= upper - start;
}

int pbl_user_strnlen(const char *str, size_t max) {
  if (!pbl_user_access_ok(str, 0U)) {
    return -EFAULT;
  }

  size_t window = (uintptr_t)s_user + USER_SIZE - (uintptr_t)str;
  if (max < window) {
    window = max + 1U;
  }
  const char *nul = memchr(str, '\0', window);
  return nul == nullptr ? -EFAULT : (int)(nul - str);
}

void pbl_syscall_verify_user(const void *buf, size_t num_bytes) {
  if (!pbl_user_access_ok(buf, num_bytes)) {
    pbl_syscall_fail();
  }
}

int pbl_user_copy_from(void *dst, const void *src, size_t num_bytes) {
  if (!pbl_user_access_ok(src, num_bytes)) {
    return -EFAULT;
  }
  memcpy(dst, src, num_bytes);
  return 0;
}

int pbl_user_copy_to(void *dst, const void *src, size_t num_bytes) {
  if (!pbl_user_access_ok(dst, num_bytes)) {
    return -EFAULT;
  }
  memcpy(dst, src, num_bytes);
  return 0;
}

void pbl_syscall_copy_out(struct pbl_syscall_copy_out *out) {
  if (out->dst != nullptr && pbl_user_copy_to(out->dst, out->src, out->num_bytes) < 0) {
    pbl_syscall_fail();
  }
}

[[noreturn]] void pbl_syscall_fail(void) {
  if (!s_in_call) {
    fprintf(stderr, "syscall failed outside of a fuzzed call\n");
    abort();
  }
  longjmp(s_fail_jmp, 1);
}

static void prv_init(void) {
  if (s_user) {
    return;
  }
  if (s_num_entries == 0U) {
    fprintf(stderr, "no syscall to fuzz\n");
    exit(1);
  }
  s_user = malloc(USER_SIZE);
  s_kernel = malloc(KERNEL_SIZE);
  ASAN_POISON_MEMORY_REGION(s_kernel, KERNEL_SIZE);
}

static struct pbl_syscall_fuzz__entry *prv_entry(void) {
  struct pbl_syscall_fuzz__entry *entry = s_entries;

  for (size_t i = prv_u16() % s_num_entries; i > 0U; i--) {
    entry = entry->next;
  }
  return entry;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  void (*setup)(void);
  void (*teardown)(void);

  prv_init();
  s_data = data;
  s_size = size;

  pbl_test__fixture(&setup, &teardown);
  if (setup) {
    setup();
  }

  memset(s_user, 0, USER_SIZE);
  prv_bytes(s_user, prv_u8() * 16U);

  for (unsigned int i = 0; i < MAX_CALLS && s_size > 0U; i++) {
    struct pbl_syscall_fuzz__entry *entry = prv_entry();

    s_in_call = true;
    if (setjmp(s_fail_jmp) != 0) {
      s_in_call = false;
      break;
    }
    s_from_user = true;
    entry->call();
    s_from_user = false;
    s_in_call = false;
  }

  if (teardown) {
    pbl_test__teardown(teardown);
  }
  return 0;
}

#ifndef PBL_TEST_LIBFUZZER

// Without libFuzzer: the inputs given, or a fixed set of made-up ones, as a test.

#define RUNS    4096U
#define MAX_LEN 512U

static int prv_replay(const char *path) {
  FILE *f = fopen(path, "rb");

  if (!f) {
    perror(path);
    return 1;
  }

  uint8_t *buf = nullptr;
  size_t len = 0;
  uint8_t chunk[4096];
  size_t n;
  while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
    buf = realloc(buf, len + n);
    memcpy(buf + len, chunk, n);
    len += n;
  }
  fclose(f);

  LLVMFuzzerTestOneInput(buf, len);
  free(buf);
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1) {
    int rc = 0;
    for (int i = 1; i < argc; i++) {
      rc |= prv_replay(argv[i]);
    }
    return rc;
  }

  uint32_t state = 0x2545f491U;
  uint8_t buf[MAX_LEN];
  for (unsigned int run = 0; run < RUNS; run++) {
    const size_t len = run % MAX_LEN;
    for (size_t i = 0; i < len; i++) {
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      buf[i] = (uint8_t)state;
    }
    LLVMFuzzerTestOneInput(buf, len);
  }
  printf("%u inputs over %zu syscalls\n", RUNS, s_num_entries);
  return 0;
}

#endif
