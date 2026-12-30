/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

/**
 * @defgroup pbl_syscall_fuzz Syscall fuzzing
 * @ingroup pbl_test
 *
 * Built with @c PBL_SYSCALL_FUZZ, every PBL_SYSCALL() a test links registers a call that makes
 * up its arguments from the fuzzer's input, as an unprivileged caller would hand them: values,
 * pointers into the caller's memory, past it, into kernel memory or anywhere, and lengths and
 * strings to go with them. The syscall runs as called from user code, so that its argument
 * checks run.
 *
 * @{
 */

/** @cond INTERNAL_HIDDEN */

struct pbl_syscall_fuzz__entry {
  const char *name;
  void (*call)(void);
  struct pbl_syscall_fuzz__entry *next;
};

void pbl_syscall_fuzz__register(struct pbl_syscall_fuzz__entry *entry);
bool pbl_syscall_fuzz__from_user(void);
void pbl_syscall_fuzz__val(void *val, size_t size);
void pbl_syscall_fuzz__bool(void *val);
void pbl_syscall_fuzz__keep(void *val);
void *pbl_syscall_fuzz__ptr(size_t size);
void *pbl_syscall_fuzz__array(size_t count, size_t size);
char *pbl_syscall_fuzz__str(void);

#define PBL_SYSCALL_FUZZ_DEFINE(sc, ...)                                             \
  static void sc##__fuzz(void) {                                                     \
    PRV_SC_MAP(PRV_SCF_DECL, PRV_SC_EMPTY, __VA_ARGS__)                              \
    PRV_SC_MAP(PRV_SCF_FILL, PRV_SC_EMPTY, __VA_ARGS__)                              \
    (void)sc(PRV_SC_MAP(PRV_SC_NAME, PRV_SC_COMMA, __VA_ARGS__));                    \
  }                                                                                  \
  [[gnu::constructor]] static void sc##__fuzz_register(void) {                       \
    static struct pbl_syscall_fuzz__entry entry = {.name = #sc, .call = sc##__fuzz}; \
    pbl_syscall_fuzz__register(&entry);                                              \
  }

// Values first, so that the lengths of the pointers are known when they are made up.
#define PRV_SCF_DECL(kind, type, name, ...) \
  typeof_unqual(type) name;                 \
  PRV_SCF_VAL_##kind(name)
#define PRV_SCF_FILL(kind, type, name, ...) PRV_SCF_PTR_##kind(name, __VA_ARGS__)

#define PRV_SCF_VAL_VAL(name)                   \
  pbl_syscall_fuzz__val(&(name), sizeof(name)); \
  _Generic(&(name), bool *: pbl_syscall_fuzz__bool, default: pbl_syscall_fuzz__keep)(&(name));
#define PRV_SCF_VAL_IN(name)
#define PRV_SCF_VAL_IN_OPT(name)
#define PRV_SCF_VAL_OUT(name)
#define PRV_SCF_VAL_OUT_OPT(name)
#define PRV_SCF_VAL_INOUT(name)
#define PRV_SCF_VAL_INOUT_OPT(name)
#define PRV_SCF_VAL_IN_BUF(name)
#define PRV_SCF_VAL_OUT_BUF(name)
#define PRV_SCF_VAL_IN_ARRAY(name)
#define PRV_SCF_VAL_OUT_ARRAY(name)
#define PRV_SCF_VAL_STR(name)
#define PRV_SCF_VAL_STRN(name)

#define PRV_SCF_PTR_VAL(name, ...)
#define PRV_SCF_PTR_IN(name, ...)     name = (typeof(name))pbl_syscall_fuzz__ptr(sizeof(*(name)));
#define PRV_SCF_PTR_IN_OPT            PRV_SCF_PTR_IN
#define PRV_SCF_PTR_OUT               PRV_SCF_PTR_IN
#define PRV_SCF_PTR_OUT_OPT           PRV_SCF_PTR_IN
#define PRV_SCF_PTR_INOUT             PRV_SCF_PTR_IN
#define PRV_SCF_PTR_INOUT_OPT         PRV_SCF_PTR_IN
#define PRV_SCF_PTR_IN_BUF(name, len) name = (typeof(name))pbl_syscall_fuzz__ptr((size_t)(len));
#define PRV_SCF_PTR_OUT_BUF           PRV_SCF_PTR_IN_BUF
#define PRV_SCF_PTR_IN_ARRAY(name, count) \
  name = (typeof(name))pbl_syscall_fuzz__array((size_t)(count), sizeof(*(name)));
#define PRV_SCF_PTR_OUT_ARRAY      PRV_SCF_PTR_IN_ARRAY
#define PRV_SCF_PTR_STR(name, ...) name = (typeof(name))pbl_syscall_fuzz__str();
#define PRV_SCF_PTR_STRN           PRV_SCF_PTR_STR

/** @endcond */

/** @} */
