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

"""Transport-agnostic Econet hardware management for the beebium client.

Transport-specific operations (peer table, cable plug, status query)
live on the relevant transport service:

  - AUN: see ``beebium.ext.econet.aun.Aun`` (wraps AunService)
  - Piconet: see ``beebium.ext.econet.piconet.Piconet`` (wraps PiconetService)

Use ``Beebium.transport`` (``EconetTransport``) to discover which one
is loaded, and ``bbc.transport[Aun]`` / ``bbc.transport[Piconet]`` to reach
its adapter.
"""

from __future__ import annotations

from collections.abc import Iterator
from dataclasses import dataclass

from beebium.client._proto import econet_pb2, econet_pb2_grpc
from beebium.client._repr import facade_repr
from beebium.client.exceptions import EconetError


@dataclass(frozen=True)
class AdlcStatus:
    """MC6854 ADLC register state."""

    cr1: int
    cr2: int
    cr3: int
    cr4: int
    sr1: int
    sr2: int
    irq_output: bool
    tx_fifo_empty: bool
    tx_fifo_full: bool
    rx_fifo_empty: bool
    rx_fifo_full: bool
    tx_frame_field: str
    rx_frame_field: str
    pse_level: int
    cts_input: bool


@dataclass(frozen=True)
class EconetFrameInfo:
    """A frame observed crossing the transport."""

    frame_type: str
    dest_net: int
    dest_stn: int
    src_net: int
    src_stn: int
    port: int
    control_byte: int

    #: The payload's true size, which may exceed ``len(data)``.
    data_length: int

    #: The leading bytes of the payload. Compare with ``data_length`` to tell
    #: whether the server truncated it.
    data: bytes

    #: The AUN transaction handle. A peer retransmitting an unacknowledged
    #: frame reuses its handle, so two frames sharing one are the same
    #: transmission rather than two transactions carrying like bytes.
    handle: int = 0

    @property
    def truncated(self) -> bool:
        """True if the payload was longer than the bytes retained."""
        return self.data_length > len(self.data)


@dataclass(frozen=True)
class EconetEvent:
    """Something that happened on the Econet transport."""

    #: "frame_sent", "frame_received", "connection_change", or "unknown".
    type: str

    #: Monotonic. A gap means events were lost.
    sequence: int

    #: Present for frame_sent and frame_received.
    frame: EconetFrameInfo | None = None

    #: Meaningful for connection_change.
    connected: bool = False


@dataclass(frozen=True)
class HandshakeStatus:
    """Four-way handshake state."""

    stage: str
    flag_fill_active: bool

    # Inbound holding queue. Packets arriving while the handshake is in a
    # stage that cannot use them are held and re-offered rather than dropped.
    # ``frames_dropped`` being non-zero means a peer is offering traffic
    # faster than the handshake can consume it.
    frames_held: int = 0
    frames_redelivered: int = 0
    frames_expired: int = 0
    frames_dropped: int = 0


@dataclass(frozen=True)
class EconetStatus:
    """Transport-agnostic Econet hardware status.

    For AUN-specific status (port, peer count) use
    ``beebium.ext.econet.aun.Aun.status``. For Piconet-specific status (device
    path, serial open) use ``beebium.ext.econet.piconet.Piconet.status``.
    """

    has_econet_socket: bool
    enabled: bool
    # The CONFIGURED station number (0 if disabled): what the station links
    # present now. The guest adopts it at its next Break.
    station_id: int
    aun_mode: bool
    connected: bool
    adlc: AdlcStatus | None
    handshake: HandshakeStatus | None
    tick_count: int = 0
    cr1_0x82_write_count: int = 0
    rx_frames_received_count: int = 0
    rx_blocked_by_reset_count: int = 0
    scout_ack_generated_count: int = 0
    tx_frames_from_beeb_count: int = 0
    unexpected_tx_reset_count: int = 0
    tx_from_idle_count: int = 0
    max_handshake_timer_seen: int = 0
    watchdog_timeout_count: int = 0
    # Retransmissions of a frame the guest already had, answered for it. Only
    # a transport that numbers its frames (AUN) can recognise one.
    duplicate_frames_acked_count: int = 0
    send_stage_log: str = ""
    ticks_with_timer_active: int = 0
    # The station number IN FORCE (0 if disabled): the number the guest is
    # using -- what it read from the station links on its first read since
    # the last reset, the read with which a filing system takes its number at
    # boot; until it has read, the configured number.
    station_in_force: int = 0
    # The station numbers a station may have, inclusive, as the server
    # enforces them; given whenever has_econet_socket, fitted or not.
    station_min: int = 0
    station_max: int = 0

    @property
    def station_change_pending(self) -> bool:
        """True when a renumber waits for the guest to adopt it at the next Break.

        The configured number (``station_id``) differs from the number the
        guest is using (``station_in_force``). Changing the number from the
        sidebar or ``set_station_id`` does this; a Break resolves it, and
        ``watch_status`` reports the moment it does.
        """
        return self.enabled and self.station_id != self.station_in_force


_EVENT_TYPE_NAMES = {
    econet_pb2.ECONET_EVENT_FRAME_SENT: "frame_sent",
    econet_pb2.ECONET_EVENT_FRAME_RECEIVED: "frame_received",
    econet_pb2.ECONET_EVENT_CONNECTION_CHANGE: "connection_change",
}


def _response_to_event(response) -> EconetEvent:
    frame = None
    if response.HasField("frame"):
        f = response.frame
        frame = EconetFrameInfo(
            frame_type=f.frame_type,
            dest_net=f.dest_net,
            dest_stn=f.dest_stn,
            src_net=f.src_net,
            src_stn=f.src_stn,
            port=f.port,
            control_byte=f.control_byte,
            data_length=f.data_length,
            handle=f.handle,
            data=f.data,
        )
    return EconetEvent(
        type=_EVENT_TYPE_NAMES.get(response.type, "unknown"),
        sequence=response.sequence,
        frame=frame,
        connected=response.connected,
    )


def _response_to_status(response: econet_pb2.GetEconetStatusResponse) -> EconetStatus:
    """Convert a GetEconetStatusResponse proto into an EconetStatus dataclass."""
    adlc = None
    if response.HasField("adlc"):
        a = response.adlc
        adlc = AdlcStatus(
            cr1=a.cr1,
            cr2=a.cr2,
            cr3=a.cr3,
            cr4=a.cr4,
            sr1=a.sr1,
            sr2=a.sr2,
            irq_output=a.irq_output,
            tx_fifo_empty=a.tx_fifo_empty,
            tx_fifo_full=a.tx_fifo_full,
            rx_fifo_empty=a.rx_fifo_empty,
            rx_fifo_full=a.rx_fifo_full,
            tx_frame_field=a.tx_frame_field,
            rx_frame_field=a.rx_frame_field,
            pse_level=a.pse_level,
            cts_input=a.cts_input,
        )

    handshake = None
    if response.HasField("handshake"):
        h = response.handshake
        handshake = HandshakeStatus(
            stage=h.stage,
            flag_fill_active=h.flag_fill_active,
            frames_held=h.frames_held,
            frames_redelivered=h.frames_redelivered,
            frames_expired=h.frames_expired,
            frames_dropped=h.frames_dropped,
        )

    return EconetStatus(
        has_econet_socket=response.has_econet_socket,
        enabled=response.enabled,
        station_id=response.station_id,
        station_in_force=response.station_in_force,
        station_min=response.station_min,
        station_max=response.station_max,
        aun_mode=response.aun_mode,
        connected=response.connected,
        adlc=adlc,
        handshake=handshake,
        tick_count=response.tick_count,
        cr1_0x82_write_count=response.cr1_0x82_write_count,
        rx_frames_received_count=response.rx_frames_received_count,
        rx_blocked_by_reset_count=response.rx_blocked_by_reset_count,
        scout_ack_generated_count=response.scout_ack_generated_count,
        tx_frames_from_beeb_count=response.tx_frames_from_beeb_count,
        unexpected_tx_reset_count=response.unexpected_tx_reset_count,
        tx_from_idle_count=response.tx_from_idle_count,
        max_handshake_timer_seen=response.max_handshake_timer_seen,
        watchdog_timeout_count=response.watchdog_timeout_count,
        duplicate_frames_acked_count=response.duplicate_frames_acked_count,
        send_stage_log=response.send_stage_log,
        ticks_with_timer_active=response.ticks_with_timer_active,
    )


class Econet:
    """Transport-agnostic Econet hardware management.

    Provides access to Econet hardware fitting / removal, station ID,
    and the transport-agnostic status query (ADLC registers, handshake
    state, frame counters).

    Transport-specific operations (peer table, cable plug, port info)
    live on a separate client class -- see ``beebium.ext.econet.aun.Aun`` and
    ``beebium.ext.econet.piconet.Piconet``.

    Usage:
        # Fit Econet with station 254 (on a server launched without a
        # station number; the configured transport brings up its backend)
        port = bbc.econet.enable(station_id=254)

        # Discover which transport is loaded
        active = bbc.transport.active
        if active and active.name == "aun":
            bbc.transport[Aun].add_peer(net=0, stn=1, ip_address="192.168.1.100")

        # Check the generic status
        status = bbc.econet.status
        print(f"Station {status.station_id}, enabled={status.enabled}")

        # Disable
        bbc.econet.disable()
    """

    def __init__(self, stub: econet_pb2_grpc.EconetServiceStub):
        """Create an Econet interface.

        Args:
            stub: The gRPC stub for the EconetService.
        """
        self._stub = stub

    def __repr__(self) -> str:
        return facade_repr(self, "the Econet interface (MC6854 ADLC)")

    @property
    def status(self) -> EconetStatus:
        """Get Econet hardware status."""
        request = econet_pb2.GetEconetStatusRequest()
        response = self._stub.GetEconetStatus(request)
        return _response_to_status(response)

    def watch_status(self, *, min_interval_ms: int = 0) -> Iterator[EconetStatus]:
        """Stream Econet status changes.

        The server pushes an initial snapshot on subscription, then a new
        snapshot whenever status visible on EconetService changes
        (enable/disable, station ID change, the guest adopting a station
        number at Break, transport link up/down, or a change in the AUN
        station collisions in effect). The stream stays
        open until the client cancels or the server shuts down.

        Args:
            min_interval_ms: Minimum interval between pushes (0 = server
                default, typically 50ms). The server only pushes on
                change, so this caps update rate rather than forcing
                periodic traffic.

        Yields:
            EconetStatus for each change.
        """
        request = econet_pb2.WatchEconetStatusRequest(min_interval_ms=min_interval_ms)
        for response in self._stub.WatchEconetStatus(request):
            yield _response_to_status(response)

    def events(self, *, max_batch: int = 0,
               min_interval_ms: int = 0) -> Iterator[EconetEvent]:
        """Stream frames as they cross the transport.

        This is the view the emulated screen cannot give: what actually went
        out on the network and what actually came back. Frames are observed
        just above the wire, so they are typed frames after the four-way
        handshake has done its translation.

        The stream starts from the moment of subscription rather than
        replaying history, and a quiet network produces nothing at all.

        Args:
            max_batch: Maximum events the server sends per push (0 = server
                default, 64).
            min_interval_ms: Minimum interval between pushes (0 = server
                default, 20ms). The server only pauses once it has caught
                up, so a burst drains promptly.

        Yields:
            EconetEvent for each frame or connection change. ``sequence`` is
            monotonic: a gap means events were lost because this subscriber
            fell further behind than the server's ring buffer reaches, which
            is worth noticing rather than papering over.

        Raises:
            grpc.RpcError: FAILED_PRECONDITION if no Econet hardware is
                fitted, since there would be nothing to observe.
        """
        request = econet_pb2.SubscribeEconetEventsRequest(
            max_batch=max_batch,
            min_interval_ms=min_interval_ms,
        )
        for response in self._stub.SubscribeEconetEvents(request):
            yield _response_to_event(response)

    @property
    def is_enabled(self) -> bool:
        """True if Econet hardware is currently fitted."""
        return self.status.enabled

    @property
    def station_id(self) -> int:
        """Station number (1-254, 0 if disabled)."""
        return self.status.station_id

    def enable(
        self,
        station_id: int,
        *,
        aun_port: int = 0,
        no_network: bool = False,
    ) -> int:
        """Fit Econet hardware with a station number.

        Unless ``no_network`` is set, the server's configured transport
        (``--aun`` / ``--piconet`` / a preset) brings up its backend; with no
        transport configured the server binds a bare AUN socket on net 0.
        Fails if Econet is already fitted, as it is from launch whenever a
        station number is configured (``--station`` or a preset).

        Args:
            station_id: Station number (1-254).
            aun_port: UDP port for the AUN socket (0 = use default 32768);
                passed to the transport as its port setting.
            no_network: If True, fit hardware with no network connection.

        Returns:
            The port the backend reports as bound (useful when 0/default was
            requested); 0 with ``no_network``.

        Raises:
            EconetError: If the operation fails.
        """
        request = econet_pb2.EnableEconetRequest(
            station_id=station_id,
            aun_port=aun_port,
            no_network=no_network,
        )
        response = self._stub.EnableEconet(request)
        if not response.success:
            raise EconetError(response.error)
        return response.actual_aun_port

    def set_station_id(self, station_id: int) -> None:
        """Set the station number, as if changing the station links.

        On the Model B this is equivalent to changing the 8 address links.
        The guest's NFS/ANFS ROM re-reads the station number on its next
        Break; the transport is told at once (AUN re-announces the new number
        and re-runs its collision checks).

        Args:
            station_id: Station number (1-254).

        Raises:
            EconetError: If the operation fails.
        """
        request = econet_pb2.SetStationIdRequest(station_id=station_id)
        response = self._stub.SetStationId(request)
        if not response.success:
            raise EconetError(response.error)

    def disable(self) -> None:
        """Remove Econet hardware.

        Drops the station and the transport's backend; for AUN, closes the
        socket and stops announcing and browsing.

        Raises:
            EconetError: If the operation fails.
        """
        request = econet_pb2.DisableEconetRequest()
        response = self._stub.DisableEconet(request)
        if not response.success:
            raise EconetError(response.error)
