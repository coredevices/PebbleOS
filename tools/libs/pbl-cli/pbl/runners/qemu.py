# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import errno
import os
import platform
import socket
import stat
import sys

from pbl import emulator, lock

from .core import Runner, RunnerCaps, RunnerError

# The image the emulator boots from, and the one it keeps stored apps in.
MICRO_FLASH_TARGET = "qemu_image_micro"
SPI_FLASH_TARGET = "qemu_image_spi"
SPI_FLASH_IMAGE = "qemu_spi_flash.bin"

NO_DECORATION = "none"

# Where the gdb proxy, which makes the kernel's threads visible to gdb,
# listens; it forwards to the emulator's own gdb server.
GDB_PROXY_PORT = 1233


def bt_address(value):
    """The address --bt-addr was given, checked."""
    try:
        return emulator.bt_static_address(value)
    except ValueError as e:
        raise RunnerError(f"--bt-addr: {e}") from None


class QemuRunner(Runner):
    name = "qemu"

    def __init__(
        self,
        cfg,
        keep_flash_image=False,
        decoration=None,
        sunlight=False,
        bt_hci=None,
        bt_addr=None,
    ):
        super().__init__(cfg)
        self.keep_flash_image = keep_flash_image
        self.decoration = decoration
        self.sunlight = sunlight
        self.bt_hci = bt_hci
        self.bt_addr = bt_addr

    @classmethod
    def capabilities(cls):
        return RunnerCaps(commands={"run", "debug", "debugserver"})

    @classmethod
    def supports(cls, cfg):
        return bool(cfg.build.config.CONFIG_SOC_QEMU_PEBBLE)

    @classmethod
    def do_add_parser(cls, parser):
        parser.add_argument(
            "--keep-flash-image",
            action="store_true",
            help="Keep the emulator's SPI flash image, and the apps and data "
            "in it, instead of rebuilding it",
        )
        parser.add_argument(
            "--decoration",
            metavar="NAME",
            help="SDL decoration the emulator draws around the screen, or "
            "'none' (default: the build's first)",
        )
        parser.add_argument(
            "--sunlight",
            action="store_true",
            help="Show the colors as a watch's panel does in sunlight",
        )
        parser.add_argument(
            "--bt-hci",
            metavar="CHARDEV",
            help="H4 Bluetooth controller for builds with CONFIG_NIMBLE_HCI_DRIVER, "
            "e.g. the serial port /dev/cu.usbmodem1101",
        )
        parser.add_argument(
            "--bt-addr",
            metavar="ADDRESS",
            help="Random static Bluetooth address the watch uses, e.g. "
            "C0:00:00:00:00:01, instead of its controller's",
        )

    @classmethod
    def do_create(cls, cfg, args):
        return cls(
            cfg,
            keep_flash_image=getattr(args, "keep_flash_image", False),
            decoration=getattr(args, "decoration", None),
            sunlight=getattr(args, "sunlight", False),
            bt_hci=getattr(args, "bt_hci", None),
            bt_addr=getattr(args, "bt_addr", None),
        )

    def locks(self, command):
        if command != "run":
            return []
        return [(lock.serial_key(self.bt_hci), f"Bluetooth controller {self.bt_hci}")]

    def do_run(self, command):
        if command == "debug":
            port = self.gdb_port(GDB_PROXY_PORT)
            return self.run_server_and_gdb(self._gdb_proxy(port), port)
        if command == "debugserver":
            return self.run_program(self._gdb_proxy(self.gdb_port(GDB_PROXY_PORT)))

        build = self.cfg.build
        decoration = self._decoration(build)

        hci_uart = bool(build.config.CONFIG_BT_HCI_UART)
        if hci_uart and not self.bt_hci:
            raise RunnerError(
                "the build uses CONFIG_NIMBLE_HCI_DRIVER; pass --bt-hci with the "
                "controller's serial port"
            )
        if self.bt_hci and not hci_uart:
            raise RunnerError("--bt-hci needs a build with CONFIG_NIMBLE_HCI_DRIVER=y")
        if self.bt_addr:
            if not build.config.CONFIG_NIMBLE_ID_ADDR_QEMU:
                raise RunnerError("--bt-addr needs a build with CONFIG_NIMBLE_ID_ADDR_QEMU=y")
            self.bt_addr = bt_address(self.bt_addr)

        # Before the images are rebuilt, which would pull them from under a
        # running emulator.
        self._claim_sockets(build)
        return self.run_program(
            self._command_line(build, decoration, self._flash_images(build)),
            cwd=build.topdir,
        )

    def console_command(self):
        build = self.cfg.build
        argv = [
            self._qemu(build),
            "-rtc", "base=localtime",
            "-monitor", "none",
            "-display", "none",
            "-no-reboot",
            "-serial", "null",
            "-serial", "null",
            "-serial", "stdio",
        ]  # fmt: skip
        images = self._flash_images(build)
        return argv + self._machine_args(build, images, audio=False), {}

    def _claim_sockets(self, build):
        """Remove the control sockets a previous emulator left, refusing if
        one is still being served, or is not a socket."""
        for name in (emulator.MONITOR_SOCKET, emulator.QMP_SOCKET):
            path = build.join(name)
            if not os.path.lexists(path):
                continue
            if not stat.S_ISSOCK(os.lstat(path).st_mode):
                raise RunnerError(
                    f"{path} is in the way of the emulator, and not a socket"
                )
            with socket.socket(socket.AF_UNIX) as probe:
                result = probe.connect_ex(path)
            if result == 0:
                raise RunnerError(
                    f"an emulator is already running from {build.path} ({path}); "
                    "quit it first"
                )
            if result not in (errno.ECONNREFUSED, errno.ENOENT):
                raise RunnerError(f"cannot check {path}: {os.strerror(result)}")
            if not self.cfg.dry_run:
                os.unlink(path)

    def _flash_images(self, build):
        """Build the flash images, which are build artifacts, and return the
        SPI one. The micro flash is always rebuilt; the SPI flash only
        unless the caller wants to keep it."""
        targets = [MICRO_FLASH_TARGET]
        spi_flash = build.join(SPI_FLASH_IMAGE)
        if not self.keep_flash_image or not os.path.isfile(spi_flash):
            targets.append(SPI_FLASH_TARGET)
        elif build.config.CONFIG_MODDABLE_XIP:
            targets.append("qemu_image_alloy")
        self.call(
            self.quote("cmake", "--build", build, *(f"--target={t}" for t in targets))
        )
        return spi_flash

    @staticmethod
    def _qemu(build):
        qemu = os.getenv("PEBBLE_QEMU_BIN")
        if not qemu or not (os.path.isfile(qemu) and os.access(qemu, os.X_OK)):
            if build.config.CONFIG_ARCH_RISCV:
                qemu = build.tool("qemu_riscv32") or "qemu-pebble-riscv32"
            else:
                qemu = build.tool("qemu") or "qemu-pebble"
        return qemu

    def _gdb_proxy(self, port):
        build = self.cfg.build
        return [
            sys.executable,
            os.path.join(build.topdir, "tools", "qemu", "qemu_gdb_proxy.py"),
            f"--port={port}",
            f"--target=localhost:{emulator.GDB_PORT}",
        ]

    def _decoration(self, build):
        available = (build.config.CONFIG_SOC_QEMU_PEBBLE_DECORATIONS or "").split()
        if self.decoration is None:
            return available[0] if available else None
        if self.decoration == NO_DECORATION:
            return None
        if self.decoration not in available:
            raise RunnerError(
                f"the build has no '{self.decoration}' decoration; "
                f"available: {', '.join(available + [NO_DECORATION])}"
            )
        return self.decoration

    def _machine_args(self, build, spi_flash, audio=True):
        machine = build.config.CONFIG_QEMU_MACHINE
        if not machine or machine == "unknown":
            raise RunnerError(f"board {build.board} declares no QEMU machine")

        if build.config.CONFIG_DT_HAS_QEMU_PEBBLE_AUDIO_ENABLED:
            driver = "coreaudio" if platform.system() == "Darwin" else "sdl"
            if not audio:
                driver = "none"
            machine_args = [
                "-machine", f"{machine},audiodev=snd0",
                "-audiodev", f"{driver},id=snd0",
            ]
        else:
            machine_args = ["-machine", machine]
        if build.config.CONFIG_QEMU_CPU:
            machine_args += ["-cpu", build.config.CONFIG_QEMU_CPU]
        if build.config.CONFIG_QEMU_RAM_SIZE:
            machine_args += ["-m", f"{build.config.CONFIG_QEMU_RAM_SIZE}B"]

        # XIP builds load internal flash only so the Alloy runtime comes from
        # the external SPI flash image rather than ELF segments.
        kernel = build.join("pebbleos.bin") if build.config.CONFIG_MODDABLE_XIP else build.elf
        return machine_args + [
            "-kernel", kernel,
            "-drive", f"if=mtd,format=raw,file={spi_flash}",
        ]

    def _command_line(self, build, decoration, spi_flash):
        qemu = self._qemu(build)
        machine_args = self._machine_args(build, spi_flash)

        display = f"sdl,decoration={decoration}" if decoration else "sdl"
        machine_args += ["-display", f"{display},show-cursor=on"]
        if self.sunlight:
            machine_args += ["-global", "pebble-display.sunlight=true"]

        # Both control sockets are recreated on every launch.
        monitor = build.join(emulator.MONITOR_SOCKET)
        qmp = build.join(emulator.QMP_SOCKET)

        launch = [
            qemu,
            "-rtc", "base=localtime",
            "-monitor", "stdio",
            "-monitor", f"unix:{monitor},server=on,wait=off",
            "-qmp", f"unix:{qmp},server=on,wait=off",
            "-s",
            "-serial", "file:uart1.log",
            "-serial", f"tcp::{emulator.PEBBLE_TOOL_PORT},server=on,wait=off,nodelay=on",
            "-serial", f"tcp::{emulator.CONSOLE_PORT},server=on,wait=off,nodelay=on",
        ]
        if self.bt_hci:
            launch += ["-serial", self.bt_hci]
        if self.bt_addr:
            machine_args += ["-global", f"pebble-sysctrl.bt-addr={self.bt_addr}"]
        return launch + machine_args + list(self.cfg.extra_args)
