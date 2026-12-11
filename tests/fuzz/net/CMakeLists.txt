# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The network stack's receive path under libFuzzer, with the address and undefined behaviour
# sanitizers. Needs clang with its fuzzer runtime. See docs/development/tests/network.md.

cmake_minimum_required(VERSION 3.20)
project(fuzz_net C)

set(base ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
# Where tools/modules.py checks the modules out
set(PBL_MODULES_DIR ${base}/deps)

add_executable(fuzz_net_rx
  fuzz_net_rx.c
  ${base}/subsys/net/arp.c
  ${base}/subsys/net/buf.c
  ${base}/subsys/net/cksum.c
  ${base}/subsys/net/dhcpv4.c
  ${base}/subsys/net/dns.c
  ${base}/subsys/net/eth.c
  ${base}/subsys/net/icmpv4.c
  ${base}/subsys/net/icmpv6.c
  ${base}/subsys/net/iface.c
  ${base}/subsys/net/igmp.c
  ${base}/subsys/net/ipv4.c
  ${base}/subsys/net/ipv4ll.c
  ${base}/subsys/net/ipv6.c
  ${base}/subsys/net/mcast.c
  ${base}/subsys/net/mdns.c
  ${base}/subsys/net/mld.c
  ${base}/subsys/net/nd.c
  ${base}/subsys/net/ping.c
  ${base}/subsys/net/pmtu.c
  ${base}/subsys/net/random.c
  ${base}/subsys/net/socket.c
  ${base}/subsys/net/tcp.c
  ${base}/subsys/net/udp.c
)

target_include_directories(fuzz_net_rx PRIVATE
  ${base}/subsys/net
  ${base}/include
  ${base}/kernel/arch/posix/include
)

# Small tables, so that fuzzing fills and evicts them
target_compile_definitions(fuzz_net_rx PRIVATE
  CONFIG_NET_BUF_SIZE=1568
  CONFIG_NET_BUF_RX_COUNT=4
  CONFIG_NET_BUF_TX_COUNT=3
  CONFIG_NET_IFACES=2
  CONFIG_NET_ARP_ENTRIES=4
  CONFIG_NET_IPV6_ADDRS=3
  CONFIG_NET_IPV6_NEIGHBORS=3
  CONFIG_NET_IPV6_ROUTERS=2
  CONFIG_NET_IPV6_PREFIXES=2
  CONFIG_NET_SOCKETS=8
  CONFIG_NET_UDP_SOCKETS=2
  CONFIG_NET_TCP_CONNS=5
  CONFIG_NET_TCP_TX_BYTES=2048
  CONFIG_NET_TCP_RX_BYTES=2048
  CONFIG_NET_DNS_SERVERS=3
  CONFIG_NET_DNS_CACHE=2
  CONFIG_NET_PMTU_ENTRIES=2
  CONFIG_NET_MCAST_GROUPS=4
  CONFIG_NET_MDNS=1
  CONFIG_NET_MDNS_SERVICES=2
  CONFIG_NET_UDP_RX_BYTES=2048
  CONFIG_NET_LOG_LEVEL=0
)

set(sanitizers -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all)
target_compile_options(fuzz_net_rx PRIVATE -std=c23 -g -O1 -Wall -Werror ${sanitizers})
target_link_options(fuzz_net_rx PRIVATE ${sanitizers})

add_executable(fuzz_dns
  fuzz_dns.c
  ${base}/subsys/net/cksum.c
  ${base}/subsys/net/dns.c
)
target_include_directories(fuzz_dns PRIVATE
  ${base}/subsys/net
  ${base}/include
  ${base}/kernel/arch/posix/include
)
get_target_property(net_defines fuzz_net_rx COMPILE_DEFINITIONS)
target_compile_definitions(fuzz_dns PRIVATE ${net_defines})
target_compile_options(fuzz_dns PRIVATE -std=c23 -g -O1 -Wall -Werror ${sanitizers})
target_link_options(fuzz_dns PRIVATE ${sanitizers})

add_executable(fuzz_http
  fuzz_http.c
  ${base}/subsys/net/addr.c
  ${base}/subsys/net/http.c
  ${base}/subsys/net/stream.c
)
target_include_directories(fuzz_http PRIVATE
  ${base}/subsys/net
  ${base}/include
  ${base}/kernel/arch/posix/include
)
target_compile_definitions(fuzz_http PRIVATE ${net_defines}
  CONFIG_NET_HTTP_LINE_LEN=128
  CONFIG_NET_HTTP_SERVER_HEADERS_LEN=128
  CONFIG_NET_HTTP_USER_AGENT="fuzz"
  CONFIG_NET_HTTP_SERVER_TIMEOUT_MS=10000
)
target_compile_options(fuzz_http PRIVATE -std=c23 -g -O1 -Wall -Werror ${sanitizers})
target_link_options(fuzz_http PRIVATE ${sanitizers})

add_executable(fuzz_mqtt
  fuzz_mqtt.c
  ${base}/subsys/net/addr.c
  ${base}/subsys/net/mqtt.c
)
target_include_directories(fuzz_mqtt PRIVATE
  ${base}/subsys/net
  ${base}/include
  ${base}/kernel/arch/posix/include
)
target_compile_definitions(fuzz_mqtt PRIVATE ${net_defines}
  CONFIG_NET_MQTT_CLIENTS=1
  CONFIG_NET_MQTT_RX_LEN=256
)
target_compile_options(fuzz_mqtt PRIVATE -std=c23 -g -O1 -Wall -Werror ${sanitizers})
target_link_options(fuzz_mqtt PRIVATE ${sanitizers})

get_target_property(net_sources fuzz_net_rx SOURCES)
list(REMOVE_ITEM net_sources fuzz_net_rx.c)
add_executable(fuzz_ppp
  fuzz_ppp.c
  ${net_sources}
  ${base}/subsys/net/ppp.c
  ${PBL_MODULES_DIR}/mbedtls/library/md5.c
  ${PBL_MODULES_DIR}/mbedtls/library/platform_util.c
)
target_include_directories(fuzz_ppp PRIVATE
  ${base}/subsys/net
  ${base}/include
  ${base}/kernel/arch/posix/include
  ${PBL_MODULES_DIR}/mbedtls/include
  ${base}/third_party/mbedtls/include
)
target_compile_definitions(fuzz_ppp PRIVATE ${net_defines}
  MBEDTLS_CONFIG_FILE="pbl_mbedtls_config.h"
  CONFIG_NET_PPP_CHAP=1
  CONFIG_NET_PPP_RX_RING_SIZE=64
  CONFIG_NET_PPP_TX_QUEUE=2
)
target_compile_options(fuzz_ppp PRIVATE -std=c23 -g -O1 -Wall -Werror ${sanitizers})
target_link_options(fuzz_ppp PRIVATE ${sanitizers})
