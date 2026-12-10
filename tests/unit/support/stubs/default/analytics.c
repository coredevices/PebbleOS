/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/compiler.h>

PBL_WEAK void pbl_analytics_init(void) {
}

PBL_WEAK void sys_pbl_analytics_set_signed(const struct pbl_analytics_metric *key,
                                           int32_t signed_value) {
}

PBL_WEAK void sys_pbl_analytics_set_unsigned(const struct pbl_analytics_metric *key,
                                             uint32_t unsigned_value) {
}

PBL_WEAK void sys_pbl_analytics_set_string(const struct pbl_analytics_metric *key,
                                           const char *value) {
}

PBL_WEAK void sys_pbl_analytics_timer_start(const struct pbl_analytics_metric *key) {
}

PBL_WEAK void sys_pbl_analytics_timer_stop(const struct pbl_analytics_metric *key) {
}

PBL_WEAK void sys_pbl_analytics_add(const struct pbl_analytics_metric *key, int32_t amount) {
}
