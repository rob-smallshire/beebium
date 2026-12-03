# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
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

"""Pointing devices: the mouse or tracker ball in the machine's user port.

A pointing device reports motion, not position. The server keeps the guest's
pointer under the host's: this module sends it the host pointer's events and
reads back where it thinks the guest's pointer is. It wraps PointerService.
"""

from __future__ import annotations

import builtins
import queue
from collections.abc import Iterator
from dataclasses import dataclass
from enum import Enum

from beebium.client._proto import pointer_pb2, pointer_pb2_grpc
from beebium.client._repr import facade_repr


class PointerObserver(Enum):
    """How the server knows where the guest's pointer is."""

    NONE = "none"
    MEMORY = "memory"
    SPRITE = "sprite"


@dataclass(frozen=True)
class PointerButton:
    """One button of a pointing device."""

    id: str
    display_name: str


@dataclass(frozen=True)
class PointerDevice:
    """A pointing device attached to the machine, its buttons left to right."""

    pointer_id: str
    display_name: str
    buttons: tuple[PointerButton, ...]


@dataclass(frozen=True)
class PointerStatus:
    """What the server knows of the guest's pointer."""

    pointer_id: str
    observer: PointerObserver
    guest_position: tuple[float, float] | None
    """Where the guest's pointer is thought to be, in frame pixels."""
    converged: bool
    constrained: bool
    owed: tuple[int, int]
    """The counts the device has yet to pass to the guest."""
    last_sequence: int
    """The sequence number of the last event the server applied."""


_OBSERVERS = {
    pointer_pb2.POINTER_OBSERVER_NONE: PointerObserver.NONE,
    pointer_pb2.POINTER_OBSERVER_MEMORY: PointerObserver.MEMORY,
    pointer_pb2.POINTER_OBSERVER_SPRITE: PointerObserver.SPRITE,
}


def _to_status(status: pointer_pb2.PointerStatus) -> PointerStatus:
    position = None
    if status.HasField("guest_position"):
        position = (status.guest_position.x, status.guest_position.y)
    return PointerStatus(
        pointer_id=status.pointer_id,
        observer=_OBSERVERS[status.observer],
        guest_position=position,
        converged=status.converged,
        constrained=status.constrained,
        owed=(status.owed_x, status.owed_y),
        last_sequence=status.last_sequence,
    )


class Pointer:
    """Client for PointerService.

    Usage::

        bbc.pointer.move_to(100, 100)  # the host pointer arrives here
        bbc.pointer.move_to(150, 80)   # and the guest's follows it
        bbc.pointer.buttons(execute=True)
        bbc.pointer.release()

    The events go down one stream, opened by the first of them and ended by
    ``release()``; its end releases every button. Each call returns the event's
    sequence number at once, without waiting for the server:
    ``status().last_sequence`` tells when it has been applied. An event the
    server refuses ends the stream, and the error is raised, as
    ``grpc.RpcError``, by the next call or by ``release()``.

    Not for use from several threads at once.
    """

    def __init__(self, stub: pointer_pb2_grpc.PointerServiceStub):
        self._stub = stub
        self._pointer_id: str | None = None
        self._buttons: dict[str, bool] = {}
        self._sequence = 0
        self._events: queue.SimpleQueue[pointer_pb2.PointerEvent | None] | None = None
        self._call = None

    def __repr__(self) -> str:
        return facade_repr(self, "the pointing device (mouse, tracker ball)")

    @property
    def pointer_id(self) -> str:
        """The device the events are for: the first attached, unless set."""
        if self._pointer_id is None:
            devices = self.list()
            if not devices:
                raise ValueError("No pointing device is attached to this machine.")
            self._pointer_id = devices[0].pointer_id
        return self._pointer_id

    @pointer_id.setter
    def pointer_id(self, pointer_id: str) -> None:
        self._pointer_id = pointer_id

    def list(self) -> builtins.list[PointerDevice]:
        """The pointing devices attached to the machine; empty when there are none."""
        response = self._stub.ListPointers(pointer_pb2.ListPointersRequest())
        return [
            PointerDevice(
                pointer_id=p.pointer_id,
                display_name=p.display_name,
                buttons=tuple(PointerButton(b.id, b.display_name) for b in p.buttons),
            )
            for p in response.pointers
        ]

    def move_to(self, x: float, y: float) -> int:
        """The host pointer is at this position, in frame pixels.

        The first position after a stream opens, or after ``leave_display()``,
        is where the two pointers are taken to meet, and moves nothing.
        """
        event = self._new_event()
        event.position.x = x
        event.position.y = y
        return self._send(event)

    def motion(self, dx: float, dy: float, view_width: float, view_height: float) -> int:
        """The host pointer moved by this many points, right and down, over a
        view of this size."""
        event = self._new_event()
        event.motion.dx_points = dx
        event.motion.dy_points = dy
        event.motion.view_width_points = view_width
        event.motion.view_height_points = view_height
        return self._send(event)

    def leave_display(self) -> int:
        """The host pointer went off the display."""
        event = self._new_event()
        event.left_display = True
        return self._send(event)

    def buttons(self, **pressed: bool) -> int:
        """Press or release buttons by id; the others stay as they are."""
        self._buttons.update(pressed)
        return self._send(self._new_event())

    def release(self) -> None:
        """End the stream, which releases every button, and wait for the server
        to have applied it all."""
        self._buttons.clear()
        if self._call is None:
            return
        call, self._call = self._call, None
        self._events.put(None)
        call.result()

    def status(self) -> PointerStatus:
        """What the server knows of the guest's pointer now."""
        statuses = self.watch_status()
        try:
            return next(statuses)
        finally:
            statuses.close()

    def watch_status(self) -> Iterator[PointerStatus]:
        """The status now, and again whenever it changes."""
        call = self._stub.WatchPointerStatus(
            pointer_pb2.WatchPointerStatusRequest(pointer_id=self.pointer_id)
        )
        try:
            for status in call:
                yield _to_status(status)
        finally:
            call.cancel()

    def _new_event(self) -> pointer_pb2.PointerEvent:
        self._sequence += 1
        event = pointer_pb2.PointerEvent(pointer_id=self.pointer_id, sequence=self._sequence)
        for button_id, pressed in self._buttons.items():
            event.buttons.add(id=button_id, pressed=pressed)
        return event

    def _send(self, event: pointer_pb2.PointerEvent) -> int:
        if self._call is not None and self._call.done():
            self.release()  # raises what ended it
        if self._call is None:
            events: queue.SimpleQueue[pointer_pb2.PointerEvent | None] = queue.SimpleQueue()
            self._events = events
            self._call = self._stub.StreamPointer.future(iter(events.get, None))
            # A stream that ends by itself lets go of the thread reading the queue.
            self._call.add_done_callback(lambda _: events.put(None))
        self._events.put(event)
        return event.sequence
