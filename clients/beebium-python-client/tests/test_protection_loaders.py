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

"""Kevin Edwards's tape protection loaders, from a disc, when the disc is at hand (#327).

The loaders of Alien 8, Lunar Jetman and Nightshade decrypt their next stage
with keys taken from the VIA timers, read and written by read-modify-write
instructions and inside timer interrupts, so they decode only when the VIAs
and the 6502's interrupt timing are as a real Model B's. Each loader, run from
its BASIC stub, either reaches its decoded page at &0E00 or fails its check
and hangs after OSBYTE 200,3.

The disc holds only the loaders, lent by Kevin Edwards to jsbeeb (its
public/discs/Protection.ssd, also beebjit's test/misc/protection.ssd). It is
his copyright and is never committed. These tests run only when the
environment variable BEEBIUM_PROTECTION_DISC_FILEPATH names it, or when it is
at tests/assets/discs/local-Protection.ssd (local-* is never committed); they
skip otherwise. Each takes a few seconds of emulated time.

The quick checks of the hardware facts behind these loaders are the C++ tests
in tests/test_via_irq_real_hardware.cpp, which run with the regular suite.
"""

from __future__ import annotations

import os
import time
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.basic import Basic
from beebium.client.exceptions import ServerNotFoundError

DISC_FILEPATH_VARIABLE = "BEEBIUM_PROTECTION_DISC_FILEPATH"
LOCAL_DISC_FILENAME = "local-Protection.ssd"

DECODED_PAGE = 0x0E00
# Emulated seconds; each loader decodes in a few.
DECODE_SECONDS = 60.0


@pytest.fixture(scope="module")
def protection_disc_filepath() -> Path:
    named = os.environ.get(DISC_FILEPATH_VARIABLE)
    if named:
        path = Path(named)
        if not path.is_file():
            pytest.skip(f"{DISC_FILEPATH_VARIABLE} names {path}, which is not a file.")
        return path
    repo_root = Path(__file__).parent.parent.parent.parent
    path = repo_root / "tests" / "assets" / "discs" / LOCAL_DISC_FILENAME
    if not path.is_file():
        pytest.skip(
            f"The protection loader disc is not at hand: set {DISC_FILEPATH_VARIABLE} to jsbeeb's "
            f"Protection.ssd, or put it at {path}."
        )
    return path


@pytest.mark.parametrize("loader", ["NIGHTSH", "JETMAN", "ALIEN8"])
def test_a_protection_loader_decodes_its_next_stage(
    loader: str, protection_disc_filepath: Path, beebium_server_filepath: Path | None
) -> None:
    try:
        with Beebium.launch(
            server=beebium_server_filepath, variant="model-b", preset="model-b-8271-disc", startup_timeout=20
        ) as bbc:
            Basic(bbc).wait_for_prompt(timeout=20)
            bbc.disc.drive(0).insert(protection_disc_filepath)
            bbc.debugger.add_breakpoint(DECODED_PAGE)
            bbc.keyboard.type(f'CHAIN "B.{loader}"\r')
            deadline = time.monotonic() + DECODE_SECONDS
            while bbc.debugger.get_state().is_running and time.monotonic() < deadline:
                time.sleep(0.1)
            pc = bbc.cpu.registers.pc
            assert pc == DECODED_PAGE, (
                f"{loader} did not reach &{DECODED_PAGE:04X} in {DECODE_SECONDS:.0f} seconds; "
                f"it is at &{pc:04X}, as after its failed check."
            )
    except ServerNotFoundError as e:
        pytest.skip(str(e))
