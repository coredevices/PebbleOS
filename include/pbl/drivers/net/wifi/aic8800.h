/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/**
 * @file
 * @brief AIC8800D80 family SDIO Wi-Fi controllers
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/mmc.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/drivers/mmc/sdio.h>
#include <pbl/drivers/net/wifi.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>

/**
 * @addtogroup drivers_wifi
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_WIFI_AIC8800_TX_BUF_SIZE 2048U

struct pbl_wifi_aic8800_state {
  struct pbl_sdio_card card;
  struct pbl_thread thread;
  struct pbl_sem event;
  struct pbl_mutex tx_lock;
  struct pbl_mutex cmd_lock;
  struct pbl_mutex rx_lock;
  struct pbl_sem cfm;
  void *cfm_buf;
  size_t cfm_size;
  int cfm_len;
  uint16_t cfm_id;
  uint16_t rx_head;
  uint16_t rx_tail;
  uint16_t rx_used;
  bool thread_started;
  volatile bool running;
  volatile bool poll;
  bool connected;
  uint16_t listen_interval;
  bool scanning;
  volatile bool ps;
  bool asleep;
  uint32_t active_ms;
  uint8_t addr[PBL_WIFI_ADDR_LEN];
  uint8_t user_addr[PBL_WIFI_ADDR_LEN];
  bool user_addr_set;
  int8_t signal_threshold;
  uint8_t vif;
  uint8_t ap;
};

extern const struct pbl_wifi_ops pbl_wifi_aic8800_ops;
/** @endcond */

/** @brief AIC8800D80 family Wi-Fi controller. */
struct pbl_wifi_aic8800 {
  /** Wi-Fi controller. */
  struct pbl_wifi wifi;
  /** SDIO host the controller is on. */
  const struct pbl_mmc_host *host;
  /** Optional enable output, active while the controller is started. */
  struct pbl_gpio enable;
  /** Runtime state. */
  struct pbl_wifi_aic8800_state *state;
  /** Buffer of the bus writes. */
  uint8_t *tx;
  /** Buffer of the bus reads. */
  uint8_t *rx;
  /** Received frames waiting for the user. */
  uint8_t *fifo;
  /** Stack of the thread. */
  void *stack;
  /** Size of the stack, in bytes. */
  size_t stack_size;
};

/**
 * @brief Define an AIC8800D80 family Wi-Fi controller.
 *
 * @param sym Symbol of the controller.
 * @param _host SDIO host the controller is on.
 * @param _enable Enable output, from PBL_GPIO(), or unconnected.
 */
#define PBL_WIFI_AIC8800_DEFINE(sym, _host, _enable)                                        \
  PBL_WIFI_STATE_DEFINE(sym);                                                               \
  static struct pbl_wifi_aic8800_state sym##_aic8800_state;                                 \
  static uint8_t sym##_tx[PBL_WIFI_AIC8800_TX_BUF_SIZE] PBL_ALIGNED(PBL_MMC_DATA_ALIGN);    \
  static uint8_t sym##_rx[CONFIG_WIFI_AIC8800_RX_BUF_SIZE] PBL_ALIGNED(PBL_MMC_DATA_ALIGN); \
  static uint8_t sym##_fifo[CONFIG_WIFI_AIC8800_RX_FIFO_SIZE];                              \
  PBL_KERNEL_STACK_DEFINE(sym##_stack, CONFIG_WIFI_AIC8800_STACK_SIZE);                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_wifi_aic8800, struct pbl_wifi, wifi) = {              \
    .wifi = PBL_WIFI_INIT(sym, "wifi", &(_host)->dev, &pbl_wifi_aic8800_ops),               \
    .host = (_host),                                                                        \
    .enable = _enable,                                                                      \
    .state = &sym##_aic8800_state,                                                          \
    .tx = sym##_tx,                                                                         \
    .rx = sym##_rx,                                                                         \
    .fifo = sym##_fifo,                                                                     \
    .stack = sym##_stack,                                                                   \
    .stack_size = sizeof(sym##_stack),                                                      \
  }

/** @} */
