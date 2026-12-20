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

"""Files on and off the DFS floppy the console puts in drive 0.

Panos writes the type of a file after its name, and keeps it on a DFS disc as
the directory: ``hello-c`` is ``c.hello``. Its ``File$dfs:`` variables say which.
"""

from __future__ import annotations

import os
import shutil
from collections.abc import Iterator
from contextlib import contextmanager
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


class FloppyError(Exception):
    """A file could not be put on the floppy or read from it."""


def _dfs():
    try:
        from oaknut import dfs
    except ImportError as e:
        raise FloppyError("putting and getting files needs oaknut-dfs: pip install 'beebium[console]'") from e
    return dfs


def guest_name(name: str) -> str:
    """The DFS name of a file named as DFS (``c.hello``) or Panos (``hello-c``) does."""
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
    return f"{directory}.{host_filepath.stem}" if directory else guest_name(host_filepath.stem)


@contextmanager
def _reporting(action: str) -> Iterator[None]:
    """Raise oaknut's errors as a FloppyError that says what could not be done."""
    from oaknut.exception import OaknutException

    try:
        yield
    except (OaknutException, ValueError) as e:
        raise FloppyError(f"cannot {action}: {e}") from e


@contextmanager
def _changing(floppy_filepath: Path) -> Iterator:
    """The disc, to change. The file is replaced only if the block succeeds."""
    dfs = _dfs()
    changed_filepath = floppy_filepath.with_suffix(".new")
    shutil.copyfile(floppy_filepath, changed_filepath)
    try:
        with dfs.DFS.from_file(changed_filepath, dfs.ACORN_DFS_80T_SINGLE_SIDED) as disc:
            yield disc
        os.replace(changed_filepath, floppy_filepath)
    finally:
        changed_filepath.unlink(missing_ok=True)


def _existing(disc, name: str):
    file = disc.path(name)
    if not file.exists():
        present = " ".join(sorted(str(f) for d in disc.root.iterdir() for f in d.iterdir()))
        raise FloppyError(f"there is no {name} on the floppy; it holds: {present or 'nothing'}")
    return file


def put(floppy_filepath: Path, files: dict[str, bytes]) -> None:
    """Write files, by DFS name, replacing any of the same name. Makes the disc if there is none.

    Writes all of them or, when it raises, none.
    """
    dfs = _dfs()
    from oaknut.dfs.exceptions import CatalogFullError, DiscFullError

    if not floppy_filepath.exists():
        floppy_filepath.parent.mkdir(parents=True, exist_ok=True)
        with dfs.DFS.create_file(floppy_filepath, dfs.ACORN_DFS_80T_SINGLE_SIDED, title="CONSOLE"):
            pass
    with _changing(floppy_filepath) as disc:
        for name, data in files.items():
            with _reporting(f"write {name}"):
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
                        else f"{name} is {len(data):,} bytes and {disc.free_sectors * 256:,} are free"
                    )
                    raise FloppyError(
                        f"the floppy is full: {reason}. Nothing was written. "
                        "Get the files you want to keep, and make room with rm"
                    ) from e


def get(floppy_filepath: Path, names: list[str]) -> dict[str, bytes]:
    """Read files by DFS name."""
    dfs = _dfs()
    contents = {}
    with dfs.DFS.from_file(floppy_filepath, dfs.ACORN_DFS_80T_SINGLE_SIDED, read_only=True) as disc:
        for name in names:
            with _reporting(f"read {name}"):
                contents[name] = bytes(_existing(disc, name).read_bytes())
    return contents


def remove(floppy_filepath: Path, names: list[str]) -> None:
    """Delete files by DFS name: all of them or, when it raises, none."""
    with _changing(floppy_filepath) as disc:
        for name in names:
            with _reporting(f"delete {name}"):
                _existing(disc, name).unlink()
