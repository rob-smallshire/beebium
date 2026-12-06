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

"""The library's PALPROM ROMs (#335) against a real server.

A PALPROM is fitted from the library, whose sidecar says how its carrier
switches banks: by id on the command line and through a preset's
sideways_bank, and a 32K image given by path is refused with a sentence that
says so. Each ROM is then run on a Model B with MOS 1.20 and DFS 2.26 until
something it shows could only have come from a bank other than bank 0, which
is the proof that the carrier switched. Inter-Word runs in the fast tier; the
other twelve are slow tests, run only when -m names slow.

The carrier's tables are tested on synthetic images in C++
(tests/test_palprom_carrier.cpp).
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError
from beebium.client.installation import ServerInstallation

INTER_WORD = "computer-concepts-inter-word_1_02"
PALPROM_SLOT = 13
DFS = "acorn-dfs_2_26"


def _screen(bbc: Beebium) -> str:
    return bbc.video.screen_text().text


def _shows(bbc: Beebium, needle: str, timeout: float = 15.0) -> bool:
    """Run until the screen shows needle, or the timeout passes."""
    return bbc.run_until_or_timeout(lambda: needle in _screen(bbc), timeout)


def _launch(user_dirpath: Path, beebium_server_filepath: Path | None,
            extra_args: list[str], variant: str = "model-b") -> Beebium:
    return Beebium.launch(
        variant=variant,
        server=beebium_server_filepath,
        extra_args=extra_args,
        extra_env={"BEEBIUM_USER_DIRPATH": str(user_dirpath)},
        startup_timeout=20.0,
    )


def _model_b_args(rom_id: str) -> list[str]:
    return ["--fdc", "acorn-1770",
            "--sideways", f"slot=14:type=rom:image={DFS}",
            "--sideways", f"slot={PALPROM_SLOT}:type=rom:image={rom_id}"]


@pytest.fixture
def user_dirpath(tmp_path: Path) -> Path:
    path = tmp_path / "user"
    path.mkdir()
    return path


@contextmanager
def _model_b_with(rom_id: str, user_dirpath: Path,
                  beebium_server_filepath: Path | None,
                  extra_args: list[str] | None = None) -> Iterator[Beebium]:
    try:
        with _launch(user_dirpath, beebium_server_filepath,
                     _model_b_args(rom_id) + (extra_args or [])) as bbc:
            bbc.debugger.ensure_running()
            assert _shows(bbc, "BASIC"), _screen(bbc)
            yield bbc
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def _slot_title(bbc: Beebium, slot: int) -> str:
    socket = bbc.sideways.get_slot_status().find_socket_for_slot(slot)
    assert socket is not None and socket.rom_header is not None
    return socket.rom_header.title


# --- fitting ------------------------------------------------------------------


@pytest.fixture
def inter_word_bbc(user_dirpath: Path, beebium_server_filepath: Path | None) -> Iterator[Beebium]:
    with _model_b_with(INTER_WORD, user_dirpath, beebium_server_filepath) as bbc:
        yield bbc


def test_a_palprom_fitted_by_library_id_switches_banks(inter_word_bbc: Beebium) -> None:
    bbc = inter_word_bbc
    # Titled from bank 0's header, as the MOS sees it at reset.
    assert _slot_title(bbc, PALPROM_SLOT) == "INTER-WORD"
    bbc.keyboard.type("*HELP\r")
    assert _shows(bbc, "INTER-WORD 1.02"), _screen(bbc)
    # The menu is drawn by code in bank 1.
    bbc.keyboard.type("*IWORD\r")
    assert _shows(bbc, "Please enter choice"), _screen(bbc)
    assert "Printer setup" in _screen(bbc)


def test_a_preset_fits_a_palprom_by_library_id(user_dirpath: Path, tmp_path: Path,
                                               beebium_server_filepath: Path | None) -> None:
    preset_filepath = tmp_path / "inter-word.json"
    preset_filepath.write_text(json.dumps({
        "model": "model-b",
        "storage": {"fdc_socket": {"id": "acorn-1770"}},
        "sideways_bank": {"slots": [
            {"slot": 14, "type": "rom", "image_uri": f"{DFS}.rom"},
            {"slot": PALPROM_SLOT, "type": "rom", "image_uri": f"{INTER_WORD}.rom"},
        ]},
    }))
    try:
        with _launch(user_dirpath, beebium_server_filepath,
                     ["--preset", str(preset_filepath)]) as bbc:
            bbc.debugger.ensure_running()
            assert _shows(bbc, "BASIC"), _screen(bbc)
            bbc.keyboard.type("*IWORD\r")
            assert _shows(bbc, "Please enter choice"), _screen(bbc)
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_32k_rom_by_path_is_refused(server_installation: ServerInstallation,
                                      beebium_roms_dirpath: Path,
                                      user_dirpath: Path, tmp_path: Path) -> None:
    library_filepath = beebium_roms_dirpath / f"{INTER_WORD}.rom"
    if not library_filepath.exists():
        pytest.skip(f"the library has no {INTER_WORD}")
    image_filepath = tmp_path / "inter-word.rom"
    shutil.copyfile(library_filepath, image_filepath)
    result = subprocess.run(
        [*server_installation.command("model-b"),
         "--sideways", f"slot={PALPROM_SLOT}:type=rom:image={image_filepath}"],
        capture_output=True, text=True, timeout=60,
        env={**os.environ, "BEEBIUM_USER_DIRPATH": str(user_dirpath)})
    assert result.returncode != 0
    assert ("inter-word.rom is 32K; a PALPROM is fitted from the library, whose sidecar "
            "says how it switches banks.") in result.stderr, result.stderr


# --- each ROM on a Model B ------------------------------------------------------
#
# (id, command, what the screen then shows that only a bank other than 0 holds
# or draws, extra launch arguments)

PROBES = [
    ("computer-concepts-inter-base_2_0a", "*IBASE", "Open database", []),
    ("computer-concepts-spellmaster_1_69", "*FUZZY ELEPHAMT", "ELEPHANT", []),
    ("computer-concepts-mega-rom_1_00", "*HELP", "INTER-SHEET M1.06c", []),
    ("computer-concepts-wordwise-plus_2_04", "*W.", "Segment menu", []),
    ("acornsoft-view-trilogy_0_9", "*SHEET", "ViewSheet", []),
    ("pres-advanced-basic-editor_1_00", "*BE", "Program size", []),
    ("pres-advanced-basic-editor-plus_1_00", "*ROMID", "BASIC (C)1982 Acorn", []),
    ("watford-conquest_1_00", "*FONTEDIT", "FONT OPERATIONS", []),
    ("watford-wapping-editor_1_30", "*WEDIT", "UTILITIES", []),
    ("watford-ted_1_11", "*SHOWBUILD", "No SHOW present", []),
    ("amx-design_1_00", "*DESIGN", "Line Style", ["--amx-mouse"]),
]


@pytest.mark.slow
@pytest.mark.parametrize(("rom_id", "command", "shown", "extra_args"), PROBES,
                         ids=[p[0] for p in PROBES])
def test_a_library_palprom_reaches_beyond_bank_0(rom_id: str, command: str, shown: str,
                                                 extra_args: list[str], user_dirpath: Path,
                                                 beebium_server_filepath: Path | None) -> None:
    with _model_b_with(rom_id, user_dirpath, beebium_server_filepath, extra_args) as bbc:
        bbc.keyboard.type(command + "\r")
        assert _shows(bbc, shown, timeout=30.0), _screen(bbc)


@pytest.mark.slow
def test_quest_paint_visits_its_banks(user_dirpath: Path,
                                      beebium_server_filepath: Path | None) -> None:
    """Quest Paint draws only its pointer, so the proof is the carrier's
    window, read through SidewaysService (which does not switch it): while
    *PAINT starts, it shows banks other than 0."""
    rom_id = "watford-quest-paint_1_10"
    with _model_b_with(rom_id, user_dirpath, beebium_server_filepath, ["--amx-mouse"]) as bbc:
        bank_0_upper = bbc.sideways.read_slot_data(PALPROM_SLOT, 8192, 8192)
        bbc.keyboard.type("*PAINT\r")
        assert bbc.run_until_or_timeout(
            lambda: bbc.sideways.read_slot_data(PALPROM_SLOT, 8192, 8192) != bank_0_upper, 10.0)
