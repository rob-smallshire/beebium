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

"""Files on and off the DFS floppy in drive 0: the console's own, or any other.

Panos writes the type of a file after its name, and keeps it on a DFS disc as
the directory: ``hello-c`` is ``c.hello``. Its ``File$dfs:`` variables say which.

A name may start with the drive, as DFS (``:2.c.hello``) and Panos
(``::2.hello-c``) write it: drive 0 is the first side of the disc in the first
drive, and drive 2 its second side. Without one it is drive 0.
"""

from __future__ import annotations

import os
import re
import shutil
from collections.abc import Iterator
from contextlib import ExitStack, contextmanager
from pathlib import Path

# Panos 1.40's File$dfs: variables, as ``show var *`` lists them.
PANOS_DIRECTORIES = {
    "aof": "o",
    "asm": "a",
    "bbc": "6",
    "c": "c",
    "cmd": "e",
    "dat": "d",
    "f77": "f",
    "h": "h",
    "lib": "q",
    "lim": "i",
    "lis": "y",
    "lsp": "l",
    "map": "m",
    "pas": "p",
    "rif": "r",
    "src": "s",
    "tmp": "z",
    "txt": "t",
}


# The DFS drives on the disc in the first drive, and the side each is.
_SIDES = {"0": 0, "2": 1}
_DRIVE_PREFIX = re.compile(r"^::?(?P<drive>[0-9])\.(?P<rest>.+)$")


class FloppyError(Exception):
    """A file could not be put on the floppy or read from it."""


def _dfs():
    try:
        from oaknut import dfs
    except ImportError as e:
        raise FloppyError("putting and getting files needs oaknut-dfs: pip install 'beebium[console]'") from e
    return dfs


def guest_name(name: str) -> str:
    """The DFS name of a file named as DFS (``c.hello``) or Panos (``hello-c``) does.

    A drive, ``:2.`` or ``::2.``, is kept as DFS writes it, ``:2.c.hello``; drive 0
    is dropped, since it is where a name without one is.
    """
    side, rest = _side_of(name)
    return f":2.{_file_name(rest)}" if side else _file_name(rest)


def host_name(name: str) -> str:
    """The name a file is given on the host: as the guest's, without the drive."""
    return _side_of(name)[1]


def _side_of(name: str) -> tuple[int, str]:
    """The side of the disc in drive 0 that a name is on, and the name without its drive."""
    match = _DRIVE_PREFIX.match(name)
    if match is None:
        return 0, name
    drive = match["drive"]
    if drive not in _SIDES:
        raise FloppyError(f"{name} is on drive {drive}; the console uses the disc in drive 0, as :0 and :2")
    return _SIDES[drive], match["rest"]


def _file_name(name: str) -> str:
    if "." in name:
        return name
    stem, hyphen, suffix = name.rpartition("-")
    if hyphen and suffix.lower() in PANOS_DIRECTORIES:
        return f"{PANOS_DIRECTORIES[suffix.lower()]}.{stem}"
    return f"$.{name}"


def guest_name_for(host_filepath: Path) -> str:
    """The DFS name a host file is given: ``hello.c`` is ``c.hello``, where Panos looks for ``hello-c``.

    An extension that is not one of Panos's types is dropped.
    """
    directory = PANOS_DIRECTORIES.get(host_filepath.suffix.lower().removeprefix("."))
    return f"{directory}.{host_filepath.stem}" if directory else _file_name(host_filepath.stem)


def _by_side(names) -> dict[int, list[tuple[str, str]]]:
    """Names in DFS form, as (name, name on its side), grouped by side."""
    sides: dict[int, list[tuple[str, str]]] = {}
    for name in names:
        side, rest = _side_of(name)
        sides.setdefault(side, []).append((name, rest))
    return sides


@contextmanager
def _reporting(action: str) -> Iterator[None]:
    """Raise oaknut's errors as a FloppyError that says what could not be done."""
    from oaknut.exception import OaknutException

    try:
        yield
    except (OaknutException, ValueError) as e:
        raise FloppyError(f"cannot {action}: {e}") from e


@contextmanager
def _opened(floppy_filepath: Path, side: int, *, read_only: bool = False, filename: str | None = None) -> Iterator:
    """One side of the disc, its format told by the file's extension and size.

    ``filename`` is the image's name in messages, when the file is a copy of it.
    """
    dfs = _dfs()
    filename = filename or floppy_filepath.name
    with ExitStack() as stack:
        with _reporting(f"open {filename}"):
            try:
                disc = stack.enter_context(dfs.DFS.from_file(floppy_filepath, side=side, read_only=read_only))
            except IndexError as e:
                raise FloppyError(f"{filename} has one side, so no drive 2") from e
        yield disc


@contextmanager
def _changing(floppy_filepath: Path) -> Iterator[Path]:
    """A copy of the image to change. The file is replaced by it only if the block succeeds."""
    # Beside the image, with its extension, from which oaknut tells its format.
    changed_filepath = floppy_filepath.with_name(f".{floppy_filepath.stem}.changing{floppy_filepath.suffix}")
    shutil.copyfile(floppy_filepath, changed_filepath)
    try:
        yield changed_filepath
        os.replace(changed_filepath, floppy_filepath)
    finally:
        changed_filepath.unlink(missing_ok=True)


def _existing(disc, name: str, full_name: str):
    file = disc.path(name)
    if not file.exists():
        present = " ".join(sorted(str(f) for d in disc.root.iterdir() for f in d.iterdir()))
        where = "it" if full_name == name else "that side"
        raise FloppyError(f"there is no {full_name} on the floppy; {where} holds: {present or 'nothing'}")
    return file


def create(floppy_filepath: Path) -> None:
    """Make the console's own floppy: 80 tracks, one side."""
    dfs = _dfs()
    floppy_filepath.parent.mkdir(parents=True, exist_ok=True)
    with dfs.DFS.create_file(floppy_filepath, dfs.ACORN_DFS_80T_SINGLE_SIDED, title="CONSOLE"):
        pass


def put(floppy_filepath: Path, files: dict[str, bytes]) -> None:
    """Write files, by DFS name, replacing any of the same name. Makes the disc if there is none.

    Writes all of them or, when it raises, none.
    """
    _dfs()
    from oaknut.dfs.exceptions import CatalogFullError, DiscFullError

    if not floppy_filepath.exists():
        create(floppy_filepath)
    with _changing(floppy_filepath) as changed_filepath:
        for side, names in _by_side(files).items():
            with _opened(changed_filepath, side, filename=floppy_filepath.name) as disc:
                for full_name, name in names:
                    data = files[full_name]
                    with _reporting(f"write {full_name}"):
                        file = disc.path(name)
                        if file.exists():
                            file.unlink()
                        try:
                            try:
                                file.write_bytes(data)
                            except DiscFullError:
                                disc.compact()  # the free space may be in pieces
                                file.write_bytes(data)
                        except (DiscFullError, CatalogFullError) as e:
                            reason = (
                                "it has its 31 files"
                                if isinstance(e, CatalogFullError)
                                else f"{full_name} is {len(data):,} bytes and {disc.free_sectors * 256:,} are free"
                            )
                            where = f"side {side} of the floppy" if side else "the floppy"
                            raise FloppyError(
                                f"{where} is full: {reason}. Nothing was written. "
                                "Get the files you want to keep, and make room with rm"
                            ) from e


def get(floppy_filepath: Path, names: list[str]) -> dict[str, bytes]:
    """Read files by DFS name."""
    contents = {}
    for side, side_names in _by_side(names).items():
        with _opened(floppy_filepath, side, read_only=True) as disc:
            for full_name, name in side_names:
                with _reporting(f"read {full_name}"):
                    contents[full_name] = bytes(_existing(disc, name, full_name).read_bytes())
    return {name: contents[name] for name in names}


def remove(floppy_filepath: Path, names: list[str]) -> None:
    """Delete files by DFS name: all of them or, when it raises, none."""
    with _changing(floppy_filepath) as changed_filepath:
        for side, side_names in _by_side(names).items():
            with _opened(changed_filepath, side, filename=floppy_filepath.name) as disc:
                for full_name, name in side_names:
                    with _reporting(f"delete {full_name}"):
                        _existing(disc, name, full_name).unlink()
