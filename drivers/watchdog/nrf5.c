/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/watchdog/driver.h>
#include <pbl/drivers/watchdog/nrf5.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/nrf52_wdt.h>

static inline const struct pbl_watchdog_nrf5 *prv_nrf5(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_nrf5, wdt);
}

// Two 32.768 kHz cycles before the reset: only time for the callback to note where the CPU was
void pbl_watchdog_nrf5_irq_handler(const struct pbl_watchdog_nrf5 *nrf5) {
  if (nrf5->state->cb != nullptr) {
    nrf5->state->cb(nrf5->state->arg);
  }
}

static int prv_init(const struct pbl_watchdog *wdt) {
  const struct pbl_watchdog_nrf5 *nrf5 = prv_nrf5(wdt);

  // No effect if the bootloader already started it: a running WDT keeps its configuration.
  pbl_writel(pbl_readl(nrf5->base + NRF52_WDT_RREN_OFFSET) | WDT_RREN_RR(0),
             nrf5->base + NRF52_WDT_RREN_OFFSET);
  pbl_writel((32768ULL * CONFIG_WATCHDOG_TIMEOUT_MS) / 1000U, nrf5->base + NRF52_WDT_CRV_OFFSET);
  // Unlike the rest, the interrupt can be enabled while it runs
  pbl_writel(WDT_INT_TIMEOUT, nrf5->base + NRF52_WDT_INTENSET_OFFSET);
  pbl_irq_enable(nrf5->irq);

  pbl_writel(1U, nrf5->base + NRF52_WDT_TASKS_START_OFFSET);

  return 0;
}

static int prv_feed(const struct pbl_watchdog *wdt) {
  pbl_writel(WDT_RR_RELOAD, prv_nrf5(wdt)->base + NRF52_WDT_RR_OFFSET(0));

  return 0;
}

static bool prv_is_running(const struct pbl_watchdog *wdt) {
  return (pbl_readl(prv_nrf5(wdt)->base + NRF52_WDT_RUNSTATUS_OFFSET) & WDT_RUNSTATUS_RUNNING) !=
         0U;
}

static int prv_set_callback(const struct pbl_watchdog *wdt, pbl_watchdog_callback_t cb, void *arg) {
  const struct pbl_watchdog_nrf5 *nrf5 = prv_nrf5(wdt);

  pbl_irq_lock();
  nrf5->state->cb = cb;
  nrf5->state->arg = arg;
  pbl_irq_unlock();

  return 0;
}

const struct pbl_watchdog_ops pbl_watchdog_nrf5_ops = {
  .init = prv_init,
  .feed = prv_feed,
  .is_running = prv_is_running,
  .set_callback = prv_set_callback,
};

#include PBL_DT_INSTANCES(nordic_nrf52832_wdt)
