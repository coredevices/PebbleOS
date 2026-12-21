# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import json
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import time

from harness.device import DeviceAdapter
from harness.errors import HarnessError

MICRO_FLASH_IMAGE = "qemu_micro_flash.bin"
SPI_FLASH_IMAGE = "qemu_spi_flash.bin"
ABS_MAX = 32767
HCI_DRAIN_S = 0.2
QEMU_PROTOCOL_HEART_RATE = 13


def _free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def _tcp_port(chardev):
    address = chardev["filename"].removeprefix("disconnected:").split(",")[0]
    return int(address.rsplit(":", 1)[1])


class _Monitor:
    def __init__(self, path):
        self._sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self._sock.settimeout(10)
        self._sock.connect(path)
        self._read_until_prompt()

    def _read_until_prompt(self):
        buf = b""
        while b"(qemu) " not in buf:
            chunk = self._sock.recv(4096)
            if not chunk:
                break
            buf += chunk
        return buf.decode(errors="replace")

    def command(self, cmd):
        self._sock.sendall((cmd + "\n").encode())
        return self._read_until_prompt()

    def close(self):
        self._sock.close()


class _Qmp:
    def __init__(self, path):
        self._sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self._sock.settimeout(10)
        self._sock.connect(path)
        self._stream = self._sock.makefile("rw")
        self._stream.readline()
        self.execute("qmp_capabilities")

    def execute(self, command, **arguments):
        request = {"execute": command}
        if arguments:
            request["arguments"] = arguments
        self._stream.write(json.dumps(request) + "\n")
        self._stream.flush()
        while True:
            reply = json.loads(self._stream.readline())
            if "event" not in reply:
                return reply

    def close(self):
        self._stream.close()
        self._sock.close()


class QemuAdapter(DeviceAdapter):
    """The firmware under QEMU, headless, on a private copy of the flash."""

    type = "qemu"

    def __init__(self, config):
        super().__init__(config)
        self.workdir = config.results_dir
        self.console_port = None
        self.pebble_port = None
        # Unix socket paths are limited to ~100 characters.
        self._sockdir = None
        self._process = None
        self._qemu_log = None
        self._bt_hci = None

    def _qemu(self):
        # One emulator per architecture
        if self.build.config.get("CONFIG_ARCH_RISCV"):
            tool, name = "qemu_riscv32", "qemu-pebble-riscv32"
        else:
            tool, name = "qemu", "qemu-pebble"
        qemu = os.getenv("PEBBLE_QEMU_BIN") or self.build.tool(tool) or name
        if not shutil.which(qemu):
            raise HarnessError(f"QEMU not found ({qemu}); set PEBBLE_QEMU_BIN")
        return qemu

    def _command_line(self, spi_flash):
        config = self.build.config
        machine = config.get("CONFIG_QEMU_MACHINE")
        if not machine or machine == "unknown":
            raise HarnessError(f"board {self.build.board} declares no QEMU machine")

        if config.get("CONFIG_DT_HAS_QEMU_PEBBLE_AUDIO_ENABLED"):
            machine_args = [
                "-machine",
                f"{machine},audiodev=snd0",
                "-audiodev",
                "none,id=snd0",
            ]
        else:
            machine_args = ["-machine", machine]
        if config.get("CONFIG_QEMU_CPU"):
            machine_args += ["-cpu", config.get("CONFIG_QEMU_CPU")]
        if config.get("CONFIG_QEMU_RAM_SIZE"):
            machine_args += ["-m", f"{config.get('CONFIG_QEMU_RAM_SIZE')}B"]

        bt_addr = self._bt_addr("CONFIG_NIMBLE_ID_ADDR_QEMU")
        if bt_addr:
            machine_args += ["-global", f"pebble-sysctrl.bt-addr={bt_addr}"]

        return [
            self._qemu(),
            "-rtc", f"base={self.config.qemu_rtc or 'localtime'}",
            "-display", "none",
            "-monitor", f"unix:{self.monitor_socket},server=on,wait=off",
            "-qmp", f"unix:{self.qmp_socket},server=on,wait=off",
            "-serial", f"file:{os.path.join(self.workdir, 'uart1.log')}",
            "-serial", "tcp:127.0.0.1:0,server=on,wait=off,nodelay=on",
            "-serial", "tcp:127.0.0.1:0,server=on,wait=off,nodelay=on",
            *(["-serial", self._bt_hci] if self._bt_hci else []),
            *machine_args,
            "-kernel", self.build.elf,
            "-drive", f"if=mtd,format=raw,file={spi_flash}",
        ]  # fmt: skip

    @property
    def monitor_socket(self):
        return os.path.join(self._sockdir, "mon.sock")

    @property
    def qmp_socket(self):
        return os.path.join(self._sockdir, "qmp.sock")

    def _device_launch(self):
        self._sockdir = tempfile.mkdtemp(prefix="pbl-qemu-")
        os.makedirs(self.workdir, exist_ok=True)
        controller = self._start_bluetooth()
        # The fourth UART, as a QEMU -serial spec.
        self._bt_hci = (
            f"tcp:127.0.0.1:{controller}" if isinstance(controller, int) else controller
        )
        for image in (MICRO_FLASH_IMAGE, SPI_FLASH_IMAGE):
            if not os.path.isfile(self.build.join(image)):
                raise HarnessError(
                    f"no {image} in {self.build.path} -- run "
                    "'pbl build qemu_image_micro qemu_image_spi' first"
                )
        os.makedirs(self.workdir, exist_ok=True)
        spi_flash = os.path.join(self.workdir, SPI_FLASH_IMAGE)
        shutil.copyfile(self.build.join(SPI_FLASH_IMAGE), spi_flash)

        command = self._command_line(spi_flash)
        self._qemu_log = open(os.path.join(self.workdir, "qemu.log"), "w")  # noqa: SIM115
        self._qemu_log.write(" ".join(command) + "\n")
        self._qemu_log.flush()
        self._process = subprocess.Popen(
            command, stdout=self._qemu_log, stderr=subprocess.STDOUT
        )

        # QMP can answer before the -serial chardevs exist; QEMU picks the
        # TCP ports.
        deadline = time.monotonic() + 10
        while True:
            self._check_alive(deadline, "QEMU did not answer on its QMP socket")
            try:
                qmp = _Qmp(self.qmp_socket)
                break
            except (OSError, ValueError):
                time.sleep(0.05)
        try:
            while True:
                reply = qmp.execute("query-chardev")["return"]
                chardevs = {c["label"]: c for c in reply}
                if "serial1" in chardevs and "serial2" in chardevs:
                    break
                self._check_alive(deadline, "QEMU did not create its serial ports")
                time.sleep(0.05)
        finally:
            qmp.close()
        self.pebble_port = _tcp_port(chardevs["serial1"])
        self.console_port = _tcp_port(chardevs["serial2"])

    def _check_alive(self, deadline, timeout_message):
        if self._process.poll() is not None:
            raise HarnessError(
                f"QEMU exited with {self._process.returncode}; see "
                f"{os.path.join(self.workdir, 'qemu.log')}"
            )
        if time.monotonic() > deadline:
            raise HarnessError(timeout_message)

    def _close_device(self):
        if self._process is not None and self._process.poll() is None:
            try:
                self._monitor("quit")
            except OSError:
                pass
            try:
                self._process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self._process.kill()
                self._process.wait()
        self._process = None
        if self._sockdir is not None:
            shutil.rmtree(self._sockdir, ignore_errors=True)
            self._sockdir = None
        if self._qemu_log is not None:
            self._qemu_log.close()
            self._qemu_log = None
        self._stop_bluetooth()

    def _monitor(self, command):
        monitor = _Monitor(self.monitor_socket)
        try:
            return monitor.command(command)
        finally:
            monitor.close()

    def _hard_reset(self):
        self._monitor("stop")
        # Let the controller take what the stopped firmware already sent.
        time.sleep(HCI_DRAIN_S)
        self._power_cycle_bluetooth()
        self._monitor("system_reset")
        self._monitor("cont")
        return True

    def default_connections(self):
        console = f"socket://127.0.0.1:{self.console_port}"
        return [f"serial:{console}"]

    def _send_to_qemu(self, packet, target=None):
        from libpebble2.communication.transports.qemu import (
            MessageTargetQemu,
            QemuTransport,
        )

        transport = QemuTransport("127.0.0.1", self.pebble_port)
        transport.connect()
        try:
            transport.send_packet(packet, target=target or MessageTargetQemu())
        finally:
            transport.socket.close()

    def set_battery(self, percent, charging=False):
        from libpebble2.communication.transports.qemu.protocol import QemuBattery

        self._send_to_qemu(QemuBattery(percent=percent, charging=charging))

    def set_heart_rate(self, bpm, quality):
        from libpebble2.communication.transports.qemu import MessageTargetQemu

        self._send_to_qemu(
            struct.pack("<Bb", bpm, quality),
            MessageTargetQemu(protocol=QEMU_PROTOCOL_HEART_RATE, raw=True),
        )

    def screenshot(self):
        from PIL import Image

        path = os.path.join(self._sockdir, "screendump.png")
        if os.path.exists(path):
            os.unlink(path)
        response = self._monitor(f"screendump {path} -f png")
        if not os.path.isfile(path):
            raise HarnessError(f"QEMU wrote no screenshot: {response.strip()}")
        with Image.open(path) as image:
            return image.convert("RGB")

    def _has_touch(self, qmp):
        stack = ["/machine"]
        while stack:
            path = stack.pop()
            for entry in qmp.execute("qom-list", path=path).get("return", []):
                if not entry.get("type", "").startswith("child<"):
                    continue
                if "touch" in entry["name"].lower() or "touch" in entry["type"].lower():
                    return True
                stack.append(f"{path}/{entry['name']}")
        return False

    def tap(self, x, y):
        # The touchscreen covers the display, of the size in use
        width, height = self.screenshot().size
        qmp = _Qmp(self.qmp_socket)
        try:
            if not self._has_touch(qmp):
                return False
            qmp.execute(
                "input-send-event",
                events=[
                    {
                        "type": "abs",
                        "data": {"axis": "x", "value": int(x / width * ABS_MAX)},
                    },
                    {
                        "type": "abs",
                        "data": {"axis": "y", "value": int(y / height * ABS_MAX)},
                    },
                    {"type": "btn", "data": {"button": "left", "down": True}},
                ],
            )
            time.sleep(0.05)
            qmp.execute(
                "input-send-event",
                events=[{"type": "btn", "data": {"button": "left", "down": False}}],
            )
            return True
        finally:
            qmp.close()
