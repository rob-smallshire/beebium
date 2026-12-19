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

"""Panos 1.40 from the hard disc of the shipped 32016 preset, started as its user would start it.

The disc is packaging/discs/build-panos-image.py's; a machine made from the preset gets a copy of it.
"""
from pathlib import Path

import pytest

import ns32016_host as host
from beebium.client.screen import screen_contains

PRESET = "model-b-plus-32016-copro"
PANOS_DISC_1_FILEPATH = (Path(__file__).resolve().parents[4] / "discs" / "library"
                         / "panos-1_40-disc-1-startup-and-utilities.dsd")


def _screen(bbc):
    """The screen's lines, without the flashing cursor. Panos uses a bitmap mode."""
    lines = [line.rstrip() for line in bbc.video.screen_text(search="aligned").text.splitlines()]
    lines = [line for line in lines if line]
    if lines:
        lines[-1] = lines[-1].rstrip("_ ")
    return [line for line in lines if line]


def _command(bbc, text, prompt, emulated_seconds):
    """Types a command, runs until the prompt has stood for a second, and returns the screen."""
    bbc.keyboard.type(text + "\n")
    stood = 0

    def finished():
        nonlocal stood
        lines = _screen(bbc)
        stood = stood + 1 if lines and lines[-1] == prompt else 0
        return stood >= 4

    assert bbc.run_until_or_timeout(finished, emulated_seconds=emulated_seconds, chunk_seconds=0.25), (
        "\n".join(_screen(bbc)))
    return _screen(bbc)


@pytest.mark.slow
def test_panos_starts_from_the_presets_hard_disc():
    """*Panos alone at the prompt the preset starts at, as ADFS is current there, then a program that
    the installation compiled, then Panos's own check of its installation, and back to Pandora,
    where *DISC still reaches the floppies."""
    host.need_extension()
    with host.launch([], preset=PRESET) as bbc:
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                        emulated_seconds=30.0)
        bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
        start_up = _screen(bbc)
        assert "Acorn ADFS-32" in start_up and "Acorn 1770 DFS" not in start_up, start_up
        assert start_up[-1] == "*", start_up
        assert "Panos 1.4 (c) Acorn 1986" in _command(bbc, "Panos", prompt="->", emulated_seconds=120.0)
        assert "Date set to '1986-12-01 16:00:00.00'" in _command(
            bbc, "Set date 1-dec-86 16:00", prompt="->", emulated_seconds=30.0)
        assert "Hello Fortran world" in _command(
            bbc, "$.PanosTests.fworld", prompt="->", emulated_seconds=60.0)
        assert "$ . Panos installation check completed" in _command(
            bbc, "$.PanosTests.check", prompt="->", emulated_seconds=300.0)
        assert "Leaving Panos" in _command(bbc, ".quit", prompt="*", emulated_seconds=30.0)
        bbc.disc.drive(0).insert(PANOS_DISC_1_FILEPATH, write_protect=True)
        _command(bbc, "DISC", prompt="*", emulated_seconds=20.0)
        catalogue = _command(bbc, "CAT", prompt="*", emulated_seconds=20.0)
        assert any("!Boot" in line for line in catalogue), catalogue
