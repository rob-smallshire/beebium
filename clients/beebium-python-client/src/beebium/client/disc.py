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

"""Floppy disc drive management for the beebium client."""

from __future__ import annotations

import threading
import time
from collections.abc import Callable, Iterator
from dataclasses import dataclass
from enum import Enum
from pathlib import Path

from beebium.client._proto import disc_pb2, disc_pb2_grpc
from beebium.client._repr import facade_repr
from beebium.client.exceptions import DiscError


class DriveState(Enum):
    """Unified drive state."""

    EMPTY = "empty"
    LOADED = "loaded"
    EJECTING = "ejecting"


class DiscEventType(Enum):
    """Type of disc event."""

    INSERTED = "inserted"
    EJECTED = "ejected"
    FORCE_EJECTED = "force_ejected"
    EJECT_REQUESTED = "eject_requested"
    EJECT_CANCELLED = "eject_cancelled"
    MOTOR_ON = "motor_on"
    MOTOR_OFF = "motor_off"
    WRITE_FAILURE_CHANGED = "write_failure_changed"


class DiscErrorKind(Enum):
    """Why a disc operation failed.

    Travels on :class:`~beebium.client.exceptions.DiscError` alongside the
    human-readable message, so callers can branch on the kind of failure
    without parsing the text. UNSPECIFIED covers success and any failure the
    server did not classify.
    """

    UNSPECIFIED = "unspecified"
    CANNOT_OPEN = "cannot_open"
    EMPTY = "empty"
    READ_ERROR = "read_error"
    UNRECOGNISED = "unrecognised"
    LOAD_FAILED = "load_failed"
    NO_CONTROLLER = "no_controller"
    INVALID_DRIVE = "invalid_drive"
    DRIVE_OCCUPIED = "drive_occupied"
    UNKNOWN_LIBRARY_DISC = "unknown_library_disc"
    LIBRARY_DISC_IN_OTHER_DRIVE = "library_disc_in_other_drive"
    NO_DISC = "no_disc"
    NOT_BORROWED = "not_borrowed"
    READ_ONLY_ITEM = "read_only_item"
    # Disc.create_disc
    UNKNOWN_LABEL = "unknown_label"
    DESTINATION_EXISTS = "destination_exists"
    WRITE_FAILED = "write_failed"
    WRONG_EXTENSION = "wrong_extension"


_DISC_ERROR_KIND_FROM_PROTO = {
    disc_pb2.DISC_ERROR_KIND_UNSPECIFIED: DiscErrorKind.UNSPECIFIED,
    disc_pb2.DISC_ERROR_KIND_CANNOT_OPEN: DiscErrorKind.CANNOT_OPEN,
    disc_pb2.DISC_ERROR_KIND_EMPTY: DiscErrorKind.EMPTY,
    disc_pb2.DISC_ERROR_KIND_READ_ERROR: DiscErrorKind.READ_ERROR,
    disc_pb2.DISC_ERROR_KIND_UNRECOGNISED: DiscErrorKind.UNRECOGNISED,
    disc_pb2.DISC_ERROR_KIND_LOAD_FAILED: DiscErrorKind.LOAD_FAILED,
    disc_pb2.DISC_ERROR_KIND_NO_CONTROLLER: DiscErrorKind.NO_CONTROLLER,
    disc_pb2.DISC_ERROR_KIND_INVALID_DRIVE: DiscErrorKind.INVALID_DRIVE,
    disc_pb2.DISC_ERROR_KIND_DRIVE_OCCUPIED: DiscErrorKind.DRIVE_OCCUPIED,
    disc_pb2.DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC: DiscErrorKind.UNKNOWN_LIBRARY_DISC,
    disc_pb2.DISC_ERROR_KIND_LIBRARY_DISC_IN_OTHER_DRIVE: DiscErrorKind.LIBRARY_DISC_IN_OTHER_DRIVE,
    disc_pb2.DISC_ERROR_KIND_NO_DISC: DiscErrorKind.NO_DISC,
    disc_pb2.DISC_ERROR_KIND_NOT_BORROWED: DiscErrorKind.NOT_BORROWED,
    disc_pb2.DISC_ERROR_KIND_READ_ONLY_ITEM: DiscErrorKind.READ_ONLY_ITEM,
    disc_pb2.DISC_ERROR_KIND_DESTINATION_EXISTS: DiscErrorKind.DESTINATION_EXISTS,
    disc_pb2.DISC_ERROR_KIND_WRONG_EXTENSION: DiscErrorKind.WRONG_EXTENSION,
    disc_pb2.DISC_ERROR_KIND_WRITE_FAILED: DiscErrorKind.WRITE_FAILED,
}


_CREATE_DISC_ERROR_KIND_FROM_PROTO = {
    disc_pb2.CREATE_DISC_ERROR_KIND_UNSPECIFIED: DiscErrorKind.UNSPECIFIED,
    disc_pb2.CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL: DiscErrorKind.UNKNOWN_LABEL,
    disc_pb2.CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS: DiscErrorKind.DESTINATION_EXISTS,
    disc_pb2.CREATE_DISC_ERROR_KIND_WRITE_FAILED: DiscErrorKind.WRITE_FAILED,
    disc_pb2.CREATE_DISC_ERROR_KIND_WRONG_EXTENSION: DiscErrorKind.WRONG_EXTENSION,
}


def _disc_error_kind(value: int) -> DiscErrorKind:
    """Map a wire DiscErrorKind value to the client enum (unknown -> UNSPECIFIED)."""
    return _DISC_ERROR_KIND_FROM_PROTO.get(value, DiscErrorKind.UNSPECIFIED)


@dataclass(frozen=True)
class BlankDisc:
    """A blank disc template the server ships, from which :meth:`Disc.create_disc`
    makes a disc."""

    label: str  # the file name without its extension, e.g. "Acorn DFS 80T SS 200K"
    filename: str  # e.g. "Acorn DFS 80T SS 200K.ssd"
    kind: str  # "floppy"
    size_bytes: int


@dataclass(frozen=True)
class BlankHardDisc:
    """A blank hard disc template the server ships, from which
    :meth:`Disc.create_hard_disc` makes a hard disc."""

    label: str  # e.g. "Acorn ADFS 10 MB"
    size_bytes: int  # the size of the .dat it makes


@dataclass(frozen=True)
class DiscMetadata:
    """Information about a disc image."""

    name: str
    sides: int  # 1 for SSD, 2 for DSD
    write_protected: bool
    format: str  # e.g. "SSD", "ADL", "HFE v3"


@dataclass(frozen=True)
class DriveStatus:
    """Status of a single floppy drive."""

    drive: int  # 0 or 1
    state: DriveState
    disc_name: str
    disc_url: str
    motor_on: bool
    current_track: int
    write_protected: bool
    disc: DiscMetadata | None
    # A borrowed library disc's id and title (#321); empty for a disc from
    # the user's own file.
    library_id: str = ""
    library_title: str = ""
    # A sentence, while the image file cannot be written and the disc's changes
    # are held in the server's memory only; empty while it is saved normally.
    write_failure: str = ""


@dataclass(frozen=True)
class EjectResult:
    """What :meth:`Drive.eject` did."""

    # After an immediate eject whose disc had changes that could not be
    # written, a sentence saying that they were not saved; otherwise empty.
    write_failure: str = ""


@dataclass(frozen=True)
class DiscControllerStatus:
    """Overall disc subsystem status."""

    has_disc_controller: bool
    controller_type: str  # "WD1770", "8271", ""
    is_socketed: bool
    installed_controller_id: str
    drives: tuple[DriveStatus, ...]


@dataclass
class DiscEvent:
    """A disc subsystem event."""

    type: DiscEventType
    drive: int
    timestamp_cycles: int
    disc: DiscMetadata | None
    disc_url: str
    # DriveStatus.write_failure as it now is, on WRITE_FAILURE_CHANGED and
    # EJECT_CANCELLED events.
    write_failure: str = ""


class EventStreamHandle:
    """Handle for a background event stream."""

    def __init__(self, thread: threading.Thread, stop_event: threading.Event):
        """Create an event stream handle.

        Args:
            thread: The background thread running the stream.
            stop_event: Event to signal the stream to stop.
        """
        self._thread = thread
        self._stop_event = stop_event

    def __repr__(self) -> str:
        return facade_repr(self, "running" if self._thread.is_alive() else "stopped")

    def stop(self, timeout: float = 1.0) -> None:
        """Stop the background stream.

        Args:
            timeout: Maximum time to wait for the thread to stop (seconds).
        """
        self._stop_event.set()
        self._thread.join(timeout)

    @property
    def is_running(self) -> bool:
        """True if the stream is still running."""
        return self._thread.is_alive()


def _proto_state_to_drive_state(state: int) -> DriveState:
    """Convert proto DiscDriveState enum to DriveState."""
    if state == disc_pb2.DISC_DRIVE_STATE_EMPTY:
        return DriveState.EMPTY
    elif state == disc_pb2.DISC_DRIVE_STATE_LOADED:
        return DriveState.LOADED
    elif state == disc_pb2.DISC_DRIVE_STATE_EJECTING:
        return DriveState.EJECTING
    else:
        return DriveState.EMPTY


def _proto_event_type_to_event_type(event_type: int) -> DiscEventType:
    """Convert proto DiscEventType enum to DiscEventType."""
    mapping: dict[int, DiscEventType] = {
        disc_pb2.DISC_EVENT_INSERTED: DiscEventType.INSERTED,
        disc_pb2.DISC_EVENT_EJECTED: DiscEventType.EJECTED,
        disc_pb2.DISC_EVENT_FORCE_EJECTED: DiscEventType.FORCE_EJECTED,
        disc_pb2.DISC_EVENT_EJECT_REQUESTED: DiscEventType.EJECT_REQUESTED,
        disc_pb2.DISC_EVENT_EJECT_CANCELLED: DiscEventType.EJECT_CANCELLED,
        disc_pb2.DISC_EVENT_MOTOR_ON: DiscEventType.MOTOR_ON,
        disc_pb2.DISC_EVENT_MOTOR_OFF: DiscEventType.MOTOR_OFF,
        disc_pb2.DISC_EVENT_WRITE_FAILURE_CHANGED: DiscEventType.WRITE_FAILURE_CHANGED,
    }
    return mapping.get(event_type, DiscEventType.INSERTED)


def _proto_metadata_to_disc_metadata(proto: disc_pb2.DiscMetadata) -> DiscMetadata:
    """Convert proto DiscMetadata to DiscMetadata."""
    return DiscMetadata(
        name=proto.name,
        sides=proto.sides,
        write_protected=proto.write_protected,
        format=proto.format,
    )


def _path_to_url(path_or_url: str | Path) -> str:
    """Convert a path or URL to a file:// URL.

    A string is a URL only if it has "://", as the server reads it: a Windows
    drive path such as C:\\discs\\game.ssd parses with the scheme "c" but is a
    path, and becomes file:///C:/discs/game.ssd.
    """
    if isinstance(path_or_url, Path):
        return path_or_url.resolve().as_uri()

    if "://" in path_or_url:
        return path_or_url

    return Path(path_or_url).resolve().as_uri()


class Drive:
    """Single drive interface for convenient access.

    Usage:
        # Insert a disc
        bbc.disc.drive(0).insert("/path/to/game.ssd")

        # Check status
        if bbc.disc.drive(0).is_loaded:
            print(f"Disc: {bbc.disc.drive(0).name}")

        # Eject with safe eject
        bbc.disc.drive(0).eject()
    """

    def __init__(self, disc_service: Disc, drive_num: int):
        """Create a Drive interface.

        Args:
            disc_service: The parent Disc service.
            drive_num: The drive number (0 or 1).
        """
        self._disc = disc_service
        self._drive_num = drive_num

    def __repr__(self) -> str:
        return facade_repr(self, f"drive {self._drive_num}")

    @property
    def status(self) -> DriveStatus:
        """Get current drive status."""
        controller_status = self._disc.status
        for drive in controller_status.drives:
            if drive.drive == self._drive_num:
                return drive
        # Return a default empty status if drive not found
        return DriveStatus(
            drive=self._drive_num,
            state=DriveState.EMPTY,
            disc_name="",
            disc_url="",
            motor_on=False,
            current_track=0,
            write_protected=False,
            disc=None,
        )

    @property
    def state(self) -> DriveState:
        """Current drive state."""
        return self.status.state

    @property
    def is_empty(self) -> bool:
        """True if no disc is in the drive."""
        return self.state == DriveState.EMPTY

    @property
    def is_loaded(self) -> bool:
        """True if a disc is loaded and idle."""
        return self.state == DriveState.LOADED

    @property
    def is_ejecting(self) -> bool:
        """True if an eject is pending."""
        return self.state == DriveState.EJECTING

    @property
    def motor_on(self) -> bool:
        """True if the drive motor is running."""
        return self.status.motor_on

    @property
    def current_track(self) -> int:
        """Current head position (0-79)."""
        return self.status.current_track

    @property
    def name(self) -> str:
        """Disc name (empty string if no disc)."""
        return self.status.disc_name

    @property
    def disc(self) -> DiscMetadata | None:
        """Full disc metadata, or None if empty."""
        return self.status.disc

    def insert(
        self,
        path_or_url: str | Path,
        write_protect: bool = False,
    ) -> DiscMetadata:
        """Insert a disc image.

        The drive must be empty. Removing a disc is a deliberate
        :meth:`eject`, so that it goes through the safe eject path rather
        than being pulled out from under a spinning motor.

        Args:
            path_or_url: Local path or file:// URL to disc image.
            write_protect: Force write-protect regardless of file permissions.

        Returns:
            Metadata of inserted disc.

        Raises:
            DiscError: If the drive already holds a disc, or the image
                cannot be loaded.
        """
        url = _path_to_url(path_or_url)
        request = disc_pb2.InsertDiscRequest(
            drive=self._drive_num,
            url=url,
            write_protect_override=write_protect,
        )
        response = self._disc._stub.InsertDisc(request)
        if not response.success:
            raise DiscError(f"Failed to insert disc: {response.error}",
                            kind=_disc_error_kind(response.kind))
        return _proto_metadata_to_disc_metadata(response.disc)

    def insert_from_library(self, library_id: str, write_protect: bool = False) -> DiscMetadata:
        """Borrow a library disc (#321): insert this user's working copy of it.

        The copy is made from the library's read-only master the first time
        and kept, as the guest leaves it, across eject and relaunch. See
        :attr:`beebium.client.Beebium.library` for the ids.

        Args:
            library_id: The disc's library id, e.g. ``"hybrid-music-5000-system-4"``.
            write_protect: Force write-protect.

        Returns:
            Metadata of inserted disc; its name is the disc's title.

        Raises:
            DiscError: If the library has no such disc
                (:attr:`DiscErrorKind.UNKNOWN_LIBRARY_DISC`), it is already
                in the other drive, or the drive already holds a disc.
        """
        request = disc_pb2.InsertDiscRequest(
            drive=self._drive_num,
            url=library_id,
            write_protect_override=write_protect,
        )
        response = self._disc._stub.InsertDisc(request)
        if not response.success:
            raise DiscError(f"Failed to insert disc: {response.error}",
                            kind=_disc_error_kind(response.kind))
        return _proto_metadata_to_disc_metadata(response.disc)

    def save_copy(self, destination: str | Path, *, overwrite: bool = False) -> Path:
        """Save a Copy (#321): write the borrowed library disc, as it now
        stands, to `destination` on the server's host. The drive keeps the
        working copy. A destination without an extension gets the disc's.

        Raises:
            DiscError: If the drive holds no borrowed disc
                (:attr:`DiscErrorKind.NOT_BORROWED`, :attr:`DiscErrorKind.NO_DISC`),
                the destination exists, or its extension is not the disc's.
        """
        request = disc_pb2.SaveDiscCopyRequest(
            drive=self._drive_num, destination_path=str(destination), overwrite=overwrite)
        response = self._disc._stub.SaveDiscCopy(request)
        if not response.success:
            raise DiscError(response.error, kind=_disc_error_kind(response.kind))
        return Path(response.created_path)

    def restore_original(self) -> DiscMetadata:
        """Restore Original (#321): discard this user's working copy of the
        borrowed library disc and insert a fresh copy of the master.

        Raises:
            DiscError: If the drive holds no borrowed disc.
        """
        request = disc_pb2.RestoreOriginalDiscRequest(drive=self._drive_num)
        response = self._disc._stub.RestoreOriginalDisc(request)
        if not response.success:
            raise DiscError(response.error, kind=_disc_error_kind(response.kind))
        return _proto_metadata_to_disc_metadata(response.disc)

    def eject(
        self,
        immediate: bool = False,
        quiescence_ms: int = 500,
    ) -> EjectResult:
        """Eject the disc (safe eject by default).

        A safe eject waits for the motor to have been off for
        ``quiescence_ms`` and then completes. It waits for as long as that
        takes: the server never gives up and pulls the disc out of a
        spinning drive on its own. Ending the wait is this caller's
        decision -- eject again with ``immediate=True`` to force it, or
        :meth:`cancel_eject` to leave the disc where it is.

        Nor does a safe eject lose what the guest wrote: it is refused while
        the disc's image file cannot be written (:attr:`DriveStatus.write_failure`).
        ``immediate=True`` ejects the disc even so, and the result says what
        was not saved.

        Args:
            immediate: Skip the quiescence wait and eject now, whatever the
                drive is doing.
            quiescence_ms: Motor-off time required (default 500).

        Returns:
            An :class:`EjectResult`, whose ``write_failure`` is not empty when
            the disc left with changes that were not saved.

        Raises:
            DiscError: If drive is empty or request fails; of kind
                WRITE_FAILED if the disc's changes cannot be written.
        """
        request = disc_pb2.EjectDiscRequest(
            drive=self._drive_num,
            immediate=immediate,
            quiescence_ms=quiescence_ms,
        )
        response = self._disc._stub.EjectDisc(request)
        if not response.accepted:
            raise DiscError(f"Failed to eject disc: {response.error}",
                            kind=_disc_error_kind(response.kind))
        return EjectResult(write_failure=response.write_failure)

    def cancel_eject(self) -> None:
        """Abandon a pending safe eject, leaving the disc in the drive.

        Raises:
            DiscError: If no eject was pending.
        """
        request = disc_pb2.CancelEjectRequest(drive=self._drive_num)
        response = self._disc._stub.CancelEject(request)
        if not response.cancelled:
            raise DiscError(f"Failed to cancel eject: {response.error}",
                            kind=_disc_error_kind(response.kind))

    def wait_for_eject(self, timeout: float = 15.0) -> bool:
        """Block until the disc has been ejected.

        A safe eject completes when the drive falls quiet, and waits for as
        long as that takes -- the server never gives up on its own. So a
        False here does not mean the eject failed; it means the drive is
        still busy and will stay pending until this caller decides
        otherwise, by forcing it (``eject(immediate=True)``) or abandoning
        it (:meth:`cancel_eject`).

        Args:
            timeout: Maximum time to wait in seconds. An arbitrary bound on
                this caller's patience, not a property of the eject.

        Returns:
            True if ejected, False if still pending when the timeout expired.

        Raises:
            DiscError: Of kind WRITE_FAILED, if the server cancelled the eject
                because the disc's last changes could not be written.
        """
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            status = self.status
            if status.state == DriveState.EMPTY:
                return True
            if status.state == DriveState.LOADED and status.write_failure:
                raise DiscError(f"Failed to eject disc: {status.write_failure}",
                                kind=DiscErrorKind.WRITE_FAILED)
            time.sleep(0.05)
        return False


class Disc:
    """Floppy disc drive management.

    Provides access to floppy disc drives with insert/eject operations,
    status queries, and event streaming.

    Usage:
        # Quick access via drive helpers
        bbc.disc.drive(0).insert("game.ssd")
        bbc.disc.drive(1).insert("save.ssd")

        # Check controller status
        status = bbc.disc.status
        print(f"Controller: {status.controller_type}")

        # Stream events
        for event in bbc.disc.events():
            print(f"Drive {event.drive}: {event.type.value}")
    """

    def __init__(self, stub: disc_pb2_grpc.DiscServiceStub):
        """Create a Disc interface.

        Args:
            stub: The gRPC stub for the DiscService.
        """
        self._stub = stub
        self._drive0: Drive | None = None
        self._drive1: Drive | None = None

    def __repr__(self) -> str:
        return facade_repr(self, "the disc drives and their controller")

    def drive(self, num: int) -> Drive:
        """Get a Drive interface for drive 0 or 1.

        Args:
            num: Drive number (0 or 1).

        Returns:
            Drive interface for the specified drive.

        Raises:
            ValueError: If num is not 0 or 1.
        """
        if num == 0:
            return self.drive0
        elif num == 1:
            return self.drive1
        else:
            raise ValueError(f"Drive number must be 0 or 1, got {num}")

    @property
    def drive0(self) -> Drive:
        """Shortcut for drive(0)."""
        if self._drive0 is None:
            self._drive0 = Drive(self, 0)
        return self._drive0

    @property
    def drive1(self) -> Drive:
        """Shortcut for drive(1)."""
        if self._drive1 is None:
            self._drive1 = Drive(self, 1)
        return self._drive1

    @property
    def status(self) -> DiscControllerStatus:
        """Get overall disc controller status."""
        request = disc_pb2.GetDriveStatusRequest()
        response = self._stub.GetDriveStatus(request)

        drives = []
        for proto_drive in response.drives:
            disc_metadata = None
            if proto_drive.HasField("disc"):
                disc_metadata = _proto_metadata_to_disc_metadata(proto_drive.disc)

            drives.append(
                DriveStatus(
                    drive=proto_drive.drive,
                    state=_proto_state_to_drive_state(proto_drive.state),
                    disc_name=proto_drive.disc_name,
                    disc_url=proto_drive.disc_url,
                    motor_on=proto_drive.motor_on,
                    current_track=proto_drive.current_track,
                    write_protected=proto_drive.write_protected,
                    disc=disc_metadata,
                    library_id=proto_drive.library_id,
                    library_title=proto_drive.library_title,
                    write_failure=proto_drive.write_failure,
                )
            )

        return DiscControllerStatus(
            has_disc_controller=response.has_disc_controller,
            controller_type=response.controller_type,
            is_socketed=response.is_socketed,
            installed_controller_id=response.installed_controller_id,
            drives=tuple(drives),
        )

    @property
    def has_controller(self) -> bool:
        """True if machine has a disc controller."""
        return self.status.has_disc_controller

    @property
    def controller_type(self) -> str:
        """Controller type name (e.g., "WD1770")."""
        return self.status.controller_type

    @property
    def is_socketed(self) -> bool:
        """True if the machine has a disc controller socket.

        The controller in the socket is chosen when the machine is created
        (--fdc, or a preset's storage.fdc_socket) and is fixed while it runs.
        """
        return self.status.is_socketed

    def list_blank_discs(self) -> list[BlankDisc]:
        """The blank disc templates the server ships, in file name order."""
        response = self._stub.ListBlankDiscs(disc_pb2.ListBlankDiscsRequest())
        return [
            BlankDisc(
                label=disc.label,
                filename=disc.filename,
                kind=disc.kind,
                size_bytes=disc.size_bytes,
            )
            for disc in response.discs
        ]

    def create_disc(self, label: str, destination: str | Path, *,
                    overwrite: bool = False) -> Path:
        """Create a blank disc: copy the template with this label to a path on
        the server's host. Insert it with :meth:`Drive.insert`.

        The new disc has the template's extension, which is how the server
        knows its format: a `destination` without one gets it, and one with
        another extension is refused.

        Args:
            label: A template label from :meth:`list_blank_discs`.
            destination: Where the new disc goes, on the server's host.
            overwrite: Replace an existing file at `destination`.

        Returns:
            The absolute path of the new disc.

        Raises:
            DiscError: If the label is unknown (kind UNKNOWN_LABEL), the
                destination exists and `overwrite` is not set
                (DESTINATION_EXISTS), `destination` ends in another
                extension than the template's (WRONG_EXTENSION), or the copy
                cannot be written (WRITE_FAILED).
        """
        request = disc_pb2.CreateDiscRequest(
            label=label,
            destination_path=str(destination),
            overwrite=overwrite,
        )
        response = self._stub.CreateDisc(request)
        if not response.success:
            raise DiscError(
                f"Failed to create disc: {response.error}",
                kind=_CREATE_DISC_ERROR_KIND_FROM_PROTO.get(response.kind,
                                                            DiscErrorKind.UNSPECIFIED))
        return Path(response.created_path)

    def list_blank_hard_discs(self) -> list[BlankHardDisc]:
        """The blank hard disc templates the server ships, in label order."""
        response = self._stub.ListBlankHardDiscs(disc_pb2.ListBlankHardDiscsRequest())
        return [BlankHardDisc(label=disc.label, size_bytes=disc.size_bytes) for disc in response.discs]

    def create_hard_disc(self, label: str, destination: str | Path, *, overwrite: bool = False) -> Path:
        """Create a blank hard disc on the server's host: the template with this
        label inflated to a .dat at `destination`, with its geometry in a .dsc
        beside it. Attach it with ``--scsi-hdd`` when launching.

        A `destination` without an extension gets .dat, and one with another
        extension is refused.

        Args:
            label: A template label from :meth:`list_blank_hard_discs`.
            destination: Where the new .dat goes, on the server's host.
            overwrite: Replace an existing .dat or .dsc there.

        Returns:
            The absolute path of the new .dat.

        Raises:
            DiscError: As :meth:`create_disc`: UNKNOWN_LABEL,
                DESTINATION_EXISTS (the .dat or the .dsc), WRONG_EXTENSION
                or WRITE_FAILED.
        """
        request = disc_pb2.CreateHardDiscRequest(
            label=label,
            destination_path=str(destination),
            overwrite=overwrite,
        )
        response = self._stub.CreateHardDisc(request)
        if not response.success:
            raise DiscError(
                f"Failed to create hard disc: {response.error}",
                kind=_CREATE_DISC_ERROR_KIND_FROM_PROTO.get(response.kind, DiscErrorKind.UNSPECIFIED),
            )
        return Path(response.created_path)

    @property
    def spin_up_delay_enabled(self) -> bool:
        """Check if motor spin-up delay is enabled."""
        request = disc_pb2.GetSpinUpDelayRequest()
        response = self._stub.GetSpinUpDelay(request)
        return response.enabled

    def set_spin_up_delay(self, enabled: bool) -> None:
        """Enable/disable motor spin-up delay (for automation).

        Args:
            enabled: True to enable spin-up delay, False to disable.

        Raises:
            DiscError: If the operation fails.
        """
        request = disc_pb2.SetSpinUpDelayRequest(enabled=enabled)
        response = self._stub.SetSpinUpDelay(request)
        if not response.success:
            raise DiscError(f"Failed to set spin-up delay: {response.error}")

    def events(self) -> Iterator[DiscEvent]:
        """Stream disc events (insert, eject, motor changes).

        Yields:
            DiscEvent for each event.
        """
        request = disc_pb2.SubscribeDiscEventsRequest()
        for proto_event in self._stub.SubscribeDiscEvents(request):
            disc_metadata = None
            if proto_event.HasField("disc"):
                disc_metadata = _proto_metadata_to_disc_metadata(proto_event.disc)

            yield DiscEvent(
                type=_proto_event_type_to_event_type(proto_event.type),
                drive=proto_event.drive,
                timestamp_cycles=proto_event.timestamp_cycles,
                disc=disc_metadata,
                disc_url=proto_event.disc_url,
                write_failure=proto_event.write_failure,
            )

    def start_background_events(self, callback: Callable[[DiscEvent], None]) -> EventStreamHandle:
        """Start streaming events in background thread.

        Args:
            callback: Callback invoked for each event.

        Returns:
            A handle that can be used to stop the stream.
        """
        stop_event = threading.Event()

        def stream_thread() -> None:
            try:
                for event in self.events():
                    if stop_event.is_set():
                        break
                    callback(event)
            except Exception:
                pass  # Stream ended or cancelled

        thread = threading.Thread(target=stream_thread, daemon=True)
        thread.start()
        return EventStreamHandle(thread, stop_event)
