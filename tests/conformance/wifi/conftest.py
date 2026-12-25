# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import re
import subprocess
import threading
import time
from pathlib import Path

import pytest
from hwsim import Hwsim

BASE = Path(__file__).resolve().parents[3]
AP_IPV4 = "192.0.2.1"
PASSPHRASE = "correcthorsebattery"
PROMPT = "pbl> "


def pytest_addoption(parser):
    parser.addoption(
        "--build-dir", default=os.environ.get("WIFI_TEST_BUILD", "/tmp/wifi-test")
    )


def _sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if check and r.returncode != 0:
        pytest.fail(f"{' '.join(cmd)} failed:\n{r.stdout}{r.stderr}", pytrace=False)
    return r


@pytest.fixture(scope="session")
def firmware(pytestconfig):
    build = Path(pytestconfig.getoption("--build-dir"))
    _sh(
        "cmake",
        "-G",
        "Ninja",
        "-S",
        str(BASE / "samples/subsys/net/wifi"),
        "-B",
        str(build),
        "-DBOARD=native",
        "-DCONFIG_ASAN=y",
        "-DCONFIG_UBSAN=y",
    )
    _sh("ninja", "-C", str(build))
    return build / "pebbleos"


@pytest.fixture
def radios():
    """Makes radios on the medium of this test, removed afterwards."""
    hwsim = Hwsim()
    yield hwsim
    hwsim.close()


class Ap:
    """hostapd on a radio of its own, with the host stack and DHCP on it."""

    def __init__(self, tmp, iface, conf, ipv4=None):
        self.iface = iface
        self.ctrl = tmp / f"ctrl-{iface}"
        path = tmp / f"hostapd-{iface}.conf"
        lines = {
            "interface": iface,
            "driver": "nl80211",
            "ctrl_interface": str(self.ctrl),
            "hw_mode": "g",
            "channel": "1",
            **conf,
        }
        path.write_text("".join(f"{k}={v}\n" for k, v in lines.items()))
        self.log = tmp / f"hostapd-{iface}.log"
        self.proc = subprocess.Popen(
            ["hostapd", "-dd", str(path)],
            stdout=self.log.open("w"),
            stderr=subprocess.STDOUT,
        )
        self._wait_log("AP-ENABLED")
        self.bssid = Path(f"/sys/class/net/{iface}/address").read_text().strip()
        self.dnsmasq = None
        if ipv4:
            _sh("ip", "addr", "add", f"{ipv4}/24", "dev", iface)
            prefix = ipv4.rsplit(".", 1)[0]
            self.dnsmasq = subprocess.Popen(
                [
                    "dnsmasq",
                    "-k",
                    "--conf-file=/dev/null",
                    f"--interface={iface}",
                    "--bind-interfaces",
                    "--except-interface=lo",
                    f"--dhcp-range={prefix}.10,{prefix}.20,1h",
                    f"--dhcp-leasefile={tmp}/leases-{iface}",
                    "--port=0",
                    "--log-dhcp",
                    "--log-facility=-",
                ],
                stdout=(tmp / f"dnsmasq-{iface}.log").open("w"),
                stderr=subprocess.STDOUT,
            )

    def _wait_log(self, text, timeout=10):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if text in self.log.read_text():
                return
            if self.proc.poll() is not None:
                break
            time.sleep(0.1)
        raise TimeoutError(f"hostapd: {text}\n{self.log.read_text()[-3000:]}")

    def cli(self, *args):
        return _sh("hostapd_cli", "-p", str(self.ctrl), "-i", self.iface, *args).stdout

    def stop(self):
        for proc in (self.dnsmasq, self.proc):
            if proc is not None:
                proc.terminate()
                proc.wait(timeout=5)


@pytest.hookimpl(wrapper=True)
def pytest_runtest_makereport(item, call):
    report = yield
    if report.when == "call":
        item.failed = report.failed
    return report


@pytest.fixture
def ap_factory(request, radios, tmp_path):
    aps = []

    def make(conf, ipv4=AP_IPV4):
        ap = Ap(tmp_path, radios.radio(), conf, ipv4)
        aps.append(ap)
        return ap

    yield make
    for ap in aps:
        ap.stop()
        if getattr(request.node, "failed", False):
            print(f"--- {ap.log.name}:\n" + ap.log.read_text()[-6000:])


class Sta:
    """wpa_supplicant on a radio of its own, with the host stack on it."""

    def __init__(self, tmp, iface, network):
        self.iface = iface
        self.ctrl = tmp / f"ctrl-{iface}"
        path = tmp / f"wpa-{iface}.conf"
        body = "".join(f"\t{k}={v}\n" for k, v in network.items())
        path.write_text(
            f"ctrl_interface={self.ctrl}\nsae_pwe=2\nnetwork={{\n{body}}}\n"
        )
        self.log = tmp / f"wpa-{iface}.log"
        self.addr = Path(f"/sys/class/net/{iface}/address").read_text().strip()
        self.proc = subprocess.Popen(
            ["wpa_supplicant", "-dd", "-D", "nl80211", "-i", iface, "-c", str(path)],
            stdout=self.log.open("w"),
            stderr=subprocess.STDOUT,
        )

    def wait_log(self, text, timeout=20):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if text in self.log.read_text():
                return
            if self.proc.poll() is not None:
                break
            time.sleep(0.1)
        raise TimeoutError(f"wpa_supplicant: {text}\n{self.log.read_text()[-3000:]}")

    def cli(self, *args):
        return _sh("wpa_cli", "-p", str(self.ctrl), "-i", self.iface, *args).stdout

    def stop(self):
        self.proc.terminate()
        self.proc.wait(timeout=5)


@pytest.fixture
def sta_factory(request, radios, tmp_path):
    stas = []

    def make(network):
        sta = Sta(tmp_path, radios.radio(), network)
        stas.append(sta)
        return sta

    yield make
    for sta in stas:
        sta.stop()
        if getattr(request.node, "failed", False):
            print(f"--- {sta.log.name}:\n" + sta.log.read_text()[-6000:])


class Dut:
    """The station under test: a native build on a radio, driven from its shell."""

    def __init__(self, exe, iface):
        # No address of the host's own on it, which would talk over the firmware
        _sh("ip", "link", "set", "dev", iface, "addrgenmode", "none")
        self.iface = iface
        self._cond = threading.Condition()
        self.log = []
        self._pos = 0
        self._prompts = 0
        self._sent = 0
        self.proc = subprocess.Popen(
            [str(exe), "-w", iface],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            cwd=exe.parent,
        )
        threading.Thread(target=self._read, daemon=True).start()
        self.wait("net: started")

    def _read(self):
        partial = ""
        while chunk := os.read(self.proc.stdout.fileno(), 4096):
            partial += chunk.decode(errors="replace")
            with self._cond:
                *lines, partial = partial.split("\n")
                self.log += [line.rstrip("\r") for line in lines]
                # The shell takes a line at a time, the next once it prompts again
                if partial.endswith(PROMPT):
                    self._prompts += 1
                    self.log.append(partial)
                    partial = ""
                self._cond.notify_all()

    def cmd(self, line, timeout=60):
        """Runs a shell command once the shell is free, the lines it prints are waited on
        from here."""
        with self._cond:
            if not self._cond.wait_for(lambda: self._prompts > self._sent, timeout):
                tail = "\n".join(self.log[-40:])
                raise TimeoutError(f"no prompt for {line!r}:\n{tail}")
            self._sent += 1
            self._pos = len(self.log)
        self.proc.stdin.write((line + "\n").encode())
        self.proc.stdin.flush()

    def wait(self, pattern, timeout=15):
        """The match of the first line from the last command on that matches."""
        regex = re.compile(pattern)
        deadline = time.monotonic() + timeout
        with self._cond:
            while True:
                for i in range(self._pos, len(self.log)):
                    m = regex.search(self.log[i])
                    if m:
                        self._pos = i + 1
                        return m
                left = deadline - time.monotonic()
                if left <= 0 or self.proc.poll() is not None:
                    tail = "\n".join(self.log[-40:])
                    raise TimeoutError(f"{pattern!r} not seen:\n{tail}")
                self._cond.wait(left)

    def run(self, line, pattern, timeout=15):
        self.cmd(line)
        return self.wait(pattern, timeout)

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()


@pytest.fixture
def dut_factory(request, firmware, radios):
    duts = []

    def make():
        dut = Dut(firmware, radios.radio())
        duts.append(dut)
        return dut

    yield make
    for dut in duts:
        dut.stop()
        if getattr(request.node, "failed", False):
            print(f"--- {dut.iface}:\n" + "\n".join(dut.log))
        assert not [line for line in dut.log if "ERROR: AddressSanitizer" in line]
        # The supplicant's own code, the port's is checked
        assert not [
            line
            for line in dut.log
            if "runtime error:" in line and "third_party/hostap/hostap/" not in line
        ]
