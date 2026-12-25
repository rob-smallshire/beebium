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
"""A disc whose image file cannot be written (#375), against a real server.

The guest saves a file while the image is renamed away: nothing may be lost,
and the client must be told. With the file back, the save reaches it.
"""

from __future__ import annotations

import time
from collections.abc import Callable, Iterator
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.disc import DiscErrorKind, DiscEvent, DiscEventType, DriveState
from beebium.client.exceptions import DiscError, ServerNotFoundError

pytestmark = pytest.mark.smoke

SAVE_ADDRESS = 0x3000
SAVE_DATA = bytes((i * 7 + 3) & 0xFF for i in range(256))

# A backstop, not a measurement.
PATIENCE_SECONDS = 30.0


@pytest.fixture
def bbc_disc(
    mos_filepath: Path,
    basic_filepath: Path | None,
    beebium_server_filepath: Path | None,
    dfs_1770_rom_filepath: Path,
) -> Iterator[Beebium]:
    """A Model B with a 1770 disc controller, DFS 2.26 and empty drives."""
    try:
        with Beebium.launch(
            mos_filepath=mos_filepath,
            basic_filepath=basic_filepath,
            server=beebium_server_filepath,
            extra_args=[
                "--fdc",
                "acorn-1770",
                "--sideways",
                f"slot=14:type=rom:image={dfs_1770_rom_filepath}",
            ],
            startup_timeout=20.0,
        ) as bbc:
            yield bbc
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def _wait_for(condition: Callable[[], object], what: str) -> None:
    deadline = time.monotonic() + PATIENCE_SECONDS
    while not condition():
        assert time.monotonic() < deadline, f"no {what}"
        time.sleep(0.05)


def _save_with_the_image_away(bbc: Beebium, image_filepath: Path) -> tuple[Path, bytes]:
    """Insert a blank disc, rename its file away, and have the guest save to it.

    Returns where the file now is, and what it held.
    """
    bbc.disc.create_disc("Acorn DFS 80T SS 200K", image_filepath)
    original = image_filepath.read_bytes()
    bbc.disc.drive(0).insert(image_filepath)
    bbc.wait_until_ready()
    away_filepath = image_filepath.with_suffix(".away")
    image_filepath.rename(away_filepath)

    bbc.memory.address.bus.write(SAVE_ADDRESS, SAVE_DATA)
    bbc.keyboard.type(f'*SAVE KEPT {SAVE_ADDRESS:X} +100\rPRINT "SAV";"ED"\r')
    bbc.expect("SAVED", timeout=PATIENCE_SECONDS)
    _wait_for(lambda: bbc.disc.drive(0).status.write_failure, "write failure")
    return away_filepath, original


def test_changes_are_held_and_written_once_the_image_is_back(bbc_disc: Beebium, tmp_path: Path) -> None:
    drive = bbc_disc.disc.drive(0)
    events: list[DiscEvent] = []
    stream = bbc_disc.disc.start_background_events(events.append)
    image_filepath = tmp_path / "work.ssd"
    away_filepath, original = _save_with_the_image_away(bbc_disc, image_filepath)

    failure = drive.status.write_failure
    assert failure.startswith("The disc image work.ssd could not be written: ")
    assert failure.endswith(". Changes since then are held in memory.")
    assert away_filepath.read_bytes() == original
    assert not image_filepath.exists()

    with pytest.raises(DiscError) as excinfo:
        drive.eject()
    assert excinfo.value.kind is DiscErrorKind.WRITE_FAILED
    assert failure in str(excinfo.value)
    assert drive.state is DriveState.LOADED

    # The guest does nothing more: the server tries again by itself.
    away_filepath.rename(image_filepath)
    _wait_for(lambda: not drive.status.write_failure, "write-back")
    assert SAVE_DATA in image_filepath.read_bytes()

    drive.eject()
    assert drive.wait_for_eject()

    def changes() -> list[str]:
        return [e.write_failure for e in events if e.type is DiscEventType.WRITE_FAILURE_CHANGED]

    _wait_for(lambda: len(changes()) >= 2, "second write failure event")
    assert changes() == [failure, ""]
    stream.stop()


def test_a_forced_eject_says_what_was_not_saved(bbc_disc: Beebium, tmp_path: Path) -> None:
    away_filepath, original = _save_with_the_image_away(bbc_disc, tmp_path / "work.ssd")
    result = bbc_disc.disc.drive(0).eject(immediate=True)
    assert result.write_failure.endswith(
        ". The changes to work.ssd since the last successful write were not saved."
    )
    assert bbc_disc.disc.drive(0).is_empty
    assert away_filepath.read_bytes() == original
