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

"""The plugin as the built server presents it: list-extensions and describe-extension. These skip
until the plugin's Tube side is built into the server (phase 4), when they light up automatically.
Says what Beebium's server does with the plugin; not evidence of what a 32016 board does.
"""
import json

import ns32016_host as host


def test_listed():
    """Beebium guide section 8: list-extensions shows the flag once the plugin is built."""
    host.need_extension()
    assert "tube-32016" in host.server("list-extensions").stdout


def test_described():
    """Beebium guide section 8: describe-extension shows the settings, rom, ram, clock, chip_revision
    and rom_wait, and no behaviour switch (those are edited in Options.hpp, not on the command line)."""
    host.need_extension()
    text = host.server("describe-extension", "tube-32016").stdout
    keys = [row["key"] for row in json.loads(host.MANIFEST.read_text())["parameters"]]
    assert keys == ["rom", "ram", "clock", "chip_revision", "rom_wait"]
    for key in keys:
        assert f"\n{key}\t" in text
    assert "tube.access_ns" not in text
    assert "nmi.nesting" not in text
