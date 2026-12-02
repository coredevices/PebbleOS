# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""A phone over Bluetooth Classic, for the device under test to be the
hands-free unit of: it finds the device, pairs with it and keeps the link
key, as a phone does, on a controller Bumble drives."""

import asyncio
import logging
import os
import threading

from harness.ble import controller_transport
from harness.errors import HarnessError, WatchTimeout

logger = logging.getLogger(__name__)

PHONE_NAME = "Classic phone"
# How long the phone waits for the answer to a service search, and how many
# times it asks
SDP_TIMEOUT_S = 2.0
SDP_ATTEMPTS = 3


class AudioGateway:
    """The phone's side of hands-free: the calls it has, which the device
    is told of, answers and ends. What the device asks is kept in
    ``requests``, as ``(name, argument)``."""

    def __init__(self, phone, protocol):
        self._phone = phone
        self._protocol = protocol
        self.requests = []
        self._cond = threading.Condition()
        self._connected = threading.Event()
        protocol.on("slc_complete", self._connected.set)
        for name in (
            "answer",
            "hang_up",
            "dial",
            "speaker_volume",
            "microphone_volume",
        ):
            protocol.on(name, lambda *args, name=name: self._on_request(name, args))

    def _on_request(self, name, args):
        with self._cond:
            self.requests.append((name, args[0] if args else None))
            self._cond.notify_all()

    def _call(self, fn, *args):
        self._phone._loop.call_soon_threadsafe(fn, *args)

    def wait_connected(self, timeout=20.0):
        """Wait for the device to have connected its service."""
        if not self._connected.wait(timeout):
            raise WatchTimeout("the device did not connect hands-free")

    def wait_request(self, name, timeout=10.0):
        """The argument of the next request of that name the device made."""
        with self._cond:
            found = self._cond.wait_for(
                lambda: any(request[0] == name for request in self.requests), timeout
            )
            if not found:
                raise WatchTimeout(f"the device did not ask to {name}")
            for index, request in enumerate(self.requests):
                if request[0] == name:
                    del self.requests[index]
                    return request[1]
        return None

    def indicate(self, indicator, value):
        from bumble import hfp

        self._call(
            self._protocol.update_ag_indicator, hfp.AgIndicator(indicator), value
        )

    def ring(self, number):
        """A call comes in from ``number``."""
        from bumble import hfp

        self.indicate("callsetup", 1)
        self._call(self._protocol.send_ring)
        self._call(
            self._protocol.send_cli_notification,
            hfp.CallLineIdentification(number=number, type=129),
        )

    def call_active(self):
        """The call that was being set up is on."""
        self.indicate("call", 1)
        self.indicate("callsetup", 0)

    def call_ended(self):
        self.indicate("call", 0)
        self.indicate("callsetup", 0)


class ClassicPhone:
    """``controller`` is the phone's controller, as a Bumble transport or a
    serial port: its address is the phone's. ``keystore`` is the file its
    link keys are kept in: a phone made again with the same one is the same
    phone, bonded."""

    def __init__(
        self, controller, keystore, name=PHONE_NAME, snoop=None, handsfree=True
    ):
        self.controller = controller_transport(controller)
        self.keystore = keystore
        self.name = name
        #: The address of the phone, once it is on
        self.address = None
        self.snoop = snoop
        self.handsfree = handsfree
        #: Whether the phone accepts the number of a pairing that shows one
        self.accept_pairing = True
        #: The phone's side of hands-free once the device connected it, a
        #: :class:`AudioGateway`
        self.gateway = None
        #: The ACL link to the device, or None
        self.connection = None
        self._loop = None
        self._thread = None
        self._transport = None
        self._device = None
        self._connected = threading.Event()
        self._disconnected = threading.Event()
        self._disconnected.set()
        self._gateway = threading.Event()

    # --- event loop ---------------------------------------------------------

    def _run(self, coro, timeout):
        future = asyncio.run_coroutine_threadsafe(coro, self._loop)
        try:
            return future.result(timeout)
        except TimeoutError:
            future.cancel()
            raise WatchTimeout(
                f"Bluetooth operation timed out after {timeout}s"
            ) from None

    def open(self, timeout=20.0):
        """Power the phone on: the device can connect to it."""
        if self._loop is None:
            self._loop = asyncio.new_event_loop()
            self._thread = threading.Thread(target=self._loop.run_forever, daemon=True)
            self._thread.start()
        self._run(self._power_on(), timeout)
        return self

    def close(self, timeout=10.0):
        if self._loop is None:
            return
        try:
            self._run(self._power_off(), timeout)
        finally:
            self._loop.call_soon_threadsafe(self._loop.stop)
            self._thread.join(timeout)
            self._loop = None

    def __enter__(self):
        return self.open()

    def __exit__(self, *exc):
        self.close()

    async def _power_on(self):
        from bumble.device import Device, DeviceConfiguration
        from bumble.keys import JsonKeyStore
        from bumble.pairing import PairingConfig, PairingDelegate
        from bumble.transport import open_transport

        self._transport = await open_transport(self.controller)
        if self.snoop:
            from bumble.snoop import create_snooper
            from bumble.transport.common import SnoopingTransport

            self._transport = SnoopingTransport.create_with(
                self._transport, create_snooper(f"btsnoop:file:{self.snoop}")
            )
        config = DeviceConfiguration(
            name=self.name, classic_enabled=True, le_enabled=False
        )
        device = Device.from_config_with_hci(
            config, self._transport.source, self._transport.sink
        )
        os.makedirs(os.path.dirname(self.keystore), exist_ok=True)
        device.keystore = JsonKeyStore(namespace="classic", filename=self.keystore)

        phone = self

        class Delegate(PairingDelegate):
            def __init__(self):
                super().__init__(
                    io_capability=PairingDelegate.IoCapability.DISPLAY_OUTPUT_AND_YES_NO_INPUT
                )

            async def compare_numbers(self, number, digits):
                return phone.accept_pairing

            async def confirm(self, auto=False):
                return True

        device.pairing_config_factory = lambda connection: PairingConfig(
            sc=False, mitm=True, bonding=True, delegate=Delegate()
        )
        device.on("connection", self._on_connection)
        if self.handsfree:
            self._serve_handsfree(device)
        await device.power_on()
        await device.set_connectable(True)
        await device.set_discoverable(False)
        self.address = str(device.public_address).split("/")[0]
        self._device = device

    async def _power_off(self):
        # A link that only one end knows is gone confuses the next phone
        if self.connection is not None:
            try:
                await self.connection.disconnect()
            except Exception as e:  # noqa: BLE001
                logger.info("disconnecting failed: %s", e)
        if self._device is not None:
            await self._device.power_off()
            self._device = None
        if self._transport is not None:
            await self._transport.close()
            self._transport = None
        self.connection = None

    def _serve_handsfree(self, device):
        from bumble import hfp, rfcomm

        configuration = hfp.AgConfiguration(
            supported_ag_features=[
                hfp.AgFeature.THREE_WAY_CALLING,
                hfp.AgFeature.REJECT_CALL,
                hfp.AgFeature.ENHANCED_CALL_STATUS,
                hfp.AgFeature.CODEC_NEGOTIATION,
                hfp.AgFeature.ESCO_S4_SETTINGS_SUPPORTED,
            ],
            supported_ag_indicators=[
                hfp.AgIndicatorState.service(),
                hfp.AgIndicatorState.call(),
                hfp.AgIndicatorState.callsetup(),
                hfp.AgIndicatorState.callheld(),
                hfp.AgIndicatorState.signal(),
                hfp.AgIndicatorState.roam(),
                hfp.AgIndicatorState.battchg(),
            ],
            supported_hf_indicators=[],
            supported_ag_call_hold_operations=[
                hfp.CallHoldOperation.RELEASE_ALL_HELD_CALLS,
                hfp.CallHoldOperation.RELEASE_ALL_ACTIVE_CALLS,
                hfp.CallHoldOperation.HOLD_ALL_ACTIVE_CALLS,
            ],
            supported_audio_codecs=[hfp.AudioCodec.CVSD, hfp.AudioCodec.MSBC],
        )

        self._configuration = configuration
        channel = rfcomm.Server(device).listen(self._on_handsfree_dlc)
        device.sdp_service_records = {
            1: hfp.make_ag_sdp_records(1, channel, configuration)
        }

    def _on_handsfree_dlc(self, dlc):
        from bumble import hfp

        self.gateway = AudioGateway(self, hfp.AgProtocol(dlc, self._configuration))
        self._gateway.set()

    def connect_handsfree(self, timeout=20.0):
        """Connect to the hands-free service of the device, as a phone does
        over a link it made. Returns the phone's side of it."""
        self._run(self._connect_handsfree(), timeout)
        return self.wait_handsfree(timeout)

    async def _connect_handsfree(self):
        from bumble import hfp, rfcomm

        # Asked again when it gets no answer, as a phone does: a request sent
        # as encryption starts can be lost between the controllers
        for attempt in range(SDP_ATTEMPTS):
            try:
                record = await asyncio.wait_for(
                    hfp.find_hf_sdp_record(self.connection), SDP_TIMEOUT_S
                )
                break
            except TimeoutError:
                logger.info("no answer to the service search, attempt %d", attempt + 1)
        else:
            raise HarnessError("the device did not answer the service search")
        if record is None:
            raise HarnessError("the device has no hands-free service")
        multiplexer = await rfcomm.Client(self.connection).start()
        self._on_handsfree_dlc(await multiplexer.open_dlc(record[0]))

    def wait_handsfree(self, timeout=20.0):
        """The phone's side of hands-free, once the device connected its
        service."""
        if not self._gateway.wait(timeout):
            raise WatchTimeout("the device did not connect to hands-free")
        self.gateway.wait_connected(timeout)
        return self.gateway

    def _on_connection(self, connection):
        from bumble import core

        if connection.transport != core.PhysicalTransport.BR_EDR:
            return
        self.connection = connection
        self._disconnected.clear()
        self._connected.set()
        connection.on("disconnection", self._on_disconnection)

    def _on_disconnection(self, reason):
        self.connection = None
        self.gateway = None
        self._gateway.clear()
        self._connected.clear()
        self._disconnected.set()

    # --- the link -----------------------------------------------------------

    def connect(self, address, timeout=20.0):
        """Page the device."""
        from bumble import core

        self._run(
            self._device.connect(address, transport=core.PhysicalTransport.BR_EDR),
            timeout,
        )
        self.wait_connected(timeout)
        return self

    def wait_connected(self, timeout=20.0):
        """Wait for a link, e.g. one the device makes."""
        if not self._connected.wait(timeout):
            raise WatchTimeout("no Classic link to the phone")

    def wait_disconnected(self, timeout=20.0):
        if not self._disconnected.wait(timeout):
            raise WatchTimeout("the Classic link to the phone stayed")

    def disconnect(self, timeout=10.0):
        if self.connection is None:
            raise HarnessError("no Classic link to disconnect")
        self._run(self.connection.disconnect(), timeout)
        self.wait_disconnected(timeout)

    @property
    def is_encrypted(self):
        return self.connection is not None and bool(self.connection.encryption)

    def pair(self, timeout=20.0):
        """Authenticate the link, pairing if the phone has no key of the
        device, and encrypt it. Returns whether it got encrypted."""
        if self.connection is None:
            raise HarnessError("no Classic link to pair over")
        try:
            self._run(self._secure(), timeout)
        except WatchTimeout:
            raise
        except Exception as e:  # noqa: BLE001
            logger.info("pairing failed: %s", e)
            return False
        return True

    async def _secure(self):
        await self.connection.authenticate()
        await self.connection.encrypt()

    def is_bonded(self, address):
        return self._run(self._get_key(address), 5.0) is not None

    async def _get_key(self, address):
        return await self._device.keystore.get(str(address).split("/")[0])

    def forget(self, address):
        """Lose the key of the device, as a phone that unpaired it."""
        self._run(self._device.keystore.delete(str(address).split("/")[0]), 5.0)
