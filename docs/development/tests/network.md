# Network tests

The network tests run the TCP/IP stack as a native build on a Linux TAP
interface and check it against the host's own stack and tools: `ping`,
a router advertisement daemon, and hand-made packets sent with
[Scapy](https://scapy.net). They live in `tests/net/`, written in Python with
[pytest](https://docs.pytest.org).

## Running them

The tests need Linux and the right to create network interfaces, so they run
in a container with a network of its own, which leaves the host's alone. On
Linux or macOS, with Docker:

```shell
tests/net/run.sh
```

The script builds the container's image, then builds `tests/net/app` for
`native` with the address and undefined behaviour sanitizers, and runs
pytest; arguments go to pytest, such as `-k slaac` or `-x`. The build is
kept in a Docker volume between runs.

## How they work

Each test creates the `tap0` interface, with `192.0.2.1/24` on the host side,
and starts the stack on it with the `-e` option of the native build (see
{doc}`../emulation/native_simulator`). The test application takes
`192.0.2.2/24` and prints its IPv6 addresses whenever they change, which the
tests wait on. The stack's MAC address is derived from the interface name.

Tests that watch the traffic sniff the interface with Scapy, and those that
need a router run `radvd` on it, advertising `2001:db8:1::/64`.
