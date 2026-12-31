/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_MODDABLE_XIP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>

#include <pebble/core/pebble_tasks.h>

/*
 * 2-way set-associative flash-driver cache for nRF52840 Erratum [216].
 *
 * On nRF52840, switching between QSPI XIP I-bus instruction fetches and QSPI
 * XIP D-bus loads triggers IMPRECISERR BusFaults even when the D-bus load runs
 * from internal flash. Routing read-only .alloy data reads through a compact
 * SRAM cache backed by pbl_flash_read() (QSPI EasyDMA READSTART) avoids CPU
 * XIP D-bus traffic completely. Cache hits are served directly in xip_load.S;
 * misses fall through to the C slow path below.
 */

#define XIP_ALLOY_START CONFIG_MODDABLE_XIP_BASE
#define XIP_ALLOY_END   (CONFIG_MODDABLE_XIP_BASE + CONFIG_MODDABLE_XIP_SIZE)
#define XIP_FLASH_BASE  (CONFIG_MODDABLE_XIP_BASE - PART_ALLOY_OFFSET)

#define XIP_CACHE_SETS 16U
#define XIP_CACHE_WAYS 2U
#define XIP_LINE_SHIFT 6U
#define XIP_LINE_SIZE  (1U << XIP_LINE_SHIFT)
#define XIP_LINE_MASK  (XIP_LINE_SIZE - 1U)

static_assert((XIP_ALLOY_START & XIP_LINE_MASK) == 0U && (XIP_ALLOY_END & XIP_LINE_MASK) == 0U,
              "Alloy XIP region must be cache-line aligned");

// Layout is mirrored in xip_load.S for the inline cache-hit fast path.
struct xip_cache {
  uint32_t tags[XIP_CACHE_SETS][XIP_CACHE_WAYS];
  uint8_t PBL_ALIGNED(4) lines[XIP_CACHE_SETS][XIP_CACHE_WAYS][XIP_LINE_SIZE];
};

static_assert(offsetof(struct xip_cache, tags) == 0U, "xip_load.S assumes tags at offset 0");
static_assert(offsetof(struct xip_cache, lines) == 128U, "xip_load.S assumes lines at offset 128");
static_assert(sizeof(((struct xip_cache *)0)->tags[0]) == 8U, "xip_load.S assumes 8B per tag set");
static_assert(sizeof(((struct xip_cache *)0)->lines[0]) == 128U,
              "xip_load.S assumes 128B per line set");

struct xip_cache __xip_cache;
static uint8_t s_victim[XIP_CACHE_SETS];

static PBL_ALWAYS_INLINE const uint8_t *prv_fetch_line(uint32_t line_addr) {
  PBL_ASSERTN(pebble_task_get_current() == PebbleTask_App);
  const uint32_t set = (line_addr >> XIP_LINE_SHIFT) & (XIP_CACHE_SETS - 1U);
  if (__xip_cache.tags[set][0] == line_addr) {
    s_victim[set] = 1U;
    return __xip_cache.lines[set][0];
  }
  if (__xip_cache.tags[set][1] == line_addr) {
    s_victim[set] = 0U;
    return __xip_cache.lines[set][1];
  }
  const uint32_t way = s_victim[set];
  s_victim[set] = way ^ 1U;
  __xip_cache.tags[set][way] = 0U;
  const int ret =
      pbl_flash_read(FLASH, line_addr - XIP_FLASH_BASE, __xip_cache.lines[set][way], XIP_LINE_SIZE);
  PBL_ASSERTN(ret == 0);
  __xip_cache.tags[set][way] = line_addr;
  return __xip_cache.lines[set][way];
}

static void prv_read(uint32_t addr, void *dst, size_t len) {
  uint8_t *out = dst;
  while (len > 0U) {
    if (addr < XIP_ALLOY_START) {
      const size_t avail = XIP_ALLOY_START - addr;
      const size_t chunk = len < avail ? len : avail;
      memcpy(out, (const void *)(uintptr_t)addr, chunk);
      addr += chunk;
      out += chunk;
      len -= chunk;
      continue;
    }
    if (addr >= XIP_ALLOY_END) {
      memcpy(out, (const void *)(uintptr_t)addr, len);
      return;
    }
    const uint32_t line_addr = addr & ~XIP_LINE_MASK;
    const uint32_t off = addr & XIP_LINE_MASK;
    size_t chunk = XIP_LINE_SIZE - off;
    if (chunk > len) {
      chunk = len;
    }
    const uint8_t *line = prv_fetch_line(line_addr);
    memcpy(out, line + off, chunk);
    addr += chunk;
    out += chunk;
    len -= chunk;
  }
}

uint32_t __xip_c_ldr(uint32_t addr) {
  const uint32_t off = addr & XIP_LINE_MASK;
  if (addr >= XIP_ALLOY_START && addr < XIP_ALLOY_END && off <= (XIP_LINE_SIZE - 4U)) {
    const uint8_t *p = prv_fetch_line(addr & ~XIP_LINE_MASK) + off;
    uint32_t val;
    memcpy(&val, p, sizeof(val));
    return val;
  }
  uint32_t val;
  prv_read(addr, &val, sizeof(val));
  return val;
}

uint32_t __xip_c_ldrb(uint32_t addr) {
  if (addr >= XIP_ALLOY_START && addr < XIP_ALLOY_END) {
    return prv_fetch_line(addr & ~XIP_LINE_MASK)[addr & XIP_LINE_MASK];
  }
  return *(const volatile uint8_t *)(uintptr_t)addr;
}

int32_t __xip_c_ldrsb(uint32_t addr) {
  return (int8_t)__xip_c_ldrb(addr);
}

uint32_t __xip_c_ldrh(uint32_t addr) {
  const uint32_t off = addr & XIP_LINE_MASK;
  if (addr >= XIP_ALLOY_START && addr < XIP_ALLOY_END && off <= (XIP_LINE_SIZE - 2U)) {
    const uint8_t *p = prv_fetch_line(addr & ~XIP_LINE_MASK) + off;
    uint16_t val;
    memcpy(&val, p, sizeof(val));
    return val;
  }
  uint16_t val;
  prv_read(addr, &val, sizeof(val));
  return val;
}

int32_t __xip_c_ldrsh(uint32_t addr) {
  return (int16_t)__xip_c_ldrh(addr);
}

uint64_t __xip_c_ldrd(uint32_t addr) {
  const uint32_t off = addr & XIP_LINE_MASK;
  if (addr >= XIP_ALLOY_START && addr < XIP_ALLOY_END && off <= (XIP_LINE_SIZE - 8U)) {
    const uint8_t *p = prv_fetch_line(addr & ~XIP_LINE_MASK) + off;
    uint64_t val;
    memcpy(&val, p, sizeof(val));
    return val;
  }
  uint64_t val;
  prv_read(addr, &val, sizeof(val));
  return val;
}

void __xip_c_ldm(uint32_t addr, uint32_t *dst, uint32_t count) {
  prv_read(addr, dst, (size_t)count * sizeof(uint32_t));
}

#endif
