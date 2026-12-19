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

"""A hard disc under Pandora with ADFS 1.40, the version Acorn slowed down for the 32016: nothing may
be lost either way over the Tube.

Beebium does not ship ADFS 1.40. The tests take it from ADFS_1_40_ROM, or from a checkout of
acornaeology's acorn-adfs in ~/Code, and skip without it. It is the Model B and B+ version; the
Master's has not been found, so the host is a B+.

Not tested: transfers of part of a sector, which ADFS makes for OSGBPB with a loop of its own.
"""
import os
import random
from pathlib import Path

import pytest
from oaknut.adfs import ADFS

import ns32016_host as host
from beebium.client.screen import read_mode7_screen, screen_contains

ADFS_1_40_FILEPATH = Path(os.environ.get(
    "ADFS_1_40_ROM", "~/Code/acornaeology/acorn-adfs/versions/adfs-1.40/rom/adfs-1.40.rom")).expanduser()
ADFS_1_40_SHA256 = "0f6ee20ee618ab7a6dfe10aa2f3a2af157a02e60994b03f284cdb0bb435097c8"

# Whole sectors go by the 256-byte page transfers (types 6 and 7), and the 55 bytes over by single
# bytes when loading (type 1).
CONTENTS = random.Random(1).randbytes(0x4037)
SAVE_ADDRESS, LOAD_ADDRESS = 0x20000, 0x40000


def _command(bbc, text):
    """Types a command at Pandora's prompt and runs until the prompt is back."""
    bbc.keyboard.type(text + "\n")

    def finished():
        lines = [line.strip() for line in read_mode7_screen(bbc) if line.strip()]
        return len(lines) > 1 and lines[-1] == "*" and lines[-2] == "*" + text

    assert bbc.run_until_or_timeout(finished, emulated_seconds=20.0), read_mode7_screen(bbc)


def _with_both_stopped(bbc, copro, action):
    bbc.debugger.ensure_stopped()
    copro.debugger.ensure_stopped()
    result = action()
    bbc.debugger.run(run_counterpart=True)
    return result


def test_adfs_1_40_saves_and_loads_a_hard_disc_file_without_loss(tmp_path):
    host.need_extension()
    if not ADFS_1_40_FILEPATH.is_file():
        host.missing(f"no ADFS 1.40 ROM at {ADFS_1_40_FILEPATH}: set ADFS_1_40_ROM")
    assert host.sha256(ADFS_1_40_FILEPATH) == ADFS_1_40_SHA256
    image_filepath = tmp_path / "scsi0.dat"
    with ADFS.create_file(image_filepath, capacity="10MB", title="NS32016"):
        pass
    arguments = ["--acorn-scsi", "--scsi-hdd", f"0:{image_filepath}",
                 "--sideways", f"slot=11:type=rom:image={ADFS_1_40_FILEPATH}"]
    with host.launch(arguments + host.host_args() + host.tube_args()) as bbc:
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                        emulated_seconds=30.0)
        bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
        copro = bbc.connect_coprocessor()
        ram = copro.memory.region("ram")
        _command(bbc, "ADFS")
        _command(bbc, "MOUNT 0")
        _with_both_stopped(bbc, copro, lambda: ram.bus.write(SAVE_ADDRESS, CONTENTS))
        _command(bbc, f"SAVE BIG {SAVE_ADDRESS:X} +{len(CONTENTS):X}")
        _command(bbc, f"LOAD BIG {LOAD_ADDRESS:X}")
        loaded = _with_both_stopped(bbc, copro, lambda: bytes(ram.peek.read(LOAD_ADDRESS, len(CONTENTS))))
    with ADFS.from_file(image_filepath, read_only=True) as adfs:
        assert adfs.path("$.BIG").read_bytes() == CONTENTS  # what was saved
    assert loaded == CONTENTS
