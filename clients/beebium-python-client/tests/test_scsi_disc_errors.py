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

"""What a guest sees when a SCSI hard disc refuses a command (#349).

ADFS's OSWORD &72 passes a command to the disc and returns the error in byte 0
of its control block; OSWORD &73 then gives the sector and the error. Both come
from the disc's answer to REQUEST SENSE.
"""

from __future__ import annotations

from pathlib import Path

import pytest
from oaknut.adfs import ADFS

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError

TIMEOUT = 20.0
VERIFY = 0x2F
READ = 0x08


@pytest.fixture(scope="module")
def bbc_adfs(tmp_path_factory, beebium_server_filepath: Path | None):
    """A Master 128 in BASIC, with ADFS on a 4 MB hard disc."""
    image_filepath = tmp_path_factory.mktemp("scsi") / "scsi0.dat"
    with ADFS.create_file(image_filepath, capacity="4MB", title="Errors"):
        pass
    try:
        bbc = Beebium.launch(
            variant="master-128",
            server=beebium_server_filepath,
            extra_args=["--speed", "10", "--acorn-scsi", "--scsi-hdd", f"0:{image_filepath}"],
        )
    except ServerNotFoundError as e:
        pytest.skip(str(e))
    with bbc:
        bbc.wait_until_ready()
        _run(bbc, "*ADFS", "*MOUNT 0", "DIM B% 20, D% 256, S% 8", done="MOUNTED")
        yield bbc


def _run(bbc: Beebium, *lines: str, done: str) -> None:
    """Type the lines, and wait for a word that only the last one's output holds."""
    for line in (*lines, f'PRINT "{done[:2]}";"{done[2:]}"'):
        bbc.keyboard.type(line + "\r")
        bbc.keyboard.wait_until_typing_complete()
    bbc.expect(done, timeout=TIMEOUT)


def _osword_72(bbc: Beebium, command: int, sector: int, count: int) -> str:
    """The error from OSWORD &72, and OSWORD &73's error and sector after it."""
    _run(
        bbc,
        "CLS",
        f"?B%=0:B%!1=D%:B%?5={command}:B%?6={sector >> 16}:B%?7={sector >> 8 & 255}",
        f"B%?8={sector & 255}:B%?9={count}:B%?10=0",
        "A%=&72:X%=B%:Y%=B% DIV 256:CALL &FFF1",
        "A%=&73:X%=S%:Y%=S% DIV 256:CALL &FFF1",
        'CLS:PRINT "E";~?B%;" L";~!S%;" "',
        done="FINISHED",
    )
    rows = [row.split() for row in bbc.video.screen_text().text.splitlines()]
    return next(row for row in rows if row and row[0].startswith("E"))


@pytest.mark.parametrize("command", [VERIFY, READ], ids=["verify", "read"])
def test_a_sector_past_the_end_of_the_disc_is_an_error(bbc_adfs: Beebium, command: int) -> None:
    """Error &21 is a bad address. In OSWORD &73's copy the top bit says that
    the sector below it is valid."""
    assert _osword_72(bbc_adfs, command, sector=0x1FFFFF, count=1) == ["E21", "LA11FFFFF"]


@pytest.mark.parametrize("command", [VERIFY, READ], ids=["verify", "read"])
def test_a_sector_on_the_disc_is_not_an_error(bbc_adfs: Beebium, command: int) -> None:
    assert _osword_72(bbc_adfs, command, sector=0x123, count=1)[0] == "E0"


def test_the_disc_still_works_after_an_error(bbc_adfs: Beebium) -> None:
    assert _osword_72(bbc_adfs, VERIFY, sector=0x1FFFFF, count=1)[0] == "E21"
    _run(bbc_adfs, "CLS", "*SAVE FILE 2000 +100", "*LOAD FILE 3000", "*CAT", done="CATALOGUED")
    screen = bbc_adfs.video.screen_text().text
    assert "FILE" in screen.split("*CAT", 1)[1]
    assert "Disc error" not in screen
