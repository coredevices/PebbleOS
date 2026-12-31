# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Bluetooth without radios: two of Bumble's software controllers on one
simulated link, each served over TCP as H4. One is the emulated watch's
controller, the other the harness's.

A watch's controller resets with the watch, but a software one outlives an
emulated watch's reset: the harness power-cycles it over a control port.
Otherwise it keeps its links, and a packet the reset cut short swallows
the start of the next boot's HCI traffic."""

import os
import socket
import subprocess
import sys

from harness.errors import HarnessError

HARNESS_ROOT = os.path.dirname(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
)


# The watch's controller's public address: the watch keeps its identity
# across resets.
WATCH_ADDRESS = "02:00:00:00:00:01"
# The harness's controller's, when it has one: what a phone is over
# Bluetooth Classic, which has no other address.
HOST_ADDRESS = "02:00:00:00:00:02"


class VirtualLink:
    def __init__(self, log_path, watch_address=WATCH_ADDRESS):
        """``watch_address`` is the public address of the watch's controller,
        None for one without an address of its own."""
        self._watch_address = watch_address
        self.watch_port = None
        self.host_port = None
        self.control_port = None
        self._log_path = log_path
        self._log = None
        self._process = None

    @property
    def host_controller(self):
        """The harness's controller, as a Bumble transport."""
        return f"tcp-client:127.0.0.1:{self.host_port}"

    def start(self):
        os.makedirs(os.path.dirname(self._log_path) or ".", exist_ok=True)
        self._log = open(self._log_path, "w")  # noqa: SIM115
        env = dict(os.environ)
        env["PYTHONPATH"] = os.pathsep.join(
            p for p in (HARNESS_ROOT, env.get("PYTHONPATH")) if p
        )
        # Bound here and handed down, so the ports are ours from the start;
        # connections queue until the link serves them.
        listeners = []
        try:
            for _ in range(3):
                listener = socket.socket()
                listeners.append(listener)
                listener.bind(("127.0.0.1", 0))
                listener.listen()
            self.watch_port, self.host_port, self.control_port = (
                listener.getsockname()[1] for listener in listeners
            )
            fds = [listener.fileno() for listener in listeners]
            self._process = subprocess.Popen(
                [
                    sys.executable,
                    "-m",
                    "harness.ble.virtual",
                    self._watch_address or "",
                    *map(str, fds),
                ],
                stdout=self._log,
                stderr=subprocess.STDOUT,
                env=env,
                pass_fds=fds,
            )
        finally:
            for listener in listeners:
                listener.close()
        if self._process.poll() is not None:
            raise HarnessError(
                f"the virtual Bluetooth link exited; see {self._log_path}"
            )

    def power_cycle_watch(self):
        """Reset the watch's controller as a power cycle would: its links
        drop (the phone sees a supervision timeout) and it forgets any
        partly received HCI packet."""
        with socket.create_connection(("127.0.0.1", self.control_port), 5) as s:
            s.sendall(b"0\n")
            if s.makefile().readline().strip() != "ok":
                raise HarnessError("the virtual Bluetooth link did not reset")

    def set_host_address(self, address):
        """Give the harness's controller a public address, or none with
        None, which is how it starts: a phone over LE is known by the
        address it takes itself."""
        with socket.create_connection(("127.0.0.1", self.control_port), 5) as s:
            s.sendall(f"address {address or ''}\n".encode())
            if s.makefile().readline().strip() != "ok":
                raise HarnessError("the virtual Bluetooth link took no address")

    def stop(self):
        if self._process is not None:
            self._process.terminate()
            try:
                self._process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self._process.kill()
                self._process.wait()
            self._process = None
        if self._log is not None:
            self._log.close()
            self._log = None


def _controller_class():
    """Bumble's controller, answering a scan with the advertiser's scan
    response data: Bumble's own repeats the advertising data. It also takes
    peers off the resolving list."""
    import dataclasses

    from bumble import hci
    from bumble.controller import Controller

    legacy_response = hci.HCI_LE_Advertising_Report_Event.EventType.SCAN_RSP
    extended_response = (
        hci.HCI_LE_Extended_Advertising_Report_Event.EventType.SCAN_RESPONSE
    )

    class ScanResponseController(Controller):
        _scan_response = None

        def _advertiser_scan_response(self, address):
            for controller in self.link.controllers:
                advertiser = controller.le_legacy_advertiser
                if advertiser.enabled and advertiser.address == address:
                    return bytes(advertiser.scan_response_data)
            return None

        def on_advertising_pdu(self, pdu):
            self._scan_response = self._advertiser_scan_response(pdu.advertiser_address)
            try:
                super().on_advertising_pdu(pdu)
            finally:
                self._scan_response = None

        def send_hci_packet(self, packet):
            if self._scan_response is not None and isinstance(
                packet,
                (
                    hci.HCI_LE_Advertising_Report_Event,
                    hci.HCI_LE_Extended_Advertising_Report_Event,
                ),
            ):
                reports = []
                for report in packet.reports:
                    if (
                        isinstance(packet, hci.HCI_LE_Extended_Advertising_Report_Event)
                        and report.event_type & extended_response
                    ) or report.event_type == legacy_response:
                        report = dataclasses.replace(report, data=self._scan_response)
                    reports.append(report)
                packet = type(packet)(reports)
            super().send_hci_packet(packet)

        def on_hci_le_remove_device_from_resolving_list_command(self, command):
            """Bumble has no class for this command, and so leaves it
            unanswered."""
            self.send_hci_packet(
                hci.HCI_Command_Complete_Event(
                    num_hci_command_packets=1,
                    command_opcode=command.op_code,
                    return_parameters=hci.HCI_StatusReturnParameters(
                        hci.HCI_ErrorCode.SUCCESS
                    ),
                )
            )

    class DualModeController(ScanResponseController):
        """Also a Bluetooth Classic controller, with what Bumble's lacks of
        one for a host that keeps link keys and encrypts its links: the key
        of a peer is asked of the hosts before they pair again, encryption
        can be turned on, and its key size read."""

        lmp_features = (
            hci.LmpFeatureMask.LE_SUPPORTED_CONTROLLER
            | hci.LmpFeatureMask.EXTENDED_FEATURES
            | hci.LmpFeatureMask.ENCRYPTION
            | hci.LmpFeatureMask.ROLE_SWITCH
            | hci.LmpFeatureMask.SNIFF_MODE
            | hci.LmpFeatureMask.SCO_LINK
            | hci.LmpFeatureMask.TRANSPARENT_SYNCHRONOUS_DATA
            | hci.LmpFeatureMask.EXTENDED_SCO_LINK_EV3_PACKETS
            | hci.LmpFeatureMask.ENHANCED_DATA_RATE_ESCO_2_MBPS_MODE
            | hci.LmpFeatureMask.SECURE_SIMPLE_PAIRING_CONTROLLER_SUPPORT
            | hci.LmpFeatureMask.SIMULTANEOUS_LE_AND_BR_EDR_TO_SAME_DEVICE_CAPABLE_CONTROLLER
        )
        # What a link is encrypted with, in bytes
        encryption_key_size = 16

        def __init__(self, *args, **kwargs):
            super().__init__(*args, **kwargs)
            # Peers this host asked to authenticate, and those that asked it:
            # the controller and the key of the one that asked
            self._authenticating = set()
            self._challenged = {}

        def _peer(self, address):
            return self.link.find_classic_controller(address)

        def _authentication_complete(self, address, status):
            connection = self.classic_connections.get(address)
            if connection is not None:
                self.send_hci_packet(
                    hci.HCI_Authentication_Complete_Event(
                        status=status, connection_handle=connection.handle
                    )
                )

        def _challenge(self, initiator, key):
            """The peer authenticates with a key: this host is asked for
            its own."""
            self._challenged[initiator.public_address] = (initiator, key)
            self.send_hci_packet(
                hci.HCI_Link_Key_Request_Event(bd_addr=initiator.public_address)
            )

        def on_hci_authentication_requested_command(self, command):
            connection = self.find_classic_connection_by_handle(
                command.connection_handle
            )
            if connection is None:
                super().on_hci_authentication_requested_command(command)
                return
            self._send_hci_command_status(
                hci.HCI_COMMAND_STATUS_PENDING, command.op_code
            )
            self._authenticating.add(connection.peer_address)
            self.send_hci_packet(
                hci.HCI_Link_Key_Request_Event(bd_addr=connection.peer_address)
            )

        def on_hci_link_key_request_reply_command(self, command):
            address = command.bd_addr
            success = hci.HCI_StatusAndAddressReturnParameters(
                status=hci.HCI_ErrorCode.SUCCESS, bd_addr=address
            )
            if address in self._authenticating:
                self._authenticating.discard(address)
                peer = self._peer(address)
                if peer is None:
                    self._authentication_complete(
                        address, hci.HCI_ErrorCode.PAGE_TIMEOUT_ERROR
                    )
                else:
                    peer._challenge(self, command.link_key)
                return success
            if address in self._challenged:
                initiator, key = self._challenged.pop(address)
                initiator._authentication_complete(
                    self.public_address,
                    hci.HCI_ErrorCode.SUCCESS
                    if key == command.link_key
                    else hci.HCI_ErrorCode.AUTHENTICATION_FAILURE_ERROR,
                )
                return success
            return super().on_hci_link_key_request_reply_command(command)

        def on_hci_link_key_request_negative_reply_command(self, command):
            address = command.bd_addr
            success = hci.HCI_StatusAndAddressReturnParameters(
                status=hci.HCI_ErrorCode.SUCCESS, bd_addr=address
            )
            connection = self.classic_connections.get(address)
            if address in self._authenticating and connection is not None:
                # No key: the hosts pair
                self._authenticating.discard(address)
                connection.ssp_state.is_initiator = True
                self.send_hci_packet(
                    hci.HCI_IO_Capability_Request_Event(bd_addr=address)
                )
                return success
            if address in self._challenged:
                initiator, _ = self._challenged.pop(address)
                initiator._authentication_complete(
                    self.public_address, hci.HCI_ErrorCode.PIN_OR_KEY_MISSING_ERROR
                )
                return success
            return super().on_hci_link_key_request_negative_reply_command(command)

        def _encryption_change(self, address, enabled):
            connection = self.classic_connections.get(address)
            if connection is not None:
                self.send_hci_packet(
                    hci.HCI_Encryption_Change_Event(
                        status=hci.HCI_ErrorCode.SUCCESS,
                        connection_handle=connection.handle,
                        encryption_enabled=enabled,
                    )
                )

        def on_hci_set_connection_encryption_command(self, command):
            connection = self.find_classic_connection_by_handle(
                command.connection_handle
            )
            if connection is None:
                self._send_hci_command_status(
                    hci.HCI_ErrorCode.UNKNOWN_CONNECTION_IDENTIFIER_ERROR,
                    command.op_code,
                )
                return
            self._send_hci_command_status(
                hci.HCI_COMMAND_STATUS_PENDING, command.op_code
            )
            self._encryption_change(connection.peer_address, command.encryption_enable)
            peer = self._peer(connection.peer_address)
            if peer is not None:
                peer._encryption_change(self.public_address, command.encryption_enable)

        def on_hci_read_encryption_key_size_command(self, command):
            return hci.HCI_Read_Encryption_Key_Size_ReturnParameters(
                status=hci.HCI_ErrorCode.SUCCESS,
                connection_handle=command.connection_handle,
                key_size=self.encryption_key_size,
            )

        def on_hci_write_default_link_policy_settings_command(self, _command):
            return hci.HCI_StatusReturnParameters(hci.HCI_ErrorCode.SUCCESS)

    return DualModeController


def _link_class():
    """Bumble's link, carrying a connection's data from the address the
    connection uses: Bumble's own always sends from the random one, which a
    controller advertising from its public address is not known by."""
    import asyncio

    from bumble import core
    from bumble.link import LocalLink

    class AddressedLink(LocalLink):
        def send_acl_data(
            self, sender_controller, destination_address, transport, data
        ):
            connection = sender_controller.le_connections.get(destination_address)
            if transport != core.PhysicalTransport.LE or connection is None:
                super().send_acl_data(
                    sender_controller, destination_address, transport, data
                )
                return
            destination = self.find_le_controller(destination_address)
            if destination is not None:
                asyncio.get_running_loop().call_soon(
                    destination.on_link_acl_data,
                    connection.self_address,
                    transport,
                    data,
                )

    return AddressedLink


async def _open_server(sock):
    """An H4 transport for whoever last connected to ``sock``. Bumble's own
    loses its client when the one before it is seen to leave only later."""
    import asyncio

    from bumble.transport.common import StreamPacketSource, Transport

    class Sink:
        client = None

        def on_packet(self, packet):
            if self.client is not None:
                self.client.write(packet)

    source = StreamPacketSource()
    sink = Sink()

    class Client(asyncio.Protocol):
        def connection_made(self, transport):
            self._transport = transport
            sink.client = transport
            source.parser.reset()

        def connection_lost(self, _error):
            if sink.client is self._transport:
                sink.client = None

        def data_received(self, data):
            if sink.client is self._transport:
                source.data_received(data)

    server = await asyncio.get_running_loop().create_server(Client, sock=sock)
    transport = Transport(source, sink)
    transport.server = server
    return transport


def _serve(watch_address, controller_fds, control_fd):
    """Run linked software controllers, one per listening socket, and power
    cycle the one a line on the ``control_fd`` socket names. The first is
    the watch's, with ``watch_address`` for its public address if any."""
    import asyncio

    import bumble.logging
    from bumble import core, hci, ll

    Controller = _controller_class()
    Link = _link_class()

    async def main():
        link = Link()
        opened = []
        controllers = []
        host_address = None

        def attach(index):
            transport = opened[index]
            transport.source.parser.reset()
            return Controller(
                f"C{index}",
                host_source=transport.source,
                host_sink=transport.sink,
                link=link,
                public_address=(watch_address or None) if index == 0 else host_address,
            )

        def power_off(controller):
            controller.le_legacy_advertiser.stop()
            for advertising_set in controller.advertising_sets.values():
                advertising_set.stop()
            for connection in list(controller.le_connections.values()):
                try:
                    connection.send_ll_control_pdu(
                        ll.TerminateInd(hci.HCI_CONNECTION_TIMEOUT_ERROR)
                    )
                except core.InvalidArgumentError:
                    pass
            controller.le_connections.clear()
            controller.host = None
            link.remove_controller(controller)

        async def on_control(reader, writer):
            nonlocal host_address

            while line := await reader.readline():
                command = line.decode().split()
                if command[0] == "address":
                    # Of the harness's controller, also once it is reset
                    host_address = command[1] if len(command) > 1 else None
                    controllers[1].public_address = hci.Address(
                        host_address or "00:00:00:00:00:00",
                        hci.Address.PUBLIC_DEVICE_ADDRESS,
                    )
                else:
                    index = int(command[0])
                    power_off(controllers[index])
                    controllers[index] = attach(index)
                writer.write(b"ok\n")
                await writer.drain()
            writer.close()

        for fd in controller_fds:
            sock = socket.socket(fileno=fd)
            opened.append(await _open_server(sock))
            controllers.append(attach(len(controllers)))
        await asyncio.start_server(on_control, sock=socket.socket(fileno=control_fd))
        await asyncio.get_running_loop().create_future()

    bumble.logging.setup_basic_logging()
    asyncio.run(main())


if __name__ == "__main__":
    _serve(sys.argv[1], [int(fd) for fd in sys.argv[2:-1]], int(sys.argv[-1]))
