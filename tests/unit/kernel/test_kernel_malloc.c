/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>

#include <fff.h>
#include <pbl_test.h>

void *__wrap_malloc(size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_realloc(void *ptr, size_t size);
void __wrap_free(void *ptr);

// The bounds of the heap, from the linker script on devices.
int _heap_start;
int _heap_end;

FAKE_VOID_FUNC(arch_heap_lock);
FAKE_VOID_FUNC(arch_heap_unlock);
FAKE_VOID_FUNC(pbl_heap_init, struct pbl_heap *, void *, void *, bool);
FAKE_VOID_FUNC(pbl_heap_set_lock, struct pbl_heap *, struct pbl_heap_lock);
FAKE_VALUE_FUNC(void *, pbl_heap_alloc, struct pbl_heap *, size_t, uintptr_t);
FAKE_VALUE_FUNC(void *, pbl_heap_zalloc, struct pbl_heap *, size_t, uintptr_t);
FAKE_VALUE_FUNC(void *, pbl_heap_calloc, struct pbl_heap *, size_t, size_t, uintptr_t);
FAKE_VALUE_FUNC(void *, pbl_heap_realloc, struct pbl_heap *, void *, size_t, uintptr_t);
FAKE_VALUE_FUNC(char *, pbl_heap_strdup, struct pbl_heap *, const char *, uintptr_t);
FAKE_VOID_FUNC(pbl_heap_free, struct pbl_heap *, void *, uintptr_t);

#define FAKES(FAKE)       \
  FAKE(arch_heap_lock)    \
  FAKE(arch_heap_unlock)  \
  FAKE(pbl_heap_init)     \
  FAKE(pbl_heap_set_lock) \
  FAKE(pbl_heap_alloc)    \
  FAKE(pbl_heap_zalloc)   \
  FAKE(pbl_heap_calloc)   \
  FAKE(pbl_heap_realloc)  \
  FAKE(pbl_heap_strdup)   \
  FAKE(pbl_heap_free)

static struct pbl_heap *s_oom_heap;
static size_t s_oom_size;
static uintptr_t s_oom_caller;

[[noreturn]] void pbl_heap_oom(struct pbl_heap *heap, size_t size, uintptr_t caller) {
  s_oom_heap = heap;
  s_oom_size = size;
  s_oom_caller = caller;
  pbl_test_panic();
  abort();
}

static char s_mem[16];

PBL_TEST_SETUP(kernel_malloc) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  s_oom_heap = nullptr;
  s_oom_size = 0;
  s_oom_caller = 0;
}

PBL_TEST(kernel_malloc, init) {
  struct pbl_heap_lock lock;

  pbl_malloc_init();
  pbl_test_assert_eq(pbl_heap_init_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_heap_init_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_ptr_eq(pbl_heap_init_fake.arg1_val, &_heap_start);
  pbl_test_assert_ptr_eq(pbl_heap_init_fake.arg2_val, &_heap_end);
  pbl_test_assert(pbl_heap_init_fake.arg3_val);

  // The heap is locked through the arch.
  pbl_test_assert_eq(pbl_heap_set_lock_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_heap_set_lock_fake.arg0_val, pbl_malloc_heap());
  lock = pbl_heap_set_lock_fake.arg1_val;
  lock.lock(lock.ctx);
  pbl_test_assert_eq(arch_heap_lock_fake.call_count, 1);
  pbl_test_assert_eq(arch_heap_unlock_fake.call_count, 0);
  lock.unlock(lock.ctx);
  pbl_test_assert_eq(arch_heap_unlock_fake.call_count, 1);
}

PBL_TEST(kernel_malloc, alloc) {
  pbl_heap_alloc_fake.return_val = s_mem;
  pbl_test_assert_ptr_eq(pbl_malloc(12), s_mem);
  pbl_test_assert_ptr_eq(pbl_heap_alloc_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_eq(pbl_heap_alloc_fake.arg1_val, 12);
  pbl_test_assert(pbl_heap_alloc_fake.arg2_val != 0);

  pbl_test_assert_ptr_eq(pbl_malloc_check(3), s_mem);
  pbl_test_assert_eq(pbl_heap_alloc_fake.arg1_val, 3);

  pbl_test_assert_ptr_eq(__wrap_malloc(5), s_mem);
  pbl_test_assert_eq(pbl_heap_alloc_fake.arg1_val, 5);
  pbl_test_assert_eq(pbl_heap_alloc_fake.call_count, 3);

  // Without memory, only the checked variant stops.
  pbl_heap_alloc_fake.return_val = nullptr;
  pbl_test_assert_ptr_eq(pbl_malloc(12), nullptr);
  pbl_test_assert_ptr_eq(pbl_malloc_check(0), nullptr);
  pbl_test_assert_ptr_eq(s_oom_heap, nullptr);
  pbl_test_assert_panic(pbl_malloc_check(7));
  pbl_test_assert_ptr_eq(s_oom_heap, pbl_malloc_heap());
  pbl_test_assert_eq(s_oom_size, 7);
  pbl_test_assert_eq(s_oom_caller, pbl_heap_alloc_fake.arg2_val);
}

PBL_TEST(kernel_malloc, zalloc) {
  pbl_heap_zalloc_fake.return_val = s_mem;
  pbl_test_assert_ptr_eq(pbl_zalloc(4), s_mem);
  pbl_test_assert_ptr_eq(pbl_heap_zalloc_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_eq(pbl_heap_zalloc_fake.arg1_val, 4);
  pbl_test_assert_ptr_eq(pbl_zalloc_check(6), s_mem);
  pbl_test_assert_eq(pbl_heap_zalloc_fake.arg1_val, 6);

  pbl_heap_zalloc_fake.return_val = nullptr;
  pbl_test_assert_ptr_eq(pbl_zalloc(4), nullptr);
  pbl_test_assert_panic(pbl_zalloc_check(9));
  pbl_test_assert_eq(s_oom_size, 9);
}

PBL_TEST(kernel_malloc, calloc) {
  pbl_heap_calloc_fake.return_val = s_mem;
  pbl_test_assert_ptr_eq(pbl_calloc(2, 3), s_mem);
  pbl_test_assert_ptr_eq(pbl_heap_calloc_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_eq(pbl_heap_calloc_fake.arg1_val, 2);
  pbl_test_assert_eq(pbl_heap_calloc_fake.arg2_val, 3);
  pbl_test_assert_ptr_eq(pbl_calloc_check(4, 5), s_mem);
  pbl_test_assert_ptr_eq(__wrap_calloc(6, 7), s_mem);
  pbl_test_assert_eq(pbl_heap_calloc_fake.arg1_val, 6);
  pbl_test_assert_eq(pbl_heap_calloc_fake.arg2_val, 7);

  pbl_heap_calloc_fake.return_val = nullptr;
  pbl_test_assert_ptr_eq(pbl_calloc(2, 3), nullptr);
  pbl_test_assert_panic(pbl_calloc_check(4, 5));
  pbl_test_assert_eq(s_oom_size, 20);
}

PBL_TEST(kernel_malloc, realloc) {
  pbl_heap_realloc_fake.return_val = s_mem;
  pbl_test_assert_ptr_eq(pbl_realloc(&s_mem[1], 8), s_mem);
  pbl_test_assert_ptr_eq(pbl_heap_realloc_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_ptr_eq(pbl_heap_realloc_fake.arg1_val, &s_mem[1]);
  pbl_test_assert_eq(pbl_heap_realloc_fake.arg2_val, 8);
  pbl_test_assert(pbl_heap_realloc_fake.arg3_val != 0);

  pbl_test_assert_ptr_eq(__wrap_realloc(&s_mem[2], 9), s_mem);
  pbl_test_assert_ptr_eq(pbl_heap_realloc_fake.arg1_val, &s_mem[2]);
  pbl_test_assert_eq(pbl_heap_realloc_fake.arg2_val, 9);
}

PBL_TEST(kernel_malloc, strdup) {
  pbl_heap_strdup_fake.return_val = s_mem;
  pbl_test_assert_ptr_eq(pbl_strdup("abc"), s_mem);
  pbl_test_assert_ptr_eq(pbl_heap_strdup_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_str_eq(pbl_heap_strdup_fake.arg1_val, "abc");
  pbl_test_assert_ptr_eq(pbl_strdup_check("de"), s_mem);

  pbl_heap_strdup_fake.return_val = nullptr;
  pbl_test_assert_ptr_eq(pbl_strdup("abc"), nullptr);
  pbl_test_assert_panic(pbl_strdup_check("abcd"));
  pbl_test_assert_eq(s_oom_size, 5);
}

PBL_TEST(kernel_malloc, free) {
  pbl_free(s_mem);
  pbl_test_assert_eq(pbl_heap_free_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_heap_free_fake.arg0_val, pbl_malloc_heap());
  pbl_test_assert_ptr_eq(pbl_heap_free_fake.arg1_val, s_mem);
  pbl_test_assert(pbl_heap_free_fake.arg2_val != 0);

  __wrap_free(&s_mem[1]);
  pbl_test_assert_eq(pbl_heap_free_fake.call_count, 2);
  pbl_test_assert_ptr_eq(pbl_heap_free_fake.arg1_val, &s_mem[1]);
}
