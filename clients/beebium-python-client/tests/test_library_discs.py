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

"""The disc library (#321) against a real server: the listing judged against
the running machine, and borrowing a disc by its id."""

from __future__ import annotations

import hashlib
from collections.abc import Iterator
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.disc import DiscError, DiscErrorKind
from beebium.client.exceptions import ServerNotFoundError

AMPLINEX = "amplinex-001-002"
MUSIC_SYSTEM = "hybrid-music-5000-system-4"


def _launch(user_dirpath: Path, beebium_server_filepath: Path | None, variant: str,
            extra_args: list[str] | None = None) -> Beebium:
    return Beebium.launch(
        variant=variant,
        server=beebium_server_filepath,
        extra_args=extra_args or [],
        extra_env={"BEEBIUM_USER_DIRPATH": str(user_dirpath)},
        startup_timeout=20.0,
    )


@pytest.fixture
def user_dirpath(tmp_path: Path) -> Path:
    path = tmp_path / "user"
    path.mkdir()
    return path


@pytest.fixture
def bbc_b_plus(user_dirpath: Path, beebium_server_filepath: Path | None) -> Iterator[Beebium]:
    """A Model B+, its 1770 and DFS built in."""
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus") as bbc:
            yield bbc
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def _item(bbc: Beebium, library_id: str):
    for item in bbc.library.floppy_discs():
        if item.id == library_id:
            return item
    pytest.skip(f"the server's library has no {library_id}")


def test_the_library_judges_each_disc_against_the_machine(bbc_b_plus: Beebium) -> None:
    amplinex = _item(bbc_b_plus, AMPLINEX)
    assert amplinex.usable
    assert amplinex.reason == ""
    assert amplinex.writable
    assert amplinex.title == "Amplinex 001 and 002"
    music = _item(bbc_b_plus, MUSIC_SYSTEM)
    assert not music.usable
    assert music.reason == "Needs the Hybrid Music 5000 fitted."


def test_a_borrowed_disc_is_this_users_working_copy(bbc_b_plus: Beebium,
                                                    user_dirpath: Path) -> None:
    item = _item(bbc_b_plus, AMPLINEX)
    metadata = bbc_b_plus.disc.drive(0).insert_from_library(AMPLINEX)
    assert metadata.name == item.title

    status = bbc_b_plus.disc.status.drives[0]
    assert status.library_id == AMPLINEX
    assert status.library_title == item.title
    assert status.disc_name == item.title
    assert status.disc_url == AMPLINEX

    copy_filepath = user_dirpath / "library" / "discs" / item.filename
    assert copy_filepath.is_file()
    assert hashlib.sha1(copy_filepath.read_bytes()).hexdigest() == item.sha1


def test_the_same_library_disc_cannot_be_in_both_drives(bbc_b_plus: Beebium) -> None:
    _item(bbc_b_plus, AMPLINEX)
    bbc_b_plus.disc.drive(0).insert_from_library(AMPLINEX)
    with pytest.raises(DiscError) as excinfo:
        bbc_b_plus.disc.drive(1).insert_from_library(AMPLINEX)
    assert excinfo.value.kind is DiscErrorKind.LIBRARY_DISC_IN_OTHER_DRIVE
    assert "Amplinex 001 and 002 is already in drive 0." in str(excinfo.value)


def test_an_unknown_library_id_is_refused(bbc_b_plus: Beebium) -> None:
    with pytest.raises(DiscError) as excinfo:
        bbc_b_plus.disc.drive(0).insert_from_library("no-such-disc")
    assert excinfo.value.kind is DiscErrorKind.UNKNOWN_LIBRARY_DISC
    assert "There is no library disc called 'no-such-disc'." in str(excinfo.value)


def test_a_launch_disc_named_by_library_id_is_borrowed(
        user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--floppy", f"0:{AMPLINEX}"]) as bbc:
            _item(bbc, AMPLINEX)
            status = bbc.disc.status.drives[0]
            assert status.library_id == AMPLINEX
            assert status.disc_url == AMPLINEX
            assert (user_dirpath / "library" / "discs" / f"{AMPLINEX}.dsd").is_file()
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_machine_with_no_disc_controller_can_use_no_library_disc(
        user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b") as bbc:
            items = bbc.library.floppy_discs()
            if not items:
                pytest.skip("the server's library is empty")
            for item in items:
                assert not item.usable
                assert item.reason == "This machine has no disc controller."
    except ServerNotFoundError as e:
        pytest.skip(str(e))
