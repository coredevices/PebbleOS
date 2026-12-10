# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_analytics
  SOURCES
    kernel/build_id.c
    subsys/analytics/analytics.c
  DEFINES
    CONFIG_ANALYTICS=1
)
