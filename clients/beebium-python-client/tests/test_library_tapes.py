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

"""The tape library (#321) against a real server. Each test gives the server
a library of its own through BEEBIUM_SERVERS_DIRPATH, a plain UEF made from a
blank template, so what tapes/library ships does not decide the results."""

from __future__ import annotations

import hashlib
import json
import os
import subprocess
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.cassette import CassetteErrorKind
from beebium.client.exceptions import CassetteError, ServerNotFoundError
from beebium.client.installation import ServerInstallation

TAPE_ID = "test-library-tape"
TITLE = "Test Library Tape"
REPO_ROOT = Path(__file__).resolve().parents[3]


@pytest.fixture
def servers_dirpath(tmp_path: Path) -> Path:
    """A servers directory holding only a tape library of one plain UEF."""
    library = tmp_path / "servers" / "tapes" / "library"
    library.mkdir(parents=True)
    payload = (REPO_ROOT / "tapes" / "blank" / "C15.uef").read_bytes()
    (library / f"{TAPE_ID}.uef").write_bytes(payload)
    (library / f"{TAPE_ID}.json").write_text(json.dumps({
        "schema": 1, "kind": "tape", "filename": f"{TAPE_ID}.uef",
        "sha1": hashlib.sha1(payload).hexdigest(), "title": TITLE, "publisher": "Acorn",
        "description": "A tape for testing.", "source": "The test.", "licence": "The test's.",
        "requires": {},
    }))
    return tmp_path / "servers"


@pytest.fixture
def env(servers_dirpath: Path, tmp_path: Path) -> dict[str, str]:
    user = tmp_path / "user"
    user.mkdir()
    return {"BEEBIUM_SERVERS_DIRPATH": str(servers_dirpath), "BEEBIUM_USER_DIRPATH": str(user)}


def _launch(env: dict[str, str], beebium_server_filepath: Path | None,
            extra_args: list[str] | None = None) -> Beebium:
    return Beebium.launch(variant="model-b", server=beebium_server_filepath,
                          extra_args=extra_args or [], extra_env=env, startup_timeout=20.0)


def test_a_library_tape_is_listed_and_borrowed_as_a_working_copy(
        env: dict[str, str], beebium_server_filepath: Path | None, tmp_path: Path) -> None:
    try:
        with _launch(env, beebium_server_filepath) as bbc:
            tapes = bbc.library.tapes()
            assert [t.id for t in tapes] == [TAPE_ID]
            assert tapes[0].writable and tapes[0].usable
            metadata = bbc.cassette.insert_from_library(TAPE_ID)
            assert metadata.name == TITLE
            assert metadata.recordable
            status = bbc.cassette.status()
            assert status.library_id == TAPE_ID
            assert status.library_title == TITLE
            working = Path(env["BEEBIUM_USER_DIRPATH"]) / "library" / "tapes" / f"{TAPE_ID}.uef"
            assert working.is_file()
            copy = bbc.cassette.save_copy(tmp_path / "mine")
            assert copy == tmp_path / "mine.uef"
            assert copy.read_bytes() == working.read_bytes()
            assert bbc.cassette.restore_original().name == TITLE
            with pytest.raises(CassetteError) as excinfo:
                bbc.cassette.save_copy(tmp_path / "mine.csw")
            assert excinfo.value.kind is CassetteErrorKind.WRONG_EXTENSION
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_an_unknown_library_tape_is_refused(
        env: dict[str, str], beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(env, beebium_server_filepath) as bbc:
            with pytest.raises(CassetteError) as excinfo:
                bbc.cassette.insert_from_library("no-such-tape")
            assert excinfo.value.kind is CassetteErrorKind.UNKNOWN_LIBRARY_TAPE
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_launch_tape_named_by_library_id_is_borrowed(
        env: dict[str, str], beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(env, beebium_server_filepath, ["--tape", TAPE_ID]) as bbc:
            status = bbc.cassette.status()
            assert status.library_id == TAPE_ID
            assert status.tape is not None and status.tape.url == TAPE_ID
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_preset_naming_a_library_tape_is_refused(
        env: dict[str, str], beebium_server_filepath: Path | None, tmp_path: Path) -> None:
    try:
        installation = (ServerInstallation.default() if beebium_server_filepath is None
                        else ServerInstallation.coerce(beebium_server_filepath))
        command = installation.command("model-b")
    except ServerNotFoundError as e:
        pytest.skip(str(e))
    result = subprocess.run(
        [*command, "create-preset", "--name", "Borrowing", "--tape", TAPE_ID,
         "--output", str(tmp_path / "borrowing.beebium-preset")],
        capture_output=True, text=True, timeout=60, env={**os.environ, **env})
    assert result.returncode != 0
    assert f"A preset names its tape file; '{TAPE_ID}' is a library id." in result.stderr
