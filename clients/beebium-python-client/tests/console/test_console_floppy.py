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

"""Files on the console's floppy, and the names they have there."""

from pathlib import Path

import pytest

from beebium.console import floppy


@pytest.mark.parametrize(
    "name, expected",
    [
        ("c.hello", "c.hello"),
        ("hello-c", "c.hello"),
        ("hello-aof", "o.hello"),
        ("hello-rif", "r.hello"),
        ("hello-LIS", "y.hello"),
        ("notes", "$.notes"),
        ("a-b", "$.a-b"),
    ],
)
def test_guest_names(name, expected):
    assert floppy.guest_name(name) == expected


@pytest.mark.parametrize("filename, expected", [("hello.c", "c.hello"), ("NOTES.TXT", "$.NOTES"), ("data", "$.data")])
def test_names_for_host_files(filename, expected):
    assert floppy.guest_name_for(Path("work") / filename) == expected


def test_files_come_back_as_they_were_put_and_replace_their_namesakes(tmp_path):
    filepath = tmp_path / "console.ssd"
    floppy.put(filepath, {"c.hello": b"old\n", "c.other": b"kept\n"})
    floppy.put(filepath, {"c.hello": b"new and longer\n"})
    assert floppy.get(filepath, ["c.hello", "c.other"]) == {"c.hello": b"new and longer\n", "c.other": b"kept\n"}


def test_errors_say_what_is_wrong(tmp_path):
    filepath = tmp_path / "console.ssd"
    with pytest.raises(floppy.FloppyError, match="c.muchtoolong"):
        floppy.put(filepath, {"c.muchtoolong": b""})
    floppy.put(filepath, {"c.hello": b"x"})
    with pytest.raises(floppy.FloppyError, match=r"no r\.hello on the floppy; it holds: c\.hello"):
        floppy.get(filepath, ["r.hello"])
