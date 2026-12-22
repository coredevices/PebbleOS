# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(net_defines
  CONFIG_NET_BUF_SIZE=1568
  CONFIG_NET_BUF_RX_COUNT=4
  CONFIG_NET_BUF_TX_COUNT=3
  CONFIG_NET_IFACES=2
  CONFIG_NET_ARP_ENTRIES=4
  CONFIG_NET_IPV6_ADDRS=3
  CONFIG_NET_IPV6_NEIGHBORS=3
  CONFIG_NET_IPV6_ROUTERS=2
  CONFIG_NET_IPV6_PREFIXES=2
  CONFIG_NET_SOCKETS=4
  CONFIG_NET_UDP_SOCKETS=3
  CONFIG_NET_TCP_CONNS=3
  CONFIG_NET_TCP_TX_BYTES=2048
  CONFIG_NET_TCP_RX_BYTES=2048
  CONFIG_NET_DNS_SERVERS=3
  CONFIG_NET_DNS_CACHE=2
  CONFIG_NET_PMTU_ENTRIES=2
  CONFIG_NET_MCAST_GROUPS=3
  CONFIG_NET_UDP_RX_BYTES=2048
  CONFIG_NET_LOG_LEVEL=0
)

set(net_stack_sources
  subsys/net/addr.c
  subsys/net/arp.c
  subsys/net/buf.c
  subsys/net/cksum.c
  subsys/net/dhcpv4.c
  subsys/net/dns.c
  subsys/net/eth.c
  subsys/net/icmpv4.c
  subsys/net/icmpv6.c
  subsys/net/iface.c
  subsys/net/igmp.c
  subsys/net/ipv4.c
  subsys/net/ipv4ll.c
  subsys/net/ipv6.c
  subsys/net/mcast.c
  subsys/net/mld.c
  subsys/net/nd.c
  subsys/net/ping.c
  subsys/net/pmtu.c
  subsys/net/random.c
  subsys/net/socket.c
  subsys/net/tcp.c
  subsys/net/udp.c
)

pbl_unit_test(test_net_util
  SOURCES
    subsys/net/addr.c
    subsys/net/buf.c
    subsys/net/cksum.c
    subsys/net/random.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_ipv4
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_ipv4ll
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_ipv6
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_udp
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_tcp
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_dhcp
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_dhcp_server
  SOURCES
    ${net_stack_sources}
    subsys/net/dhcp_server.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
    CONFIG_NET_DHCP_SERVER=1
    CONFIG_NET_DHCP_SERVER_LEASES=4
)

pbl_unit_test(test_net_dns
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_sntp
  SOURCES
    ${net_stack_sources}
    subsys/net/sntp.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_multi
  SOURCES
    ${net_stack_sources}
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_loopback
  SOURCES
    ${net_stack_sources}
    subsys/net/loopback.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
)

pbl_unit_test(test_net_bsd
  SOURCES
    ${net_stack_sources}
    subsys/net/bsd.c
    subsys/net/loopback.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
    CONFIG_NET_BSD_SOCKETS=1
    CONFIG_NET_BSD_RESOLVE_TIMEOUT_MS=1000
)

pbl_unit_test(test_net_mdns
  SOURCES
    ${net_stack_sources}
    subsys/net/mdns.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
    CONFIG_NET_MDNS=1
    CONFIG_NET_MDNS_SERVICES=2
)

pbl_unit_test(test_net_core
  SOURCES
    ${net_stack_sources}
    subsys/net/core.c
    subsys/net/loopback.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_defines}
    CONFIG_ETHERNET=1
    CONFIG_NET_LOOPBACK=1
    CONFIG_NET_THREAD_STACK_SIZE=1024
    CONFIG_NET_THREAD_PRIO=1
)

pbl_unit_test(test_net_ppp
  SOURCES
    ${net_stack_sources}
    subsys/net/ppp.c
    third_party/mbedtls/mbedtls/library/md5.c
    third_party/mbedtls/mbedtls/library/platform_util.c
  INCLUDES
    subsys/net
    third_party/mbedtls/mbedtls/include
    third_party/mbedtls/include
  DEFINES
    ${net_defines}
    "MBEDTLS_CONFIG_FILE=\"pbl_mbedtls_config.h\""
    CONFIG_NET_PPP_CHAP=1
    CONFIG_NET_PPP_RX_RING_SIZE=4096
    CONFIG_NET_PPP_TX_QUEUE=2
)

# The application protocols, over sockets whose peer the test scripts
set(net_app_defines
  CONFIG_NET_TLS=1
  CONFIG_NET_LOG_LEVEL=0
)

pbl_unit_test(test_net_http
  SOURCES
    subsys/net/addr.c
    subsys/net/http.c
    subsys/net/stream.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_app_defines}
    CONFIG_NET_HTTP_LINE_LEN=512
    CONFIG_NET_HTTP_SERVER_HEADERS_LEN=512
    CONFIG_NET_HTTP_SERVER_TIMEOUT_MS=10000
    "CONFIG_NET_HTTP_USER_AGENT=\"PebbleOS\""
)

pbl_unit_test(test_net_mqtt
  SOURCES
    subsys/net/addr.c
    subsys/net/mqtt.c
  INCLUDES
    subsys/net
  DEFINES
    ${net_app_defines}
    CONFIG_NET_MQTT_CLIENTS=1
    CONFIG_NET_MQTT_RX_LEN=64
)

# TLS sessions with a peer in memory, mbedTLS on both ends
file(GLOB mbedtls_sources CONFIGURE_DEPENDS ${PBL_BASE}/third_party/mbedtls/mbedtls/library/*.c)

pbl_unit_test(test_net_tls
  SOURCES
    subsys/net/tls.c
    ${mbedtls_sources}
  INCLUDES
    subsys/net
    third_party/mbedtls/mbedtls/include
    third_party/mbedtls/mbedtls/library
    third_party/mbedtls/include
  DEFINES
    ${net_app_defines}
    CONFIG_NET_TLS_SESSIONS=2
    CONFIG_NET_TLS_IN_LEN=16384
    CONFIG_NET_TLS_OUT_LEN=4096
    "MBEDTLS_CONFIG_FILE=\"pbl_mbedtls_config.h\""
  COMPILE_OPTIONS
    -Wno-unused-but-set-variable
    -Wno-array-bounds
)
