# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(net_defines
  CONFIG_NET_BUF_SIZE=1568
  CONFIG_NET_BUF_RX_COUNT=4
  CONFIG_NET_BUF_TX_COUNT=3
  CONFIG_NET_LOG_LEVEL=0
)

pbl_clar_test(test_net_util
  SOURCES
    subsys/net/buf.c
    subsys/net/cksum.c
    subsys/net/random.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

