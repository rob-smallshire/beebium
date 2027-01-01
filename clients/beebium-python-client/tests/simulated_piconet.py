# Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

"""A Piconet adapter simulated on a pseudo-terminal, for tests without one.

A server given ``--piconet device_path=<SimulatedPiconet.device_path>`` opens
the pseudo-terminal as it would the adapter's serial port. Beyond the adapter,
in place of an Econet, is one station that speaks AUN over UDP: another Beebium.

The simulation keeps the property of the adapter that matters to the server:
a packet for the server's station is acknowledged to its sender as soon as it
arrives, before the emulated machine has seen it, so the sender never repeats
one the machine then misses.

The line protocol is the one in src/extensions/piconet (Commands.hpp and
Events.hpp); the AUN packet is the one in AunPacket.hpp.
"""

from __future__ import annotations

import base64
import os
import select
import socket
import threading

AUN_BROADCAST = 1
AUN_UNICAST = 2
AUN_ACK = 3
AUN_IMMEDIATE = 5
AUN_IMMEDIATE_REPLY = 6

MACHINE_PEEK_CONTROL = 0x08
#: What a BBC Micro with NFS 3.60 answers a MachinePeek with.
MACHINE_PEEK_REPLY = bytes((0x01, 0x00, 0x60, 0x03))

#: Bytes of argument carried by the scout of a port 0 operation: POKE, JSR,
#: user and operating system procedure calls.
SCOUT_ARGUMENT_LENGTHS = {0x02: 8, 0x03: 4, 0x04: 4, 0x05: 4}


class SimulatedPiconet:
    """The adapter, and the one AUN station on the network beyond it.

    Args:
        udp_port: The UDP port the peer knows the server's station by.
        peer_station: The peer's station number, in net 0.
        peer_udp_port: The UDP port the peer listens on, on this host.
    """

    def __init__(self, udp_port: int, peer_station: int, peer_udp_port: int):
        import tty  # with os.openpty, not available on Windows

        self._peer_station = peer_station
        self._peer_address = ("127.0.0.1", peer_udp_port)
        self._station = 0
        self._listening = False
        self._handle = 0
        self._command = b""
        self._controller_fd, self._device_fd = os.openpty()
        tty.setraw(self._device_fd)
        self.device_path = os.ttyname(self._device_fd)
        self._socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._socket.bind(("127.0.0.1", udp_port))
        self._stop_read_fd, self._stop_write_fd = os.pipe()
        self._thread = threading.Thread(target=self._run, name="simulated-piconet", daemon=True)
        self._thread.start()

    def close(self) -> None:
        os.write(self._stop_write_fd, b"x")
        self._thread.join()
        self._socket.close()
        for fd in (self._controller_fd, self._device_fd, self._stop_read_fd, self._stop_write_fd):
            os.close(fd)

    def __enter__(self) -> SimulatedPiconet:
        return self

    def __exit__(self, *exc_info) -> None:
        self.close()

    def _run(self) -> None:
        sources = [self._controller_fd, self._socket, self._stop_read_fd]
        while True:
            ready, _, _ = select.select(sources, [], [])
            if self._stop_read_fd in ready:
                return
            if self._controller_fd in ready:
                *commands, self._command = (
                    self._command + os.read(self._controller_fd, 65536)
                ).split(b"\r")
                for command in commands:
                    self._obey(command.decode("ascii").split(" "))
            if self._socket in ready:
                try:
                    self._receive(self._socket.recv(65536))
                except ConnectionError:
                    pass  # the peer is not listening yet, or no longer

    def _tell_server(self, event: str) -> None:
        remaining = event.encode("ascii") + b"\r\n"
        while remaining:
            remaining = remaining[os.write(self._controller_fd, remaining):]

    def _send_to_peer(
        self, kind: int, port: int, control: int, data: bytes = b"", handle: int | None = None
    ) -> None:
        if handle is None:
            self._handle += 4
            handle = self._handle
        header = bytes((kind, port, control & 0x7F, 0)) + handle.to_bytes(4, "little")
        self._socket.sendto(header + data, self._peer_address)

    def _obey(self, words: list[str]) -> None:
        """Act on one command from the server."""
        match words:
            case ["STATUS"]:
                self._tell_server(f"STATUS 2.0.17 {self._station} 00 {int(self._listening)}")
            case ["SET_MODE", mode]:
                self._listening = mode == "LISTEN"
            case ["SET_STATION", station]:
                self._station = int(station)
            case ["TX", station, net, control, port, data, *scout_argument]:
                if (int(net), int(station)) != (0, self._peer_station):
                    self._tell_server("TX_RESULT NO_SCOUT_ACK")
                    return
                payload = b"".join(base64.b64decode(field) for field in (*scout_argument, data))
                self._send_to_peer(AUN_UNICAST, int(port), int(control), payload)
                self._tell_server("TX_RESULT OK")
            case ["BCAST", data]:
                control, port, *payload = base64.b64decode(data)
                self._send_to_peer(AUN_BROADCAST, port, control, bytes(payload))
                self._tell_server("TX_RESULT OK")

    def _receive(self, packet: bytes) -> None:
        """Act on one AUN packet from the peer."""
        if len(packet) < 8 or not self._listening:
            return
        kind, port, control, _ = packet[:4]
        handle = int.from_bytes(packet[4:8], "little")
        payload = packet[8:]
        from_peer = bytes((self._peer_station, 0))
        scout_end = bytes((control | 0x80, port))
        if kind == AUN_IMMEDIATE and control == MACHINE_PEEK_CONTROL:
            # The adapter answers this itself.
            self._send_to_peer(AUN_IMMEDIATE_REPLY, port, control, MACHINE_PEEK_REPLY, handle)
        elif kind == AUN_UNICAST:
            self._send_to_peer(AUN_ACK, port, control, handle=handle)
            addresses = bytes((self._station, 0)) + from_peer
            split = SCOUT_ARGUMENT_LENGTHS.get(control, 0) if port == 0 else 0
            scout = addresses + scout_end + payload[:split]
            self._tell_server(f"RX_TRANSMIT {_b64(scout)} {_b64(addresses + payload[split:])}")
        elif kind == AUN_BROADCAST:
            self._tell_server(f"RX_BROADCAST {_b64(b'\xff\xff' + from_peer + scout_end + payload)}")


def _b64(data: bytes) -> str:
    return base64.b64encode(data).decode("ascii")
