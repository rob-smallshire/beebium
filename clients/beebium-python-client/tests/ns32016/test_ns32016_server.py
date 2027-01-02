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

import pytest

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


@pytest.mark.parametrize("extension", ["acorn-32016-coprocessor", "acorn-acw-32016-coprocessor"])
def test_the_revisions_say_which_chips_they_are(extension):
    """The schema every client builds its Configuration pane from names the chips whose revisions
    the chip_revision setting chooses, on either 32016 board."""
    host.need_extension()
    schema = json.loads(host.server("describe-preset-schema").stdout)
    catalogue = next(s["catalogue"] for s in schema["sections"] if s["type"] == "extensions")
    parameters = next(e["parameters"] for e in catalogue if e["name"] == extension)
    setting = next(p for p in parameters if p["key"] == "chip_revision")
    assert setting["label"] == "CPU and FPU revisions"
    assert [(c["value"], c["label"]) for c in setting["choices"]] == [
        ("K/D", "CPU Rev K, FPU Rev D"),
        ("R/E", "CPU Rev R, FPU Rev E"),
    ]
