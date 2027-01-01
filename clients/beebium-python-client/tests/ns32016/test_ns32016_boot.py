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

"""Pandora boots to its banner and the `*` prompt. The boot is checked against V2.00, the measured
board's ROM and the only one analysed; V0.61 and V1.00 start with a JUMP rather than SETCFG [F] and
are not analysed, so only V2.00's banner is asserted (the brief of 18 Dec 2026).

The banner the NS32016 core prints is `Pandora 32000 V2.00` and the fitted RAM, over the host's
filing-system line and the `*` prompt. The chip names itself 32000 (the family), not 32016.
"""
import pytest

from beebium.client.screen import read_mode7_screen, screen_contains

import ns32016_host as host

BOOT_SECONDS = 30.0


def _banner_shows(extra_args, text, variant=host.HOST_VARIANT):
    with host.launch(extra_args, variant=variant) as bbc:
        seen = bbc.run_until_or_timeout(lambda: screen_contains(bbc, text), emulated_seconds=BOOT_SECONDS)
        if not seen:
            print("\n".join(read_mode7_screen(bbc)))
        return seen


def test_host_has_a_filing_system():
    """Without a filing system the banner test would fail on any plugin and say nothing about ours.
    Checked before the extension gate so the host side is exercised even while the plugin is a
    board-only slice."""
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    if not host.SERVER:
        host.missing("no server under test: build first, or give --beebium-server")
    with host.launch(host.host_args()) as bbc:
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Acorn 1770 DFS"),
                                        emulated_seconds=BOOT_SECONDS)


def test_bundled_v2_boots_to_the_prompt():
    """The shipped default (Pandora V2.00) boots to its banner with no rom= setting."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    assert _banner_shows(host.host_args() + host.tube_args(), "Pandora 32000 V2.00")


def test_rom_override_names_another_image():
    """A rom= override boots a named image instead of the default. V2.00 is the one that boots
    today; V0.61 and V1.00 are declared so a user may name them, but are not asserted to boot."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    image = host.ROMS_FOLDER / host.DEFAULT_PANDORA
    assert _banner_shows(host.host_args() + host.tube_args(f"rom={image}"), "Pandora 32000 V2.00")


@pytest.mark.parametrize("variant", ["model-b", "model-b-plus", "master-128"])
def test_pandora_boots_on_each_available_host(variant):
    """The shipped host is a Model B+, but the coprocessor is offered on a Model B and a Master 128
    too; Pandora's banner must come up on all three. The Model B and B+ take the 1770 DFS, the
    Master uses the filing systems in its MOS."""
    host.need_extension()
    if host.host_args(variant) and not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    assert _banner_shows(host.host_args(variant) + host.tube_args(), "Pandora 32000 V2.00",
                         variant=variant)


@pytest.mark.parametrize("clock_mhz", [6, 8, 10])
def test_the_coprocessor_clock_keeps_its_clocks_to_the_host_cycle(clock_mhz):
    """The clock setting picks the crystal: 12, 16 or 20 MHz, so six, eight or ten ticks a 2 MHz
    host cycle, and a CPU clock is two ticks. The 6, 8 or 10 MHz core must therefore advance exactly
    three, four or five clocks for each host cycle. Beebium's pacing sets the core's deadline at that
    ratio (ticks_due / 2 CPU clocks); this pins it end to end, and shows Pandora boots at each clock.
    6 MHz is the default, so it is launched without the setting. The boot runs first so the
    reset/PRST transient, where the core is held and does not advance, is behind the measurement,
    and the window is long so the per-batch overshoot (bounded by one instruction) is lost against
    it."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    settings = [] if clock_mhz == 6 else [f"clock={clock_mhz}"]
    with host.launch(host.host_args() + host.tube_args(*settings)) as bbc:
        copro = bbc.connect_coprocessor()
        booted = bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                          emulated_seconds=BOOT_SECONDS)
        assert booted, "\n".join(read_mode7_screen(bbc))
        bbc.debugger.ensure_stopped()
        host_start = bbc.debugger.cycle_count
        copro_start = copro.debugger.cycle_count
        bbc.debugger.step_cycles(2_000_000)  # one second of host time at 2 MHz.
        host_ran = bbc.debugger.cycle_count - host_start
        copro_ran = copro.debugger.cycle_count - copro_start
        assert host_ran >= 1_900_000  # the host really advanced about a second.
        assert copro_ran / host_ran == pytest.approx(clock_mhz / 2, abs=0.002)


def test_pandora_boots_on_a_10mhz_board_with_its_chips_and_rom_wait():
    """The chip_revision and rom_wait settings reach the board: as a 10 MHz board is, with the Rev R and
    Rev E chips and one wait state on the ROM, Pandora boots."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    with host.launch(host.host_args() + host.tube_args("clock=10", "chip_revision=R/E", "rom_wait=1")) as bbc:
        booted = bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                          emulated_seconds=BOOT_SECONDS)
        assert booted, "\n".join(read_mode7_screen(bbc))
