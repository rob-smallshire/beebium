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

"""Tests for the NS32016 disassembler, against National's worked examples and the edges of the encoding."""

import pytest

from beebium.client import disassemble as disassemble_6502
from beebium.client.disassemble_ns32016 import disassemble

from ns32016_disassembly_vectors import Vector, all_vectors, guide_vectors, manual_vectors, text_of

START = 0x1000

# The examples that the disassembler writes in another way that means the same.
OTHER_SPELLINGS = {
    "ACBB -1, R0, LOOP": "ACBB -1, R0, *-3",
    "BLO LOOP": "BLO *-154",
    "BR ERROR": "BR *-154",
    "BSR CALC": "BSR *+16",
    "CXP OUTSIDE": "CXP EXT(0)",
    "LXPD EXT(3), TOS": "ADDR EXT(3)+0, TOS",
    "BICPSRB B'10100010": "BICPSRB H'A2",
    "BISPSRB B'10100010": "BISPSRB H'A2",
    "SUBPD H'99, R1": "SUBPD 153, R1",
    "ADDR @1000, R0": "ADDR @H'3E8, R0",
    "ANDD H'0000FFFF, R0": "ANDD H'FFFF, R0",
    "TBITD R2, @0": "TBITD R2, @H'0",
}


def texts(data, start=START):
    """The instructions, without their addresses and bytes."""
    return [text_of(line) for line in disassemble(data, start=start)]


def code(text):
    return bytes.fromhex(text)


def without_comment(text):
    return text.partition("  ;")[0]


def test_vectors_are_all_there():
    assert len(manual_vectors()) == 143
    assert len(guide_vectors()) == 237
    assert sum(vector.is_later for vector in all_vectors()) == 32


@pytest.mark.parametrize("vector", all_vectors(), ids=lambda vector: vector.source)
def test_worked_example(vector: Vector):
    found = texts(vector.data)
    if vector.is_later:
        assert found[0] == "???"
        return
    assert len(found) == 1
    assert without_comment(found[0]) == OTHER_SPELLINGS.get(vector.source, vector.source)


def test_line_has_address_bytes_and_text():
    assert disassemble(code("03 D6 04 7C A2"), start=0xF00012) == [
        "$F00012: 03 D6 04 7C              ADDD 4(SB), -4(FP)",
        "$F00016: A2                       NOP",
    ]


def test_length_limits_the_bytes_and_lists_are_accepted():
    assert len(disassemble([0xA2] * 8, length=3)) == 3


@pytest.mark.parametrize("size", range(1, 4))
def test_truncated_instruction_is_left_out(size):
    whole = code("A2 03 D6 04 7C")
    assert texts(whole[: 1 + size]) == ["NOP"]


def test_empty():
    assert disassemble(b"") == []


@pytest.mark.parametrize(
    "data, expected",
    [
        ("57 C0 04", ["MOVD 4(FP), R1"]),
        ("57 C0 80 04", ["MOVD 4:W(FP), R1"]),
        ("57 C0 C0 00 00 04", ["MOVD 4:D(FP), R1"]),
        ("57 C0 BF FC", ["MOVD -4:W(FP), R1"]),
        ("EA 80 05", ["BR *+5:W  ; H'001005"]),
        ("22 80 05", [".byte H'22, H'80, H'05  ; CXP EXT(5:W)"]),
    ],
)
def test_displacement_longer_than_it_needs_to_be(data, expected):
    assert texts(code(data)) == expected


def test_targets_wrap_at_24_bits():
    assert texts(code("EA 10"), start=0xFFFFF8) == ["BR *+16  ; H'000008"]
    assert texts(code("EA 70"), start=0x000004) == ["BR *-16  ; H'FFFFF4"]


def test_negative_absolute_address_shows_where_it_is():
    assert texts(code("1C A8 74")) == ["CMPQB 0, @-12  ; H'FFFFF4"]


@pytest.mark.parametrize(
    "data, expected",
    [
        ("BE 05 A0 3F C0 00 00", "MOVF 1.5, F0"),
        ("BE 05 A0 3D CC CC CD", "MOVF 0.1, F0"),
        ("BE 05 A0 80 00 00 00", "MOVF F'80000000, F0"),
        ("BE 05 A0 7F 80 00 00", "MOVF F'7F800000, F0"),
        ("BE 05 A0 7F 7F FF FF", "MOVF 3.4028235E+38, F0"),
        ("BE 04 A0 3F F0 00 00 00 00 00 00", "MOVL 1.0, F0"),
        ("BE 04 A0 7F F8 00 00 00 00 00 00", "MOVL L'7FF8000000000000, F0"),
    ],
)
def test_floating_point_immediate(data, expected):
    assert texts(code(data)) == [expected]


@pytest.mark.parametrize(
    "data, meaning",
    [
        ("14 05 07", "MOVB R0, 7"),  # an immediate as a destination
        ("BE 04 08", "MOVL F1, F0"),  # a long operand in an odd register
        ("CE 01 00 05", "MOVMW R0, R0, 7 bytes"),  # not a whole number of words
        ("2E 00 00 21", "EXTB R0, R0, R0, 33"),
        ("17 98 04 08", "MOVD 8(4(PC)), R0"),  # the reserved mode 10011
        ("2F 01", "SPRD register 2, R0"),
    ],
)
def test_encoding_without_syntax_is_written_as_bytes(data, meaning):
    data = code(data)
    raw = ", ".join(f"H'{byte:02X}" for byte in data)
    assert texts(data) == [f".byte {raw}  ; {meaning}"]


def test_index_on_an_index_is_undefined():
    assert texts(code("17 E0 E0 00"))[0] == "???"


def test_every_two_byte_prefix():
    """Anything at all can be disassembled, and each line accounts for its bytes."""
    tail = bytes(30)
    undefined = 0
    for prefix in range(0x10000):
        data = prefix.to_bytes(2, "little") + tail
        lines = disassemble(data)
        assert lines[0].startswith("$000000: ")
        undefined += lines[0].endswith("???")
    print(f"{undefined} of 65536 are undefined")
    assert 0 < undefined < 0x10000


def test_disassembler_is_chosen_by_family():
    assert disassemble_6502.disassembler_for("ns32016") is disassemble
    assert disassemble_6502.disassembler_for("6502") is disassemble_6502.disassemble
    with pytest.raises(ValueError, match="No disassembler for the CPU family 'arm1'"):
        disassemble_6502.disassembler_for("arm1")
