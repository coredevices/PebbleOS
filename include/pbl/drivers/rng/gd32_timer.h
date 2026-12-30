/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/crypto/sha256.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/rng/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_rng_gd32_timer GD32 TIMER
 * @ingroup drivers_rng
 * @brief Random number generator on a GD32 TIMER that captures the 40 kHz oscillator.
 *
 * For the SoCs without a random number generator. The fourth channel of TIMER4 can capture the
 * edges of the internal 40 kHz RC oscillator, which runs free of the clock the timer counts: the
 * period measured varies by a few counts from one edge to the next. A seed is the SHA-256 of 1024
 * such periods, credited a quarter of a bit each, and the words read come from hashing it on. The
 * timer only runs to seed, before the first word and every 128 KiB read: its interrupt takes the
 * periods, for some 25 ms, while the reader sleeps.
 *
 * A seed is refused, and the read fails, unless every period is that of an oscillator of 20 to
 * 60 kHz, fewer than 81 in a row are equal and fewer than 915 equal the first: the cutoffs of the
 * repetition count and adaptive proportion tests of NIST SP 800-90B for the entropy credited, at
 * one false alarm in 2^20. The entropy of the oscillator is not characterized by its vendor.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_RNG_GD32_TIMER__SEED_PERIODS 1024U

struct pbl_rng_gd32_timer_state {
  struct pbl_mutex lock;
  struct pbl_sem done;
  /** The capture in progress: the periods still to take, after those to skip. */
  uint16_t periods[PBL_RNG_GD32_TIMER__SEED_PERIODS];
  uint32_t prev;
  uint32_t skip;
  uint32_t left;
  uint8_t key[PBL_SHA256_DIGEST_SIZE];
  uint32_t out[PBL_SHA256_DIGEST_SIZE / sizeof(uint32_t)];
  uint32_t avail;
  uint32_t blocks;
  bool seeded;
};
/** @endcond */

/** @brief Random number generator. */
struct pbl_rng_gd32_timer {
  /** Random number generator. */
  struct pbl_rng rng;
  /** Runtime state. */
  struct pbl_rng_gd32_timer_state *state;
  /** Registers of the timer. */
  uintptr_t base;
  /** Interrupt of the timer. */
  pbl_irq_t irq;
  /** Registers of the AFIO, which connects the oscillator to the channel. */
  uintptr_t afio;
  /** Clock of the timer. */
  struct pbl_clk clk;
  /** The 40 kHz oscillator. */
  struct pbl_clk osc;
  /** Clock of the AFIO. */
  struct pbl_clk afio_clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rng_ops pbl_rng_gd32_timer_ops;

void pbl_rng_gd32_timer_irq_handler(const struct pbl_rng_gd32_timer *rng);
/** @endcond */

/**
 * @brief Define a random number generator.
 *
 * @param sym Symbol of the instance.
 * @param _name Device name.
 * @param _base Registers of the timer.
 * @param _irq Interrupt of the timer.
 * @param _clk Clock of the timer, from PBL_CLK().
 * @param _osc The 40 kHz oscillator, from PBL_CLK().
 * @param _afio Registers of the AFIO.
 * @param _afio_clk Clock of the AFIO, from PBL_CLK().
 */
#define PBL_RNG_GD32_TIMER_DEFINE(sym, _name, _base, _irq, _clk, _osc, _afio, _afio_clk)    \
  PBL_RNG_STATE_DEFINE(sym);                                                                \
  static struct pbl_rng_gd32_timer_state sym##_gd32_timer_state;                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rng_gd32_timer, struct pbl_rng, rng) = {              \
    .rng = PBL_RNG_INIT(sym, _name, nullptr, &pbl_rng_gd32_timer_ops),                      \
    .state = &sym##_gd32_timer_state,                                                       \
    .base = (_base),                                                                        \
    .irq = (_irq),                                                                          \
    .afio = (_afio),                                                                        \
    .clk = _clk,                                                                            \
    .osc = _osc,                                                                            \
    .afio_clk = _afio_clk,                                                                  \
  };                                                                                        \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_RNG_GD32_TIMER_IRQ_PRIO, pbl_rng_gd32_timer_irq_handler, \
                      &sym##_inst, 0)

/** @} */
