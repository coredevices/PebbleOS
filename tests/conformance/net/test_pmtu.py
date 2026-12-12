# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Path MTU discovery through the host as a router onto a path that carries less than the link,
whose errors the stack takes: echoes from a host behind it come back whole."""

import ipaddress
import os
import socket
import subprocess
import textwrap
import time

import pytest
from conftest import DUT_IPV4, PREFIX, run

ECHO = 7
FAR_IPV4, FAR_GW_IPV4 = "198.51.100.2", "198.51.100.1"
FAR_IPV6, FAR_GW_IPV6 = "2001:db8:2::2", "2001:db8:2::1"
MTU_IPV4, MTU_IPV6 = 1000, 1280
SIZE = 200_000

# Run in the far host: echoes SIZE bytes through the stack, prints whether they came back whole
CLIENT = textwrap.dedent(
    """
    import os, socket, sys, threading
    family = socket.AF_INET6 if ":" in sys.argv[1] else socket.AF_INET
    data = os.urandom(int(sys.argv[2]))
    s = socket.create_connection((sys.argv[1], 7), timeout=20)
    threading.Thread(target=s.sendall, args=(data,)).start()
    got = bytearray()
    while len(got) < len(data):
        chunk = s.recv(65536)
        if not chunk:
            break
        got += chunk
    print("whole" if bytes(got) == data else f"broken {len(got)}")
    """
)


@pytest.fixture
def far(link):
    """A host behind ours, which forwards to it at most MTU_IPV4 or MTU_IPV6 bytes, while the far
    host still asks for full segments."""
    run("sysctl", "-qw", "net.ipv4.ip_forward=1")
    run("sysctl", "-qw", "net.ipv6.conf.all.forwarding=1")
    # Held by a process: a named one needs mounts, which containers may not make
    holder = subprocess.Popen(["unshare", "-n", "sleep", "infinity"])
    pid = str(holder.pid)
    ours = os.readlink("/proc/self/ns/net")
    deadline = time.monotonic() + 5
    while os.readlink(f"/proc/{pid}/ns/net") == ours:
        assert time.monotonic() < deadline
        time.sleep(0.05)
    run(
        "ip",
        "link",
        "add",
        "vfar",
        "type",
        "veth",
        "peer",
        "name",
        "vfar0",
        "netns",
        pid,
    )
    run("ip", "addr", "add", f"{FAR_GW_IPV4}/24", "dev", "vfar")
    run("ip", "addr", "add", f"{FAR_GW_IPV6}/64", "dev", "vfar", "nodad")
    run("ip", "link", "set", "vfar", "up")
    # Locked, so that forwarding takes it rather than the device's
    run(
        "ip",
        "route",
        "replace",
        "198.51.100.0/24",
        "dev",
        "vfar",
        "mtu",
        "lock",
        str(MTU_IPV4),
    )
    run(
        "ip",
        "-6",
        "route",
        "replace",
        "2001:db8:2::/64",
        "dev",
        "vfar",
        "metric",
        "256",
        "mtu",
        "lock",
        str(MTU_IPV6),
    )
    ns = ("nsenter", "-t", pid, "-n", "ip")
    run(*ns, "link", "set", "lo", "up")
    run(*ns, "addr", "add", f"{FAR_IPV4}/24", "dev", "vfar0")
    run(*ns, "addr", "add", f"{FAR_IPV6}/64", "dev", "vfar0", "nodad")
    run(*ns, "link", "set", "vfar0", "up")
    run(
        *ns,
        "route",
        "add",
        "default",
        "via",
        FAR_GW_IPV4,
        "mtu",
        str(MTU_IPV4),
        "advmss",
        "1460",
    )
    run(
        *ns,
        "-6",
        "route",
        "add",
        "default",
        "via",
        FAR_GW_IPV6,
        "mtu",
        str(MTU_IPV6),
        "advmss",
        "1440",
    )
    yield pid
    holder.kill()
    holder.wait()
    run("ip", "link", "del", "vfar", check=False)


def _echo_from_far(pid, dst):
    out = subprocess.run(
        ["nsenter", "-t", pid, "-n", "python3", "-c", CLIENT, dst, str(SIZE)],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    return out.stdout.strip() or out.stderr.strip()


def _stats(dut_addr):
    family = socket.AF_INET6 if ":" in dut_addr else socket.AF_INET
    u = socket.socket(family, socket.SOCK_DGRAM)
    u.settimeout(5)
    u.sendto(b"stats", (dut_addr, ECHO))
    words = u.recv(256).decode().split()
    u.close()
    return dict(zip(words[::2], map(int, words[1::2])))


def _sent(counter):
    out = run("nstat", "-az", counter).stdout
    return int(
        next(line.split()[1] for line in out.splitlines() if line.startswith(counter))
    )


def test_ipv4(dut, link, far):
    assert _echo_from_far(far, DUT_IPV4) == "whole"
    # The router told the stack, which took it once
    assert _sent("IcmpOutDestUnreachs") >= 1
    assert _stats(DUT_IPV4)["pmtu_updates"] == 1


def test_ipv6(start_dut, link, far, tmp_path):
    run("ip", "addr", "add", f"{PREFIX}1/64", "dev", link.ifname)
    conf = tmp_path / "radvd.conf"
    conf.write_text(
        f"interface {link.ifname} {{\n"
        "  AdvSendAdvert on;\n  MinRtrAdvInterval 3;\n  MaxRtrAdvInterval 4;\n"
        f"  prefix {PREFIX}/64 {{ AdvOnLink on; AdvAutonomous on; }};\n}};\n"
    )
    radvd = subprocess.Popen(
        [
            "radvd",
            "-n",
            "-C",
            str(conf),
            "-p",
            str(tmp_path / "radvd.pid"),
            "-m",
            "stderr",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        dut = start_dut()
        net = ipaddress.IPv6Network(f"{PREFIX}/64")
        addrs = dut.ipv6(
            lambda a: any(ipaddress.IPv6Address(x) in net for x in a), timeout=15
        )
        glob = next(a for a in addrs if ipaddress.IPv6Address(a) in net)
        assert _echo_from_far(far, glob) == "whole"
        assert _sent("Icmp6OutPktTooBigs") >= 1
        assert _stats(glob)["pmtu_updates"] == 1
    finally:
        radvd.terminate()
        radvd.wait()
