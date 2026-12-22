# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(
  addr.c
  arp.c
  buf.c
  cksum.c
  dhcpv4.c
  dns.c
  core.c
  eth.c
  icmpv4.c
  icmpv6.c
  iface.c
  igmp.c
  ipv4.c
  ipv4ll.c
  ipv6.c
  mcast.c
  mld.c
  nd.c
  ping.c
  pmtu.c
  random.c
  socket.c
  tcp.c
  udp.c
)
pbl_library_sources_ifdef(CONFIG_NET_BSD_SOCKETS bsd.c)
if(CONFIG_NET_BSD_SOCKETS)
  # The standard socket headers, for what links to it
  add_library(pbl_net_bsd INTERFACE)
  target_include_directories(pbl_net_bsd INTERFACE ${PBL_BASE}/include/pbl/net/bsd)
endif()
pbl_library_sources_ifdef(CONFIG_NET_LOOPBACK loopback.c)
pbl_library_sources_ifdef(CONFIG_NET_DHCP_SERVER dhcp_server.c)
pbl_library_sources_ifdef(CONFIG_NET_MDNS mdns.c)
pbl_library_sources_ifdef(CONFIG_NET_PPP ppp.c)
pbl_library_sources_ifdef(CONFIG_NET_WIFI wifi.c)
pbl_library_sources_ifdef(CONFIG_NET_SNTP sntp.c)
pbl_library_sources_ifdef(CONFIG_NET_TLS tls.c)
pbl_library_sources_ifdef(CONFIG_NET_STREAM stream.c)
pbl_library_sources_ifdef(CONFIG_NET_HTTP http.c)
pbl_library_sources_ifdef(CONFIG_NET_MQTT mqtt.c)
pbl_library_sources_ifdef(CONFIG_NET_SHELL shell.c)
