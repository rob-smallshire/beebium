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
        ("chess-h", "h.chess"),
        ("make-cmd", "e.make"),
        ("prog-bbc", "6.prog"),
        ("notes", "$.notes"),
        ("a-b", "$.a-b"),
    ],
)
def test_guest_names(name, expected):
    assert floppy.guest_name(name) == expected


@pytest.mark.parametrize(
    "filename, expected",
    [("hello.c", "c.hello"), ("chess.h", "h.chess"), ("NOTES.TXT", "t.NOTES"), ("a.out", "$.a"), ("data", "$.data")],
)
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


def test_a_full_floppy_is_a_sentence_and_leaves_the_files_as_they_were(tmp_path):
    filepath = tmp_path / "console.ssd"
    floppy.put(filepath, {"c.hello": b"old", "o.big": bytes(150_000)})
    with pytest.raises(floppy.FloppyError, match="the floppy is full: h.more is 60,000 bytes and .* are free"):
        floppy.put(filepath, {"c.hello": b"new", "h.more": bytes(60_000)})
    assert floppy.get(filepath, ["c.hello"]) == {"c.hello": b"old"}
    assert [f.name for f in tmp_path.iterdir()] == ["console.ssd"]


def test_a_full_catalogue_is_a_sentence(tmp_path):
    with pytest.raises(floppy.FloppyError, match="the floppy is full: it has its 31 files"):
        floppy.put(tmp_path / "console.ssd", {f"$.F{i}": b"x" for i in range(32)})


def test_free_space_in_pieces_is_used(tmp_path):
    filepath = tmp_path / "console.ssd"
    files = {f"$.F{i}": bytes([i]) * 48_000 for i in range(4)}
    floppy.put(filepath, files)
    floppy.remove(filepath, ["$.F0", "$.F2"])
    floppy.put(filepath, {"$.BIG": b"B" * 90_000})
    assert floppy.get(filepath, ["$.BIG", "$.F1", "$.F3"]) == {
        "$.BIG": b"B" * 90_000,
        "$.F1": files["$.F1"],
        "$.F3": files["$.F3"],
    }


def test_remove(tmp_path):
    filepath = tmp_path / "console.ssd"
    floppy.put(filepath, {"c.one": b"1", "c.two": b"2"})
    with pytest.raises(floppy.FloppyError, match=r"no c\.three on the floppy"):
        floppy.remove(filepath, ["c.one", "c.three"])
    floppy.remove(filepath, ["c.one"])
    with pytest.raises(floppy.FloppyError, match=r"it holds: c\.two"):
        floppy.get(filepath, ["c.one"])
