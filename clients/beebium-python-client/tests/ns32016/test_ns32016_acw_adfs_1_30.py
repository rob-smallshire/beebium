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

"""ADFS 1.30 on the Large 32016 board at both its clocks, 8 and 10 MHz: the proof behind the Large
32016 preset's ADFS. 1.30 is the release the Cambridge Workstation shipped with, and the one with the
floppy driver that 1.40, slowed for the 6 MHz co-processor, lacks.

Each test has the preset's arrangement (DFS 2.26 in slot 9, ADFS 1.30 in slot 11, the 30 MB Panos
disc on SCSI) with the board at the clock under test, and says that nothing is lost over the Tube:
a file of several tens of KB to and from the hard disc; on a 640 KB floppy in drive 0 (ADFS drive
4), files saved, a directory of several, a catalogue, a file saved over with a longer one, a
deletion and *COMPACT, then everything loaded back; and Panos's own installation check.
"""
import random
import shutil
from pathlib import Path

import pytest
from oaknut.adfs import ADFS

import ns32016_host as host
from beebium.client.screen import read_mode7_screen, screen_contains

REPO_DIRPATH = Path(__file__).resolve().parents[4]
LIBRARY_DIRPATH = REPO_DIRPATH / "discs" / "library"
BLANK_ADFS_L_FILEPATH = REPO_DIRPATH / "discs" / "blank" / "Acorn ADFS L 640K.adl"
PANOS_HARD_DISC_STEM = "panos-1_40-winchester-30mb"
ADFS_1_30_SHA256 = "4f785bb4572bde31a93f12687dec501c9005b6a0decc6ac943c657447095a563"
BOOT_SECONDS = 30.0
SAVE_ADDRESS, LOAD_ADDRESS = 0x20000, 0x80000
CLOCKS = [8, 10]


def _need_acw():
    host.need_extension()
    if "tube-acw-32016" not in host.server("list-extensions").stdout:
        host.missing("this server has no tube-acw-32016 extension")


def _hard_disc_copy(tmp_path):
    """A copy of the Panos hard disc, so the library's master is never written."""
    for suffix in (".dat", ".dsc"):
        shutil.copyfile(LIBRARY_DIRPATH / (PANOS_HARD_DISC_STEM + suffix),
                        tmp_path / (PANOS_HARD_DISC_STEM + suffix))
    return tmp_path / (PANOS_HARD_DISC_STEM + ".dat")


def _arguments(hard_disc_filepath, clock_mhz):
    return ["--sideways", "slot=9:type=rom:image=acorn-dfs_2_26.rom",
            "--sideways", "slot=11:type=rom:image=acorn-adfs_1_30.rom",
            "--acorn-scsi", "--scsi-hdd", f"scsi-id=0:image={hard_disc_filepath}",
            "--tube-acw-32016", f"clock={clock_mhz}"]


def _boot(bbc):
    """Runs to Pandora's prompt and checks the banner: all 4 MB, and ADFS 1.30 current."""
    assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                    emulated_seconds=BOOT_SECONDS)
    bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
    lines = [line.strip() for line in read_mode7_screen(bbc) if line.strip()]
    assert "4096 KB" in " ".join(lines), lines
    assert "Acorn ADFS" in lines and lines[-1] == "*", lines


def _command(bbc, text, emulated_seconds=60.0):
    """Types a command at Pandora's prompt, runs until the prompt has stood below it for a second,
    and returns the lines it printed. Every command a test types is different, so its echo is the
    one just typed."""
    bbc.keyboard.type(text + "\n")
    stood = 0

    def lines():
        return [line.rstrip() for line in read_mode7_screen(bbc) if line.strip()]

    def finished():
        nonlocal stood
        now = lines()
        echoed = "*" + text in [line.strip() for line in now[:-1]]
        stood = stood + 1 if echoed and now[-1].strip() == "*" else 0
        return stood >= 4

    assert bbc.run_until_or_timeout(finished, emulated_seconds=emulated_seconds, chunk_seconds=0.25), (
        "\n".join(lines()))
    now = [line.strip() for line in lines()]
    start = len(now) - 1 - now[::-1].index("*" + text)
    printed = now[start + 1:-1]
    assert not any("rror" in line or "Bad" in line or "not found" in line for line in printed), printed
    return printed


def _write(bbc, copro, address, contents):
    bbc.debugger.ensure_stopped()
    copro.debugger.ensure_stopped()
    copro.memory.region("ram").bus.write(address, contents)
    bbc.debugger.run(run_counterpart=True)


def _read(bbc, copro, address, length):
    bbc.debugger.ensure_stopped()
    copro.debugger.ensure_stopped()
    contents = bytes(copro.memory.region("ram").peek.read(address, length))
    bbc.debugger.run(run_counterpart=True)
    return contents


def _save(bbc, copro, name, contents):
    _write(bbc, copro, SAVE_ADDRESS, contents)
    _command(bbc, f"SAVE {name} {SAVE_ADDRESS:X} +{len(contents):X}")


def _load(bbc, copro, name, length):
    _write(bbc, copro, LOAD_ADDRESS, bytes(length))  # so a load that does nothing cannot pass
    _command(bbc, f"LOAD {name} {LOAD_ADDRESS:X}")
    return _read(bbc, copro, LOAD_ADDRESS, length)


def test_adfs_1_30_is_the_rom_expected():
    host.need_extension()
    assert host.sha256(host.ROMS / "acorn-adfs_1_30.rom") == ADFS_1_30_SHA256


@pytest.mark.parametrize("clock_mhz", CLOCKS)
def test_adfs_1_30_saves_and_loads_a_hard_disc_file_without_loss(tmp_path, clock_mhz):
    """48 KB and a few bytes to the Panos hard disc and back: whole sectors by the Tube's page
    transfers, and the bytes over by single bytes."""
    _need_acw()
    contents = random.Random(clock_mhz).randbytes(0xC037)
    hard_disc_filepath = _hard_disc_copy(tmp_path)
    with host.launch(_arguments(hard_disc_filepath, clock_mhz)) as bbc:
        _boot(bbc)
        copro = bbc.connect_coprocessor()
        _save(bbc, copro, "BIG", contents)
        assert _load(bbc, copro, "BIG", len(contents)) == contents
    with ADFS.from_file(hard_disc_filepath, read_only=True) as adfs:
        assert adfs.path("$.BIG").read_bytes() == contents


@pytest.mark.parametrize("clock_mhz", CLOCKS)
def test_adfs_1_30_uses_a_floppy_without_loss(tmp_path, clock_mhz):
    """A blank 640 KB floppy in drive 0, which ADFS calls drive 4: a file of 40 KB, a directory of
    four files, a catalogue, the first file saved over with a longer one, a file deleted, *COMPACT,
    and every file loaded back as it was saved."""
    _need_acw()
    rng = random.Random(100 + clock_mhz)
    first = rng.randbytes(0xA123)
    files = {f"F{n}": rng.randbytes(size) for n, size in enumerate((0x1000, 0x2345, 0x800, 0x3001), 1)}
    second = rng.randbytes(0xC0DE)
    floppy_filepath = tmp_path / "floppy.adl"
    shutil.copyfile(BLANK_ADFS_L_FILEPATH, floppy_filepath)
    with host.launch(_arguments(_hard_disc_copy(tmp_path), clock_mhz)) as bbc:
        _boot(bbc)
        copro = bbc.connect_coprocessor()
        bbc.disc.drive(0).insert(floppy_filepath, write_protect=False)
        _command(bbc, "MOUNT 4")
        _save(bbc, copro, "FIRST", first)
        _command(bbc, "CDIR D")
        _command(bbc, "DIR D")
        for name, contents in files.items():
            _save(bbc, copro, name, contents)
        _command(bbc, "DIR $")
        catalogue = " ".join(_command(bbc, "CAT"))
        assert "FIRST" in catalogue and "D" in catalogue.split(), catalogue
        _save(bbc, copro, "FIRST", second)
        _command(bbc, "DELETE D.F2")
        # The work area is pages &30 to &7B of the host's memory: the ACW 443 manual gives *COMPACT
        # 30 50, screen memory, which shadow mode hides there (p131), but here the screen is shown,
        # and under Pandora the host's memory below it is free.
        _command(bbc, "COMPACT 30 4C", emulated_seconds=300.0)
        loaded = {"FIRST": _load(bbc, copro, "FIRST", len(second))}
        for name in ("F1", "F3", "F4"):
            loaded[f"D.{name}"] = _load(bbc, copro, f"D.{name}", len(files[name]))
    expected = {"FIRST": second, **{f"D.{name}": files[name] for name in ("F1", "F3", "F4")}}
    with ADFS.from_file(floppy_filepath, read_only=True) as adfs:  # what was saved
        assert sorted(path.name for path in adfs.path("$.D").iterdir()) == ["F1", "F3", "F4"]
        for name, contents in expected.items():
            assert _first_difference(adfs.path(f"$.{name}").read_bytes(), contents) is None, name
    for name, contents in expected.items():  # what was loaded
        assert _first_difference(loaded[name], contents) is None, name


def _first_difference(got, want):
    """None if equal, else where they first differ and the lengths, for a readable failure."""
    if got == want:
        return None
    index = next((i for i, (g, w) in enumerate(zip(got, want)) if g != w), min(len(got), len(want)))
    return f"first difference at 0x{index:X} of 0x{len(want):X} (got 0x{len(got):X})"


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


@pytest.mark.slow
@pytest.mark.parametrize("clock_mhz", CLOCKS)
def test_panos_checks_its_installation_under_adfs_1_30(tmp_path, clock_mhz):
    """Panos from the hard disc through ADFS 1.30: a program the installation compiled, then Panos's
    own check of its installation, every file of it read over the Tube."""
    _need_acw()
    with host.launch(_arguments(_hard_disc_copy(tmp_path), clock_mhz)) as bbc:
        _boot(bbc)
        assert "Panos 1.4 (c) Acorn 1986" in _panos_command(bbc, "Panos", prompt="->", emulated_seconds=120.0)
        assert "Hello Fortran world" in _panos_command(
            bbc, "$.PanosTests.fworld", prompt="->", emulated_seconds=60.0)
        assert "$ . Panos installation check completed" in _panos_command(
            bbc, "$.PanosTests.check", prompt="->", emulated_seconds=300.0)
        assert "Leaving Panos" in _panos_command(bbc, ".quit", prompt="*", emulated_seconds=30.0)
