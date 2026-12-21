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

"""Blank hard discs from the server's templates (#369), against a real server.

The client lists the templates and has the server make a 10 MB disc, which a
Master 128 then has as its SCSI hard disc: ADFS catalogues it as empty.
"""

from __future__ import annotations

from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.disc import DiscError, DiscErrorKind
from beebium.client.exceptions import ServerNotFoundError

TIMEOUT = 30.0
EXPECTED = [("Acorn ADFS 10 MB", 10002432), ("Acorn ADFS 20 MB", 20004864), ("Acorn ADFS 30 MB", 30007296)]


def _launch(server: Path | None, **kwargs) -> Beebium:
    try:
        return Beebium.launch(server=server, **kwargs)
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_blank_hard_disc_catalogues_as_empty(tmp_path: Path, beebium_server_filepath: Path | None) -> None:
    with _launch(beebium_server_filepath) as bbc:
        templates = bbc.disc.list_blank_hard_discs()
        assert [(t.label, t.size_bytes) for t in templates] == EXPECTED
        created = bbc.disc.create_hard_disc("Acorn ADFS 10 MB", tmp_path / "work")
    assert created == tmp_path / "work.dat"
    assert created.stat().st_size == 10002432
    assert (tmp_path / "work.dsc").stat().st_size == 22

    with _launch(
        beebium_server_filepath,
        variant="master-128",
        preset="master-128-mos-3-50",
        extra_args=["--speed", "10", "--acorn-scsi", "--scsi-hdd", f"0:{created}"],
    ) as bbc:
        bbc.wait_until_ready()
        # *FADFS starts ADFS without touching a disc; its drive 0 is the hard disc.
        for line in ("*FADFS", "*MOUNT 0", "*CAT", 'PRINT "DO";"NE"'):
            bbc.keyboard.type(line + "\r")
            bbc.keyboard.wait_until_typing_complete()
        bbc.expect("DONE", timeout=TIMEOUT)
        screen = bbc.video.screen_text().text
    lines = [line.rstrip() for line in screen.splitlines() if line.strip()]
    start = max(i for i, line in enumerate(lines) if line.strip() == ">*CAT")
    end = max(i for i, line in enumerate(lines) if line.startswith('>PRINT "DO"'))
    catalogue = lines[start + 1 : end]
    # No title, cycle 00, the root directory and not one entry.
    assert [line.split() for line in catalogue] == [
        ["(00)"],
        ["Drive:0", "Option", "00", "(Off", ")"],
        ["Dir.", "$", "Lib.", '"Unset"'],
    ], screen


def test_create_hard_disc_refuses_another_extension(tmp_path: Path, beebium_server_filepath: Path | None) -> None:
    with _launch(beebium_server_filepath) as bbc:
        with pytest.raises(DiscError) as caught:
            bbc.disc.create_hard_disc("Acorn ADFS 10 MB", tmp_path / "work.adl")
    assert caught.value.kind == DiscErrorKind.WRONG_EXTENSION
    assert not any(tmp_path.iterdir())
