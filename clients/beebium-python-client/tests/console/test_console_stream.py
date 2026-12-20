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

"""Text from a stream of VDU codes."""

import pytest

from beebium.console.stream import VduText


def _text(data: bytes) -> str:
    text = VduText()
    text.feed(data)
    return text.text


@pytest.mark.parametrize(
    "data, expected",
    [
        (b"one\n\rtwo\n\r>", "one\ntwo\n>"),  # the MOS
        (b"one\r\ntwo\r\n-> ", "one\ntwo\n-> "),  # Panos
        (b"one\r\n\n\rtwo", "one\n\ntwo"),
        (b"first\rsecond", "first\nsecond"),
        (b"PRIMT\x7f\x7fNT", "PRINT"),
        (b"\x07bell\x07", "bell"),
        (b"old\x0cnew", "old\nnew"),
        (b"\x0cnew", "new"),
        (b"there\x1f\x41\x42here", "there\nhere"),  # a cursor movement to 65, 66
        (b"\x17\x41\x42\x43\x44\x45\x46\x47\x48\x49X", "X"),  # VDU 23 takes nine bytes
        (b"\x13\x01\x41\x00\x00\x00X", "X"),
        (b"*PANOS\n\r\x16\x03-> ", "*PANOS\n-> "),
    ],
)
def test_text(data, expected):
    assert _text(data) == expected


def test_a_stream_gives_the_same_text_however_it_is_divided():
    data = b"*PANOS\n\r\x16\x03Panos\r\n\x1f\x41\x42-> \x13\x01\x41\x00\x00\x00x"
    whole, divided = VduText(), VduText()
    whole.feed(data)
    for code in data:
        divided.feed(bytes([code]))
    assert divided.text == whole.text


@pytest.mark.parametrize(
    "data, expected", [(b"x\r\n-> ", "->"), (b"x\r\n$ ", "$"), (b"x ->", "x ->"), (b"->\r", ""), (b"-> x\r\n", "")]
)
def test_the_last_line(data, expected):
    text = VduText()
    text.feed(data)
    assert text.last_line == expected
