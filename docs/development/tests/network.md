# Network tests

The network tests run the TCP/IP stack as a native build on a Linux TAP
interface and check it against the host's own stack and tools: `ping`,
a router advertisement daemon, and hand-made packets sent with
[Scapy](https://scapy.net). They live in `tests/conformance/net/`, written in
Python with [pytest](https://docs.pytest.org).

## Running them

The tests need Linux and the right to create network interfaces, so they run
in a container with a network of its own, which leaves the host's alone. On
Linux or macOS, with Docker:

```shell
tests/conformance/net/run.sh
```

The script builds the container's image, then builds `tests/conformance/net/app` for
`native` with the address and undefined behaviour sanitizers, and runs
pytest; arguments go to pytest, such as `-k slaac` or `-x`. The build is
kept in a Docker volume between runs.

## How they work

Each test creates the `tap0` interface, with `192.0.2.1/24` on the host side,
and starts the stack on it with the `-e` option of the native build (see
{doc}`../emulation/native_simulator`). The test application takes
`192.0.2.2/24`, runs UDP and TCP echo services on port 7 over both families,
connects back over TCP to the port a datagram `connect PORT` names, takes its
IPv4 configuration from DHCP on a datagram `dhcp`, resolves the name of a
datagram `resolve NAME 4|6`, asks the sender's NTP server for the time on a
datagram `sntp`, setting its clock from it, sets the keepalive of its TCP
echo service on a datagram `keepalive IDLE INTERVAL COUNT`, and prints its IPv4 configuration
and IPv6 addresses whenever they change, which the tests wait on. `dnsmasq`
serves DHCP and DNS for the tests of those, and `chronyd` NTP, without touching
the host's clock.

For TLS, the tests make a CA and certificates with the `cryptography` package
and hand them to the application in datagrams `tlsput ca|cert|key PEM`. A
datagram `tls PORT NAME` connects back over TLS, checking the server is `NAME`,
and port 4433 takes TLS sessions and echoes them. The clock is set over NTP
first, as certificates are checked against it.

For HTTP, a datagram `http METHOD URL [BODY]` makes a request and answers with
its result, status, body length and hash, a `BODY` of `@BYTES` or
`@BYTES,chunks` being given in pieces, and ports 8080 and 8443 serve HTTP
and HTTPS. The tests run Python's HTTP server for the client, answering with
each body framing, and raw sockets for malformed messages either way; a
datagram `dns` has the stack resolve names with `dnsmasq` on the host. The stack's MAC address is derived from the interface name.

Tests that watch the traffic sniff the interface with Scapy, and those that
need a router run `radvd` on it, advertising `2001:db8:1::/64`. The host is
the IPv4 gateway of the application, which answers a datagram `stats` with its
counters. The path MTU tests put a host behind it in a network namespace,
held by a process and reached through a veth pair, and have the host forward
at most 1000 bytes of IPv4 or 1280 bytes of IPv6 to it; namespaces need the
`SYS_ADMIN` capability in the container.

For multicast, datagrams `join GROUP` and `leave GROUP` have the echo service
of the group's family join or leave it, and `mcast GROUP PORT TEXT` sends to
it. The tests send to groups from the host's stack, listen on them, and play
the router with IGMP queries, checking the IGMP and MLD reports by sniffing.

For Multicast DNS, a datagram `mdns HOST` starts the responder as `HOST`,
advertising the HTTP server, and `mdnshost` answers with the name it has. The
tests browse and resolve it with the `zeroconf` package, query it as a legacy
querier would, and claim its name, both while it probes and after it
announces.

For MQTT, datagrams `mqttconn`, `mqttsub`, `mqttunsub`, `mqttpub` and
`mqttdisc` drive a client, which prints the messages it gets. The tests run
`mosquitto` on the host as the broker, over TCP and TLS, and publish and
subscribe with its command line clients.

For the BSD socket API, a thread of the application runs services written
for it alone, with the standard headers: an echo service on port 5007, over
UDP and TCP, which waits in `select()`, and datagrams `connect HOST PORT TEXT`,
`nbconnect HOST PORT TEXT` and `quiet HOST PORT`, which have it resolve a
host, connect to it, waiting or not, and answer with what it got back.

For the PPP link, the tests join two pseudo-terminals with `socat`: the
application's general purpose serial port opens one, with the `-s` option, and
the host's `pppd` runs on the other, giving `10.64.64.2` to the stack. A
datagram `ppp start [USER PASSWORD]` starts the link, and `ppp stop` ends it.
These tests are skipped where the host kernel has no PPP driver, or has not
loaded the line discipline of it: `modprobe ppp_async` does.

## Fuzzing

`tests/fuzz/net` runs the receive path of the stack under
[libFuzzer](https://llvm.org/docs/LibFuzzer.html), with the address and
undefined behaviour sanitizers, in the same container:

```shell
tests/fuzz/net/run.sh 600
```

The first argument is how long to fuzz, in seconds, 60 by default; the others
go to libFuzzer. The harness feeds the stack frames and the passing of time,
with a deterministic clock and random numbers, on either of two interfaces,
the first configured as the tests' with a link-local address either checked or
still being checked, and with checksum offload or without. Frames may have their IP length and
checksums made right first, so that mutations reach past them.

Each input fails on a sanitizer error or a failed assertion in the stack, on
a frame the stack sends that is malformed or whose checksums are wrong, or on
a packet buffer not given back once the stack's state is reset.
`tests/fuzz/net/seeds.py` writes the seeds, a frame or two of each protocol
the stack takes. The corpus grows in `build/fuzz-net/corpus`, and failing
inputs land in `build/fuzz-net/artifacts`. Given files, the script replays
them instead:

```shell
tests/fuzz/net/run.sh build/fuzz-net/artifacts/crash-…
```

`tests/fuzz/net/run.sh dns` fuzzes the DNS response parser instead, on its
own, faster than through the receive path. `tests/fuzz/net/run.sh http` fuzzes
the HTTP client and server: the input is a response to a request, or a request
to serve, read a few bytes at a time. `tests/fuzz/net/run.sh mqtt` fuzzes the
MQTT client on what a broker sends, as it connects, subscribes, publishes and
takes messages in. `tests/fuzz/net/run.sh ppp` fuzzes the PPP link: the input
is what its port receives, as bytes or as frames, replies to the requests the
link sent and the passing of time.

CI fuzzes for five minutes on every change to the stack.
