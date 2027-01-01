# Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

"""The Cambridge Workstation's 32016 board (plugin acorn-acw-32016-coprocessor) through Beebium's
server: its settings, Pandora's banner with the RAM it finds, the clock against the host's, a hard
disc file over the Tube without loss, Panos 1.40 from the co-processor preset's hard disc, and the
Large 32016 preset, the co-processor preset with this board in place of the co-processor.

The board is read from the ACW 443 service manual (docs/discussion/acw-32016-board.md); nothing on it
has been measured, so these say what Beebium does with that reading, not what a board does. The host
is a Model B+: the Workstation's I/O processor is in effect one, and the manual says the board can be
tested on a Model B (p102).
"""
import json
import shutil
from pathlib import Path

import pytest

import ns32016_host as host
from beebium.client.screen import read_mode7_screen, screen_contains


ACW_PLUGIN_DIRPATH = host.PLUGIN_FOLDER.parent / "acorn-acw-32016-coprocessor"
ACW_MANIFEST_FILEPATH = ACW_PLUGIN_DIRPATH / "manifest.json"
LIBRARY_DIRPATH = Path(__file__).resolve().parents[4] / "discs" / "library"
PANOS_HARD_DISC_STEM = "panos-1_40-winchester-30mb"
BOOT_SECONDS = 30.0


def _need_acw():
    host.need_extension()
    if "tube-acw-32016" not in host.server("list-extensions").stdout:
        host.missing("this server has no tube-acw-32016 extension")


def _acw_args(*settings):
    return ["--tube-acw-32016", ":".join(settings)] if settings else ["--tube-acw-32016"]


def test_described():
    """describe-extension shows the board's six settings, and the manifest names them in order."""
    _need_acw()
    text = host.server("describe-extension", "tube-acw-32016").stdout
    keys = [row["key"] for row in json.loads(ACW_MANIFEST_FILEPATH.read_text())["parameters"]]
    assert keys == ["rom", "ram", "clock", "chip_revision", "refresh", "wait"]
    for key in keys:
        assert f"\n{key}\t" in text
    assert "links.byte" not in text


def test_there_is_no_rom_wait_on_this_board():
    """The co-processor's rom_wait is not a setting here: this board's one wait state, wait, is on
    every bus cycle, and its diagram has no link for the ROM alone."""
    _need_acw()
    done = host.server(*host.host_args(), *_acw_args("rom_wait=1"))
    assert done.returncode != 0
    assert "unknown parameter 'rom_wait'" in done.stdout + done.stderr


def test_the_bundled_pandora_is_the_co_processors_v2_00():
    """The bill of materials lists the V2.00 part numbers, so the same image ships with both."""
    ours = ACW_PLUGIN_DIRPATH / "roms" / host.DEFAULT_PANDORA
    theirs = host.ROMS_FOLDER / host.DEFAULT_PANDORA
    assert ours.read_bytes() == theirs.read_bytes()


@pytest.mark.parametrize("settings, banner", [((), "4096 KB"), (("ram=1536",), "1536 KB")])
def test_pandora_finds_the_ram_fitted(settings, banner):
    """The manual shows the banner with 4096 KB (p104); with fewer banks Pandora stops at the first
    empty one."""
    _need_acw()
    with host.launch(host.host_args() + _acw_args(*settings)) as bbc:
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                        emulated_seconds=BOOT_SECONDS), "\n".join(read_mode7_screen(bbc))
        bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
        assert screen_contains(bbc, banner), "\n".join(read_mode7_screen(bbc))


@pytest.mark.parametrize("clock_mhz", [8, 10])
def test_the_clock_keeps_its_clocks_to_the_host_cycle(clock_mhz):
    """A 16 or 20 MHz crystal: four or five CPU clocks a 2 MHz host cycle."""
    _need_acw()
    settings = [] if clock_mhz == 10 else [f"clock={clock_mhz}"]
    with host.launch(host.host_args() + _acw_args(*settings)) as bbc:
        copro = bbc.connect_coprocessor()
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                        emulated_seconds=BOOT_SECONDS), "\n".join(read_mode7_screen(bbc))
        bbc.debugger.ensure_stopped()
        host_start = bbc.debugger.cycle_count
        copro_start = copro.debugger.cycle_count
        bbc.debugger.step_cycles(2_000_000)
        host_ran = bbc.debugger.cycle_count - host_start
        copro_ran = copro.debugger.cycle_count - copro_start
        assert host_ran >= 1_900_000
        assert copro_ran / host_ran == pytest.approx(clock_mhz / 2, abs=0.002)


def _screen(bbc):
    """The screen's lines, without the flashing cursor. Panos uses a bitmap mode."""
    lines = [line.rstrip() for line in bbc.video.screen_text(search="aligned").text.splitlines()]
    lines = [line for line in lines if line]
    if lines:
        lines[-1] = lines[-1].rstrip("_ ")
    return [line for line in lines if line]


def _panos_command(bbc, text, prompt, emulated_seconds):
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


def _panos_hard_disc(tmp_path):
    """A copy of the preset's hard disc, so the library's master is never written."""
    copies = []
    for suffix in (".dat", ".dsc"):
        copy = tmp_path / (PANOS_HARD_DISC_STEM + suffix)
        shutil.copyfile(LIBRARY_DIRPATH / (PANOS_HARD_DISC_STEM + suffix), copy)
        copies.append(copy)
    return copies[0]


@pytest.mark.slow
def test_panos_runs_from_the_hard_disc_at_10_mhz(tmp_path):
    """The co-processor preset's hard disc, ADFS 1.40 and DFS as the preset has them, on the
    Workstation's board at its own 10 MHz with its wait state: Panos starts, runs a compiled program
    and checks its own installation, every byte of it over the Tube."""
    _need_acw()
    disc_filepath = _panos_hard_disc(tmp_path)
    arguments = ["--sideways", "slot=9:type=rom:image=acorn-dfs_2_26.rom",
                 "--sideways", "slot=11:type=rom:image=acorn-adfs_1_40.rom",
                 "--acorn-scsi", "--scsi-hdd", f"scsi-id=0:image={disc_filepath}"]
    with host.launch(arguments + _acw_args()) as bbc:
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                        emulated_seconds=BOOT_SECONDS)
        bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
        start_up = _screen(bbc)
        assert "4096 KB" in " ".join(start_up), start_up
        assert start_up[-1] == "*", start_up
        assert "Panos 1.4 (c) Acorn 1986" in _panos_command(bbc, "Panos", prompt="->", emulated_seconds=120.0)
        assert "Hello Fortran world" in _panos_command(
            bbc, "$.PanosTests.fworld", prompt="->", emulated_seconds=60.0)
        assert "$ . Panos installation check completed" in _panos_command(
            bbc, "$.PanosTests.check", prompt="->", emulated_seconds=300.0)
        assert "Leaving Panos" in _panos_command(bbc, ".quit", prompt="*", emulated_seconds=30.0)


LARGE_PRESET = "model-b-plus-large-32016-copro"
PANOS_DISC_1 = "panos-1_40-disc-1-startup-and-utilities"


def _start_large_preset(bbc):
    """Runs the Large 32016 preset to Pandora's prompt and returns the screen."""
    assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                    emulated_seconds=BOOT_SECONDS)
    bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
    return _screen(bbc)


def test_the_large_32016_preset_starts_in_adfs_at_pandoras_prompt():
    """Pandora finds all 4 MB, ADFS 1.30 is the filing system at power-on (1.40 calls itself
    ADFS-32), and the machine waits at Pandora's prompt without starting Panos."""
    _need_acw()
    with host.launch([], preset=LARGE_PRESET) as bbc:
        start_up = _start_large_preset(bbc)
        assert "4096 KB" in " ".join(start_up), start_up
        assert "Acorn ADFS" in start_up, start_up
        assert not any("DFS" in line and "ADFS" not in line for line in start_up), start_up
        assert start_up[-1] == "*", start_up


@pytest.mark.slow
def test_panos_starts_from_the_large_32016_presets_hard_disc():
    """*Panos at the prompt the preset starts at, then a program the installation compiled, Panos's
    own check of its installation, and back to Pandora, where *DISC still reaches the floppies."""
    _need_acw()
    with host.launch([], preset=LARGE_PRESET) as bbc:
        _start_large_preset(bbc)
        assert "Panos 1.4 (c) Acorn 1986" in _panos_command(bbc, "Panos", prompt="->", emulated_seconds=120.0)
        assert "Hello Fortran world" in _panos_command(
            bbc, "$.PanosTests.fworld", prompt="->", emulated_seconds=60.0)
        assert "$ . Panos installation check completed" in _panos_command(
            bbc, "$.PanosTests.check", prompt="->", emulated_seconds=300.0)
        assert "Leaving Panos" in _panos_command(bbc, ".quit", prompt="*", emulated_seconds=30.0)
        bbc.disc.drive(0).insert(LIBRARY_DIRPATH / f"{PANOS_DISC_1}.dsd", write_protect=True)
        _panos_command(bbc, "DISC", prompt="*", emulated_seconds=20.0)
        catalogue = _panos_command(bbc, "CAT", prompt="*", emulated_seconds=20.0)
        assert any("!Boot" in line for line in catalogue), catalogue


@pytest.mark.parametrize("tube, usable", [(("--tube-32016",), True), (("--tube-acw-32016",), True), ((), False)])
def test_the_panos_discs_are_offered_with_either_32016_board(tube, usable):
    """The Panos discs need a 32016 of either kind, not one plugin: their sidecars say
    coprocessor_family ns32016, which both boards' debuggers give."""
    _need_acw()
    with host.launch(host.host_args() + list(tube)) as bbc:
        items = [item for item in bbc.library.floppy_discs() if item.id == PANOS_DISC_1]
        assert items, f"the server's library has no {PANOS_DISC_1}"
        assert items[0].usable is usable, items[0].reason
        if not usable:
            assert items[0].reason == "Needs a 32016 second processor fitted."
