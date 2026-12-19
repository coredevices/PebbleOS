/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/esc/driver.h>
#include <pbl/ethercat/ethercat.h>

extern const struct pbl_esc ef_esc;
extern uint8_t ef_mem[0x2000];
extern uint32_t ef_events;
extern bool ef_irq_enabled;

void ef_reset(const struct pbl_ethercat_device *dev);
void ef_sleep(uint32_t ms);
void ef_raise(uint32_t events);
uint8_t ef_status(void);
uint16_t ef_status_code(void);
void ef_request(uint8_t control);
void ef_sm(uint8_t n, uint16_t start, uint16_t len, uint8_t control, bool enable);
void ef_config_mbx(void);
void ef_config_pd(uint16_t out_len, uint16_t in_len);
void ef_mbx_put(uint8_t type, uint8_t cnt, const uint8_t *data, uint16_t len);
const uint8_t *ef_mbx_take(void);
bool ef_mbx_full(void);
void ef_to_preop(void);
