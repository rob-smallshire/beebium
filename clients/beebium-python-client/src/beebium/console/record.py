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

"""What the console keeps about a machine between one command and the next."""

from __future__ import annotations

import json
import os
from dataclasses import asdict, dataclass
from datetime import UTC, datetime
from pathlib import Path

from beebium.client import user_directories

_DIRPATH_VARIABLE = "BEEBIUM_CONSOLE_DIRPATH"


def console_dirpath() -> Path:
    """Where the console keeps its records: ``clients/python/console`` in the
    per-user Beebium directory, or BEEBIUM_CONSOLE_DIRPATH."""
    override = os.environ.get(_DIRPATH_VARIABLE)
    return Path(override) if override else user_directories.console_dirpath()


@dataclass(frozen=True)
class ConsoleRecord:
    """Where a named machine is, and where its transcript and floppy are."""

    name: str
    target: str
    # Authorises a shutdown of a machine this console launched; empty for one
    # it attached to.
    instance_uuid: str
    machine_dirpath: str
    transcript_filepath: str

    @staticmethod
    def filepath(name: str) -> Path:
        return console_dirpath() / f"{name}.json"

    @property
    def floppy_filepath(self) -> Path:
        return console_dirpath() / f"{self.name}.ssd"

    def save(self) -> None:
        filepath = self.filepath(self.name)
        filepath.parent.mkdir(parents=True, exist_ok=True)
        filepath.write_text(json.dumps(asdict(self), indent=2) + "\n", encoding="utf-8")

    @classmethod
    def load(cls, name: str) -> ConsoleRecord | None:
        try:
            return cls(**json.loads(cls.filepath(name).read_text(encoding="utf-8")))
        except FileNotFoundError:
            return None

    def remove(self) -> None:
        """Forget the machine. Its transcript and floppy stay."""
        self.filepath(self.name).unlink(missing_ok=True)


class Transcript:
    """Every line typed and every byte received, in order."""

    def __init__(self, filepath: Path) -> None:
        self.filepath = filepath

    def note(self, text: str) -> None:
        stamp = datetime.now(UTC).isoformat(timespec="seconds")
        self._append(f"\n[[ {stamp} {text} ]]\n".encode())

    def received(self, data: bytes) -> None:
        if data:
            self._append(data)

    def _append(self, data: bytes) -> None:
        self.filepath.parent.mkdir(parents=True, exist_ok=True)
        with self.filepath.open("ab") as file:
            file.write(data)
