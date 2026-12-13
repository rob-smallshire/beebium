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

"""The library (#321): the curated images the server ships, each judged
against the running machine."""

from __future__ import annotations

from dataclasses import dataclass
from enum import Enum

from beebium.client._proto import library_pb2, library_pb2_grpc
from beebium.client._repr import facade_repr


class LibraryItemKind(Enum):
    """The kinds of library item."""

    ROM = "rom"
    FLOPPY_DISC = "floppy-disc"
    TAPE = "tape"


_KIND_TO_PROTO = {
    LibraryItemKind.ROM: library_pb2.LIBRARY_ITEM_KIND_ROM,
    LibraryItemKind.FLOPPY_DISC: library_pb2.LIBRARY_ITEM_KIND_FLOPPY_DISC,
    LibraryItemKind.TAPE: library_pb2.LIBRARY_ITEM_KIND_TAPE,
}
_KIND_FROM_PROTO = {value: kind for kind, value in _KIND_TO_PROTO.items()}


class LibraryItemOrigin(Enum):
    """Where a library item comes from: the machine's own library, copied
    from its preset, or the built-in library the server ships."""

    PRESET = "preset"
    BUILTIN = "builtin"


_ORIGIN_FROM_PROTO = {
    library_pb2.LIBRARY_ITEM_ORIGIN_PRESET: LibraryItemOrigin.PRESET,
    library_pb2.LIBRARY_ITEM_ORIGIN_BUILTIN: LibraryItemOrigin.BUILTIN,
}


@dataclass(frozen=True)
class LibraryItem:
    """One library item: its manifest's fields and the server's verdict."""

    id: str  # what Drive.insert_from_library takes
    kind: LibraryItemKind
    filename: str
    sha1: str
    title: str
    publisher: str
    version: str
    date: str
    description: str
    keywords: tuple[str, ...]
    source: str
    licence: str
    models: tuple[str, ...]  # empty: any model
    usable: bool
    reason: str  # a sentence; empty when usable
    writable: bool
    socket: str  # a ROM's: "mos", "sideways", "phrom" or "cartridge"; empty otherwise
    # A ROM set's parts, fitted into adjacent banks, part 1 highest: how
    # many (0 for an item that is not a set) and their file names.
    parts: int
    part_filenames: tuple[str, ...]
    origin: LibraryItemOrigin
    # Unusable only for want of hardware or configuration the machine could
    # still gain (an extension, a coprocessor, a disc controller, a ROM, a
    # MOS, Econet); False when the model, what is already fitted or a lack
    # of free sockets rules it out, and False when usable.
    could_fit: bool


class Library:
    """The library, as the running machine sees it."""

    def __init__(self, stub: library_pb2_grpc.LibraryServiceStub) -> None:
        self._stub = stub

    def __repr__(self) -> str:
        return facade_repr(self, "the library")

    def items(self, kind: LibraryItemKind | None = None) -> tuple[LibraryItem, ...]:
        """The library's items of `kind`, or of every kind: the machine's own
        first, then the built-in ones, each sorted by title."""
        request = library_pb2.ListLibraryRequest(
            kind=_KIND_TO_PROTO[kind] if kind else library_pb2.LIBRARY_ITEM_KIND_UNSPECIFIED)
        response = self._stub.ListLibrary(request)
        return tuple(
            LibraryItem(
                id=item.id,
                kind=_KIND_FROM_PROTO.get(item.kind, LibraryItemKind.FLOPPY_DISC),
                filename=item.filename,
                sha1=item.sha1,
                title=item.title,
                publisher=item.publisher,
                version=item.version,
                date=item.date,
                description=item.description,
                keywords=tuple(item.keywords),
                source=item.source,
                licence=item.licence,
                models=tuple(item.models),
                usable=item.usable,
                reason=item.reason,
                writable=item.writable,
                socket=item.socket,
                parts=item.parts,
                part_filenames=tuple(item.part_filenames),
                origin=_ORIGIN_FROM_PROTO.get(item.origin, LibraryItemOrigin.BUILTIN),
                could_fit=item.could_fit,
            )
            for item in response.items
        )

    def floppy_discs(self) -> tuple[LibraryItem, ...]:
        """The library's floppy discs, usable or not."""
        return self.items(LibraryItemKind.FLOPPY_DISC)

    def tapes(self) -> tuple[LibraryItem, ...]:
        """The library's tapes; none on a machine with no cassette interface."""
        return self.items(LibraryItemKind.TAPE)
