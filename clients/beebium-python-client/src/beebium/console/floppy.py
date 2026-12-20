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
the directory: ``hello-c`` is ``c.hello`` (Guide to Operations).
"""

from __future__ import annotations

from pathlib import Path

PANOS_DIRECTORIES = {"c": "c", "aof": "o", "rif": "r", "lis": "y", "tmp": "z"}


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
    """The DFS name a host file is given: ``hello.c`` is ``c.hello``, for Panos's C compiler."""
    if host_filepath.suffix.lower() == ".c":
        return f"c.{host_filepath.stem}"
    return guest_name(host_filepath.stem)


def put(floppy_filepath: Path, files: dict[str, bytes]) -> None:
    """Write files, by DFS name, replacing any of the same name. Makes the disc if there is none."""
    dfs = _dfs()
    disc_format = dfs.ACORN_DFS_80T_SINGLE_SIDED
    if not floppy_filepath.exists():
        floppy_filepath.parent.mkdir(parents=True, exist_ok=True)
        with dfs.DFS.create_file(floppy_filepath, disc_format, title="CONSOLE"):
            pass
    with dfs.DFS.from_file(floppy_filepath, disc_format) as disc:
        for name, data in files.items():
            try:
                file = disc.path(name)
                if file.exists():
                    file.unlink()
                file.write_bytes(data)
            except ValueError as e:  # what oaknut's errors derive from
                raise FloppyError(f"cannot write {name}: {e}") from e


def get(floppy_filepath: Path, names: list[str]) -> dict[str, bytes]:
    """Read files by DFS name."""
    dfs = _dfs()
    contents = {}
    with dfs.DFS.from_file(floppy_filepath, dfs.ACORN_DFS_80T_SINGLE_SIDED, read_only=True) as disc:
        for name in names:
            file = disc.path(name)
            if not file.exists():
                present = " ".join(sorted(str(f) for d in disc.root.iterdir() for f in d.iterdir()))
                raise FloppyError(f"there is no {name} on the floppy; it holds: {present or 'nothing'}")
            contents[name] = bytes(file.read_bytes())
    return contents
