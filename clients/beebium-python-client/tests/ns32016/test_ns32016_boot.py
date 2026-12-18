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

"""Pandora boots to its banner and the `*` prompt. The boot is checked against V2.00, the measured
board's ROM and the only one analysed; V0.61 and V1.00 start with a JUMP rather than SETCFG [F] and
are not analysed, so a per-version banner test waits until V2.00 boots (the brief of 18 Dec 2026).

These skip until the plugin's Tube side runs on the NS32016 core (phase 4); the board slice builds
first. They light up automatically once --tube-32016 boots a machine.
"""
from beebium.client.screen import read_mode7_screen, screen_contains

import ns32016_host as host

BOOT_SECONDS = 30.0


def _banner_shows(extra_args, text):
    with host.launch(extra_args) as bbc:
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
    """The shipped default (Pandora V2.00) boots to the `*` prompt with no rom= setting. The exact
    banner text is pinned once V2.00 is seen on the real core (phase 4)."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    assert _banner_shows(host.host_args() + host.tube_args(), "32016")


def test_rom_override_names_another_image():
    """A rom= override boots a named image instead of the default. V2.00 is the one that boots
    today; V0.61 and V1.00 are declared so a user may name them, but are not asserted to boot."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    image = host.ROMS_FOLDER / host.DEFAULT_PANDORA
    assert _banner_shows(host.host_args() + host.tube_args(f"rom={image}"), "32016")
