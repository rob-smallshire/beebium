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

"""The AMX Mouse driven through PointerService and read by the AMX ROM (#211).

A BASIC program turns the ROM's mouse driver on and reads OSWORD 64 only when
asked: the read looks at the user port, which loses a count that is still
waiting for the ROM's interrupt handler.
"""

from __future__ import annotations

import math
import shutil
import subprocess
import time
from collections.abc import Callable, Iterator
from dataclasses import dataclass
from pathlib import Path

import grpc
import pytest

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError
from beebium.client.pointer import PointerObserver

OAKNUT_DISC = ["uvx", "--from", "oaknut-disc>=12.10.0", "oaknut-disc"]
OAKNUT_BASIC = ["uvx", "oaknut-basic"]

AMX_ROM_FILENAME = "amx-super-rom_3_41.rom"

# The block is at &72: X, Y (two bytes each), text X, text Y, buttons.
READ_PROGRAM = """\
10 MODE 4
20 *MOUSE ON
30 A%=64:X%=&72:Y%=0:?&70=0
40 REPEAT
50 REPEAT UNTIL ?&70=0
60 CALL &FFF1
70 ?&70=&FF
80 UNTIL FALSE
"""

# A MODE 4 pixel is four graphics units, and so is a count.
UNITS_PER_PIXEL = 4


def _run(args: list[str]) -> None:
    subprocess.run(args, check=True, capture_output=True)


def _wait_until(condition: Callable[[], bool], what: str, timeout: float = 20.0) -> None:
    deadline = time.monotonic() + timeout
    while not condition():
        assert time.monotonic() < deadline, f"timed out waiting for {what}"
        time.sleep(0.02)


@dataclass(frozen=True)
class Mouse:
    """What OSWORD 64 returned."""

    x: int
    y: int
    buttons: int


def _read_mouse(bbc: Beebium) -> Mouse:
    bbc.memory.address.bus[0x70] = 0
    _wait_until(lambda: bbc.memory.address.peek[0x70] == 0xFF, "the program to read the mouse")
    block = bytes(bbc.memory.address.peek[0x72:0x79])
    return Mouse(
        x=int.from_bytes(block[0:2], "little", signed=True),
        y=int.from_bytes(block[2:4], "little", signed=True),
        buttons=block[6],
    )


def _wait_applied(bbc: Beebium, sequence: int) -> None:
    """Wait for an event to be applied and its motion to have reached the guest."""

    def settled() -> bool:
        status = bbc.pointer.status()
        return status.last_sequence == sequence and status.owed == (0, 0)

    _wait_until(settled, f"event {sequence}")


@pytest.fixture(scope="module")
def mouse_disc_filepath(tmp_path_factory: pytest.TempPathFactory) -> Path:
    if shutil.which("uvx") is None:
        pytest.skip("uvx (from uv) is needed to build the BASIC disc")
    dirpath = tmp_path_factory.mktemp("mouse-disc")
    disc_filepath = dirpath / "mouse.ssd"
    _run([*OAKNUT_DISC, "create", str(disc_filepath), "--title", "MOUSE"])
    source_filepath = dirpath / "READ.bas"
    source_filepath.write_text(READ_PROGRAM, encoding="ascii")
    tokenised_filepath = dirpath / "READ.tok"
    _run([*OAKNUT_BASIC, "tokenise", str(source_filepath), str(tokenised_filepath)])
    _run([*OAKNUT_DISC, "put", "--load", "0x1900", "--exec", "0x8023",
          f"{disc_filepath}:$.READ", str(tokenised_filepath)])
    return disc_filepath


@pytest.fixture(scope="module")
def bbc_mouse(
    mos_filepath: Path,
    basic_filepath: Path | None,
    beebium_server_filepath: Path | None,
    beebium_roms_dirpath: Path,
    dfs_1770_rom_filepath: Path,
    mouse_disc_filepath: Path,
) -> Iterator[Beebium]:
    """A Model B with the AMX Mouse and its ROM, running the program."""
    amx_rom_filepath = beebium_roms_dirpath / AMX_ROM_FILENAME
    if not amx_rom_filepath.exists():
        pytest.skip(f"{AMX_ROM_FILENAME} not found")
    try:
        with Beebium.launch(
            mos_filepath=mos_filepath,
            basic_filepath=basic_filepath,
            server=beebium_server_filepath,
            extra_args=[
                "--amx-mouse",
                "--fdc",
                "acorn-1770",
                "--sideways",
                f"slot=14:type=rom:image={dfs_1770_rom_filepath}",
                "--sideways",
                f"slot=13:type=rom:image={amx_rom_filepath}",
            ],
            startup_timeout=20.0,
        ) as bbc:
            bbc.disc.drive(0).insert(mouse_disc_filepath, write_protect=True)
            bbc.basic.wait_for_prompt(timeout=20.0)
            bbc.memory.address.bus[0x70] = 1
            bbc.keyboard.type('CHAIN "READ"\r')
            _wait_until(lambda: bbc.memory.address.peek[0x70] == 0xFF, "the program to start")
            yield bbc
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_the_mouse_is_listed_with_its_buttons(bbc_mouse: Beebium) -> None:
    (mouse,) = bbc_mouse.pointer.list()
    assert mouse.pointer_id == "amx-mouse"
    assert mouse.display_name == "AMX Mouse"
    assert [b.id for b in mouse.buttons] == ["execute", "move", "cancel"]


def test_the_guests_pointer_is_kept_under_the_hosts(bbc_mouse: Beebium) -> None:
    pointer = bbc_mouse.pointer

    # The hand goes round in circles until the server sees the guest's pointer.
    def observed() -> bool:
        for step in range(40):
            angle = step * 2 * math.pi / 40
            pointer.move_to(160 + 50 * math.sin(angle), 128 - 50 * (1 - math.cos(angle)))
            time.sleep(0.02)
        return pointer.status().observer is PointerObserver.MEMORY

    _wait_until(observed, "the server to find the guest's pointer")

    sequence = pointer.move_to(250, 60)
    _wait_until(
        lambda: (status := pointer.status()).last_sequence == sequence
        and status.converged
        and status.guest_position == pytest.approx((250, 60), abs=1.5),
        "the guest's pointer to arrive",
    )
    arrived = _read_mouse(bbc_mouse)
    assert arrived.x == pytest.approx(250 * UNITS_PER_PIXEL, abs=UNITS_PER_PIXEL)
    assert arrived.y == pytest.approx(1023 - 60 * UNITS_PER_PIXEL, abs=UNITS_PER_PIXEL)

    # A motion is relative: an eighth of the view left and a sixteenth down.
    _wait_applied(bbc_mouse, pointer.motion(-80, 32, 640, 512))
    moved = _read_mouse(bbc_mouse)
    assert moved.x - arrived.x == -160
    assert moved.y - arrived.y == -64
    pointer.release()


def test_the_buttons_are_held_until_the_stream_ends(bbc_mouse: Beebium) -> None:
    pointer = bbc_mouse.pointer
    released = _read_mouse(bbc_mouse).buttons
    _wait_applied(bbc_mouse, pointer.buttons(execute=True))
    execute = _read_mouse(bbc_mouse).buttons
    assert execute != released

    _wait_applied(bbc_mouse, pointer.buttons(execute=False, cancel=True))
    assert _read_mouse(bbc_mouse).buttons not in (released, execute)

    pointer.release()
    assert _read_mouse(bbc_mouse).buttons == released


def test_an_unknown_button_is_refused_with_the_servers_sentence(bbc_mouse: Beebium) -> None:
    bbc_mouse.pointer.buttons(left=True)
    with pytest.raises(grpc.RpcError) as excinfo:
        bbc_mouse.pointer.release()
    assert excinfo.value.code() == grpc.StatusCode.INVALID_ARGUMENT
    assert excinfo.value.details() == "The pointing device amx-mouse has no button named left."


def test_an_unknown_pointer_is_refused_with_the_servers_sentence(bbc_mouse: Beebium) -> None:
    pointer = bbc_mouse.pointer
    pointer.pointer_id = "trackball"
    try:
        pointer.move_to(10, 10)
        with pytest.raises(grpc.RpcError) as excinfo:
            pointer.release()
    finally:
        pointer.pointer_id = "amx-mouse"
    assert excinfo.value.code() == grpc.StatusCode.NOT_FOUND
    assert excinfo.value.details() == "There is no pointing device named trackball."


def test_a_machine_without_a_mouse_lists_none(bbc: Beebium) -> None:
    assert bbc.pointer.list() == []
