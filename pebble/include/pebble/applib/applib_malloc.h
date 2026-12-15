/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

//! @file applib_malloc.h
//! Allocations on the heap of the process applib runs for.

//! Allocate memory for applib for a given size
void *applib_malloc(size_t size);

//! Allocate memory for applib for a given size and zero the buffer
void *applib_zalloc(size_t size);

//! Allocate a zeroed array for applib; NULL if count * size overflows
void *applib_calloc(size_t count, size_t size);

//! Allocate memory for applib, returning NULL on failure even in system code
void *applib_malloc_try(size_t size);

//! Allocate zeroed memory for applib, returning NULL on failure even in system code
void *applib_zalloc_try(size_t size);

//! Reallocate memory previously allocated using applib_malloc
void *applib_realloc(void *ptr, size_t size);

//! Deallocate memory previously allocated using applib_malloc
void applib_free(void *ptr);

//! The size of an object for the running process: @p actual for the system, else the size
//! the app's SDK expects (0 if the object does not exist in it).
size_t applib_type_size_get(size_t actual, size_t size_2x, size_t size_3x);

//! Allocate applib_type_size_get() bytes, zeroed if @p zero.
void *applib_type_alloc(size_t actual, size_t size_2x, size_t size_3x, bool zero);

// Host builds have other type sizes; 2.x apps only run on black and white rectangular displays.
#if defined(CONFIG_ARCH_POSIX)
#define APPLIB_TYPE_SIZE_CHECK_(T, size_2x, size_3x) static_assert(true, "")
#else
#if defined(CONFIG_PLATFORM_COLOR) || defined(CONFIG_PLATFORM_ROUND)
#define APPLIB_TYPE_SIZE_CHECK_2X_(T, size_2x) static_assert(true, "")
#else
#define APPLIB_TYPE_SIZE_CHECK_2X_(T, size_2x) \
  static_assert((size_2x) == 0 || sizeof(T) <= (size_2x), "<" #T "> is too large for 2.x")
#endif
#define APPLIB_TYPE_SIZE_CHECK_(T, size_2x, size_3x) \
  APPLIB_TYPE_SIZE_CHECK_2X_(T, size_2x);            \
  static_assert((size_3x) == 0 || sizeof(T) <= (size_3x), "<" #T "> is too large for 3.x")
#endif

//! Declare the size apps built with each SDK get for type @p T, 0 if it does not exist there.
//! These sizes are part of the app ABI: they never grow, or apps that fit before run out of
//! memory, and @p T must stay within them.
#define APPLIB_TYPE_SIZE(T, size_2x, size_3x) \
  enum {                                      \
    T##__applib_size_2x = (size_2x),          \
    T##__applib_size_3x = (size_3x)           \
  };                                          \
  APPLIB_TYPE_SIZE_CHECK_(T, size_2x, size_3x)

#define APPLIB_TYPE_ARGS_(T) sizeof(T), T##__applib_size_2x, T##__applib_size_3x

//! Allocate the appropriate amount of memory for the given type.
#define applib_type_malloc(T) applib_type_alloc(APPLIB_TYPE_ARGS_(T), false)

//! Allocate the appropriate amount of memory for the given type and zero it.
#define applib_type_zalloc(T) applib_type_alloc(APPLIB_TYPE_ARGS_(T), true)

//! Get the size we should allocate for the given type.
#define applib_type_size(T) applib_type_size_get(APPLIB_TYPE_ARGS_(T))
