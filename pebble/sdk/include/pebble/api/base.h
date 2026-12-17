/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

//! @internal
//! Binds a declaration to the jump table slot added at revision @p rev, which supersedes an older
//! slot of the same name (see pebble/sdk/exports.tbl). The firmware defines the function under
//! its name.
#if defined(PBL_SDK_HEADERS)
#define PBL_SDK_SYMBOL(name, rev) __asm__(#name "__rev" #rev)
#else
#define PBL_SDK_SYMBOL(name, rev)
#endif

#if defined(PBL_SDK_HEADERS)

//! @brief Fail the build if the argument is not an array.
//!
//! A pointer, such as an array parameter, has the type of its first element's address; an array
//! does not.
//!
//! @param array Expression to check.
//! @return 0, as a constant expression.
#define IS_ARRAY(array)                                                                       \
  ((int)sizeof(struct {                                                                       \
    _Static_assert(!__builtin_types_compatible_p(__typeof__(array), __typeof__(&(array)[0])), \
                   "argument must be an array");                                              \
  }))

//! @brief Get the number of elements of an array.
//!
//! Fails the build if @p array is a pointer.
//!
//! @param array Array.
//! @return Number of elements, as a constant expression.
#define ARRAY_LENGTH(array) ((size_t)(IS_ARRAY(array) + sizeof(array) / sizeof((array)[0])))

struct tm;
typedef struct tm tm;

//! Determine whether a variable is signed or not.
//! @param var The variable to evaluate.
//! @return true if the variable is signed.
#define IS_SIGNED(var)                                                                          \
  (__builtin_choose_expr(                                                                       \
      __builtin_types_compatible_p(__typeof__(var), unsigned char), false,                      \
      __builtin_choose_expr(                                                                    \
          __builtin_types_compatible_p(__typeof__(var), unsigned short), false,                 \
          __builtin_choose_expr(                                                                \
              __builtin_types_compatible_p(__typeof__(var), unsigned int), false,               \
              __builtin_choose_expr(                                                            \
                  __builtin_types_compatible_p(__typeof__(var), unsigned long), false,          \
                  __builtin_choose_expr(                                                        \
                      __builtin_types_compatible_p(__typeof__(var), unsigned long long), false, \
                      true))))))

#endif // PBL_SDK_HEADERS
