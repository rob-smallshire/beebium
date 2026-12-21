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

"""ADFS's drives are logical units of one SCSI target (#366).

ADFS's *MOUNT 1 selects target 0 and names logical unit 1 in each command, so
its drive 1 is a disc at SCSI ID 0 with lun 1. A disc at SCSI ID 1 is not one
of its drives, and a drive with no disc is an error that leaves every image as
it was. The five lines are the issue's own, on the Master 128 with MOS 3.50.
"""

from __future__ import annotations

from pathlib import Path

import pytest
from oaknut.adfs import ADFS

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError

TIMEOUT = 30.0
LINES = ("*FADFS", "*MOUNT 1", "10 PRINT 12", 'SAVE "TESTLUN"', "*DISMOUNT 1")
# What ADFS says at *MOUNT 1 when target 0 has no logical unit 1: error 2 is
# the sense "unit not ready", at drive 1, sector 0.
NOT_READY = "Disc error 02 at :1/000000"


def _blank_disc(filepath: Path, title: str) -> Path:
    # The issue's geometry: 80 cylinders, 4 heads, 33 sectors per track.
    with ADFS.create_file(filepath, cylinders=80, heads=4, sectors_per_track=33, title=title):
        pass
    return filepath


def _root_names(filepath: Path) -> list[str]:
    with ADFS.from_file(filepath, read_only=True) as adfs:
        return [entry.name for entry in adfs.root.iterdir()]


def _type_the_lines(units: list[tuple[int, int, Path]], server: Path | None) -> list[str]:
    """Run the five lines with discs at (scsi-id, lun); the screen after each."""
    args = ["--speed", "10", "--acorn-scsi"]
    for scsi_id, lun, filepath in units:
        args += ["--scsi-hdd", f"{scsi_id}:{filepath}:lun={lun}"]
    try:
        bbc = Beebium.launch(
            variant="master-128", server=server, preset="master-128-mos-3-50", extra_args=args
        )
    except ServerNotFoundError as e:
        pytest.skip(str(e))
    screens = []
    with bbc:
        bbc.wait_until_ready()
        for i, line in enumerate(LINES):
            marker = f"MK{i}"
            bbc.keyboard.type(line + "\r")
            bbc.keyboard.wait_until_typing_complete()
            bbc.keyboard.type(f'PRINT "{marker[:2]}";"{marker[2:]}"\r')
            bbc.keyboard.wait_until_typing_complete()
            bbc.expect(marker, timeout=TIMEOUT)
            screens.append(bbc.video.screen_text().text)
    return screens


def test_drive_1_is_logical_unit_1_of_target_0(tmp_path: Path, beebium_server_filepath: Path | None) -> None:
    unit0 = _blank_disc(tmp_path / "unit0.dat", "UNIT0")
    unit1 = _blank_disc(tmp_path / "unit1.dat", "UNIT1")
    unit0_before = unit0.read_bytes()

    screens = _type_the_lines([(0, 0, unit0), (0, 1, unit1)], beebium_server_filepath)

    assert NOT_READY not in screens[-1]
    assert "TESTLUN" in _root_names(unit1)
    assert unit0.read_bytes() == unit0_before


def test_mount_of_a_drive_with_no_disc_is_an_error(tmp_path: Path, beebium_server_filepath: Path | None) -> None:
    unit0 = _blank_disc(tmp_path / "unit0.dat", "UNIT0")
    unit0_before = unit0.read_bytes()

    screens = _type_the_lines([(0, 0, unit0)], beebium_server_filepath)

    assert NOT_READY in screens[1]
    assert unit0.read_bytes() == unit0_before


def test_a_disc_at_scsi_id_1_is_not_drive_1(tmp_path: Path, beebium_server_filepath: Path | None) -> None:
    # The reporter's configuration: discs at SCSI IDs 0 and 1, both lun 0.
    disc0 = _blank_disc(tmp_path / "disc0.dat", "DISC0")
    disc1 = _blank_disc(tmp_path / "disc1.dat", "DISC1")
    disc0_before = disc0.read_bytes()
    disc1_before = disc1.read_bytes()

    screens = _type_the_lines([(0, 0, disc0), (1, 0, disc1)], beebium_server_filepath)

    assert NOT_READY in screens[1]
    assert disc0.read_bytes() == disc0_before
    assert disc1.read_bytes() == disc1_before
