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

"""Where the per-user files are (#374): the client's directories, and the move
of the console's from ``~/.beebium``."""

from __future__ import annotations

import json
import logging
import socket
import sys
from pathlib import Path

import pytest

from beebium.client.user_directories import client_dirpath, console_dirpath, user_dirpath
from beebium.console.record import ConsoleRecord
from beebium.console.record import console_dirpath as record_console_dirpath


@pytest.fixture
def home(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    """The user's home directory for the test, with no override set."""
    home = tmp_path / "home"
    home.mkdir()
    monkeypatch.setenv("HOME", str(home))
    monkeypatch.setenv("USERPROFILE", str(home))
    monkeypatch.setenv("APPDATA", str(home / "AppData" / "Roaming"))
    for name in ("BEEBIUM_USER_DIRPATH", "BEEBIUM_CONSOLE_DIRPATH", "XDG_CONFIG_HOME"):
        monkeypatch.delenv(name, raising=False)
    return home


def _platform_dirpath(home: Path) -> Path:
    if sys.platform == "darwin":
        return home / "Library" / "Application Support" / "Beebium"
    if sys.platform == "win32":
        return home / "AppData" / "Roaming" / "Beebium"
    return home / ".config" / "beebium"


def _old_console(home: Path, target: str = "localhost:1") -> Path:
    """The console's directory as earlier releases left it, with one machine."""
    old = home / ".beebium" / "console"
    old.mkdir(parents=True)
    (old / "work.transcript").write_text("typed\n")
    record = {
        "name": "work",
        "target": target,
        "instance_uuid": "",
        "machine_dirpath": "",
        "transcript_filepath": str(old / "work.transcript"),
    }
    (old / "work.json").write_text(json.dumps(record))
    return old


def test_the_platform_gives_the_per_user_directory(home: Path) -> None:
    root = _platform_dirpath(home)
    assert user_dirpath() == root
    assert client_dirpath() == root / "clients" / "python"
    assert record_console_dirpath() == console_dirpath() == root / "clients" / "python" / "console"


def test_the_override_replaces_the_per_user_directory(
    home: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setenv("BEEBIUM_USER_DIRPATH", str(tmp_path / "named"))
    assert user_dirpath() == tmp_path / "named"
    monkeypatch.setenv("BEEBIUM_USER_DIRPATH", "")
    assert user_dirpath() == _platform_dirpath(home)


@pytest.mark.skipif(sys.platform in ("darwin", "win32"), reason="XDG directories are Linux's")
def test_xdg_config_home_is_used_unless_empty(home: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "xdg"))
    assert user_dirpath() == tmp_path / "xdg" / "beebium"
    monkeypatch.setenv("XDG_CONFIG_HOME", "")
    assert user_dirpath() == home / ".config" / "beebium"


def test_the_old_console_directory_is_moved(home: Path, caplog: pytest.LogCaptureFixture) -> None:
    _old_console(home)
    record = ConsoleRecord.load("work")
    new = client_dirpath() / "console"
    assert record is not None
    assert Path(record.transcript_filepath) == new / "work.transcript"
    assert (new / "work.transcript").read_text() == "typed\n"
    # ~/.beebium held nothing else.
    assert not (home / ".beebium").exists()
    assert ConsoleRecord.load("work") == record
    assert not caplog.records


def test_what_else_is_in_the_old_directory_stays(home: Path) -> None:
    _old_console(home)
    (home / ".beebium" / "roms").mkdir()
    assert (console_dirpath() / "work.json").is_file()
    assert [entry.name for entry in (home / ".beebium").iterdir()] == ["roms"]


def test_a_console_directory_is_never_overwritten(home: Path, caplog: pytest.LogCaptureFixture) -> None:
    old = _old_console(home)
    new = client_dirpath() / "console"
    new.mkdir(parents=True)
    with caplog.at_level(logging.WARNING):
        assert console_dirpath() == new
    assert (old / "work.json").is_file()
    assert not list(new.iterdir())
    assert [record.getMessage() for record in caplog.records] == [f"Left {old} where it is: {new} already exists"]


@pytest.mark.parametrize("variable", ["BEEBIUM_USER_DIRPATH", "BEEBIUM_CONSOLE_DIRPATH"])
def test_an_override_moves_nothing(home: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch, variable: str) -> None:
    old = _old_console(home)
    monkeypatch.setenv(variable, str(tmp_path / "named"))
    assert record_console_dirpath().is_relative_to(tmp_path / "named")
    assert (old / "work.json").is_file()
    assert not (tmp_path / "named").exists()


def test_a_running_machines_console_directory_stays_until_it_stops(home: Path) -> None:
    # Its floppy may be in a drive, and the server writes to it by its path.
    with socket.create_server(("127.0.0.1", 0)) as machine:
        old = _old_console(home, f"127.0.0.1:{machine.getsockname()[1]}")
        assert console_dirpath() == old
        assert (old / "work.json").is_file()
        assert not client_dirpath().exists()
    assert console_dirpath() == client_dirpath() / "console"
    assert (console_dirpath() / "work.json").is_file()


def test_a_transcript_kept_elsewhere_keeps_its_path(home: Path, tmp_path: Path) -> None:
    record_filepath = _old_console(home) / "work.json"
    record = json.loads(record_filepath.read_text())
    record["transcript_filepath"] = str(tmp_path / "elsewhere.transcript")
    record_filepath.write_text(json.dumps(record))
    assert json.loads((console_dirpath() / "work.json").read_text()) == record
