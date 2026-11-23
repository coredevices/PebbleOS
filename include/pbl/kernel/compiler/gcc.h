/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/** @cond INTERNAL_HIDDEN */

#define PBL_ALWAYS_INLINE_IMPL          inline __attribute__((__always_inline__))
#define PBL_NOINLINE_IMPL               __attribute__((__noinline__))
#define PBL_NAKED_IMPL                  __attribute__((__naked__))
#define PBL_CONST_FUNC_IMPL             __attribute__((__const__))
#define PBL_PURE_FUNC_IMPL              __attribute__((__pure__))
#define PBL_OPTIMIZE_IMPL(level)        __attribute__((__optimize__(level)))
#define PBL_FORMAT_PRINTF_IMPL(fmt, va) __attribute__((__format__(__printf__, fmt, va)))
#define PBL_CLEANUP_IMPL(func)          __attribute__((__cleanup__(func)))
#define PBL_PACKED_IMPL                 __attribute__((__packed__))
#define PBL_ALIGNED_IMPL(bytes)         __attribute__((__aligned__(bytes)))
#define PBL_USED_IMPL                   __attribute__((__used__))
#define PBL_WEAK_IMPL                   __attribute__((__weak__))
#define PBL_ALIAS_IMPL(sym)             __attribute__((__alias__(sym)))
#define PBL_EXTERNALLY_VISIBLE_IMPL     __attribute__((__externally_visible__))
#define PBL_SECTION_IMPL(name)          __attribute__((__section__(name)))
#define PBL_NOCOMMON_IMPL               __attribute__((__nocommon__))
#define PBL_LIKELY_IMPL(x)              __builtin_expect(!!(x), 1)
#define PBL_UNLIKELY_IMPL(x)            __builtin_expect(!!(x), 0)
#define PBL_TYPES_COMPATIBLE_IMPL(a, b) __builtin_types_compatible_p(a, b)
#define PBL_CHOOSE_EXPR_IMPL(c, a, b)   __builtin_choose_expr(c, a, b)
#define PBL_CLZ_IMPL(x)                 __builtin_clz(x)
#define PBL_CLZ64_IMPL(x)               __builtin_clzll(x)
#define PBL_CTZ_IMPL(x)                 __builtin_ctz(x)
#define PBL_POPCOUNT_IMPL(x)            __builtin_popcount(x)
#define PBL_BSWAP16_IMPL(x)             __builtin_bswap16(x)
#define PBL_BSWAP32_IMPL(x)             __builtin_bswap32(x)
#define PBL_BSWAP64_IMPL(x)             __builtin_bswap64(x)

#define PBL_NO_SANITIZE_ADDRESS_IMPL __attribute__((__no_sanitize_address__))

#ifdef __EMSCRIPTEN__
// WebAssembly has no return address to read; Emscripten's emulation walks
// the JavaScript stack, slowly.
#define PBL_RETURN_ADDRESS_IMPL(level) ((void *)0)
#else
#define PBL_RETURN_ADDRESS_IMPL(level) __builtin_return_address(level)
#endif

/** @endcond */
