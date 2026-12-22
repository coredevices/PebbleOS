/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/rng.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/time.h>

// clang-format off
#include "includes.h"

#include "common.h"
#include "os.h"
// clang-format on

void os_sleep(os_time_t sec, os_time_t usec) {
  pbl_sleep_ms((uint32_t)sec * 1000U + ((uint32_t)usec + 999U) / 1000U);
}

int os_get_time(struct os_time *t) {
  uint64_t ms = pbl_realtime_ms();

  t->sec = (os_time_t)(ms / 1000U);
  t->usec = (os_time_t)((ms % 1000U) * 1000U);

  return 0;
}

int os_get_reltime(struct os_reltime *t) {
  uint64_t us = pbl_uptime_us();

  t->sec = (os_time_t)(us / 1000000U);
  t->usec = (os_time_t)(us % 1000000U);

  return 0;
}

int os_mktime(int year, int month, int day, int hour, int min, int sec, os_time_t *t) {
  return -1;
}

int os_gmtime(os_time_t t, struct os_tm *tm) {
  return -1;
}

int os_daemonize(const char *pid_file) {
  return -1;
}

void os_daemonize_terminate(const char *pid_file) {
}

int os_get_random(unsigned char *buf, size_t len) {
  return (pbl_rng_read(RNG, buf, len) == 0) ? 0 : -1;
}

unsigned long os_random(void) {
  unsigned long val = 0UL;

  (void)os_get_random((unsigned char *)&val, sizeof(val));

  return val;
}

char *os_rel2abs_path(const char *rel_path) {
  return NULL;
}

int os_program_init(void) {
  return 0;
}

void os_program_deinit(void) {
}

int os_setenv(const char *name, const char *value, int overwrite) {
  return -1;
}

int os_unsetenv(const char *name) {
  return -1;
}

char *os_readfile(const char *name, size_t *len) {
  return NULL;
}

int os_file_exists(const char *fname) {
  return 0;
}

int os_fdatasync(FILE *stream) {
  return 0;
}

void *os_zalloc(size_t size) {
  return calloc(1U, size);
}

size_t os_strlcpy(char *dest, const char *src, size_t siz) {
  const char *s = src;
  size_t left = siz;

  if (left > 0U) {
    while (--left != 0U) {
      *dest = *s++;
      if (*dest++ == '\0') {
        break;
      }
    }
  }

  if (left == 0U) {
    if (siz != 0U) {
      *dest = '\0';
    }
    while (*s++ != '\0') {
    }
  }

  return (size_t)(s - src) - 1U;
}

int os_memcmp_const(const void *a, const void *b, size_t len) {
  const u8 *aa = a;
  const u8 *bb = b;
  u8 res = 0U;

  for (size_t i = 0U; i < len; i++) {
    res |= aa[i] ^ bb[i];
  }

  return res;
}

void *os_memdup(const void *src, size_t len) {
  void *r = os_malloc(len);

  if (r != NULL && src != NULL) {
    os_memcpy(r, src, len);
  }

  return r;
}

char *pbl_wpa__strdup(const char *s) {
  return os_memdup(s, os_strlen(s) + 1U);
}

FILE *pbl_wpa__fopen(const char *name, const char *mode) {
  errno = ENOENT;

  return NULL;
}

int os_exec(const char *program, const char *arg, int wait_completion) {
  return -1;
}

void pbl_wpa__abort(void) {
  pbl_panic("supplicant abort");
}
