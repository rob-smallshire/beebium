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

"""What the NS32016 disassembler writes, panasm assembles back to the same bytes.

panasm is not a dependency of the client. To run these tests: uv run --with panasm==0.1.0 pytest tests/ns32016
"""

import random

import pytest

from beebium.client.disassemble_ns32016 import disassemble

from ns32016_disassembly_vectors import Vector, all_vectors, text_of

pytest.importorskip("panasm", reason="panasm is not installed")

from panasm.assembler import Assembler  # noqa: E402

START = 0x100000
LONGEST = 32  # more bytes than any instruction has


def assemble(texts):
    result = Assembler("32016", errata=False).assemble_text("\n".join([f".org H'{START:X}", *texts]))
    assert result is not None, "panasm refused the source"
    return result.image


def check_first_instructions(samples):
    """Assembles the first instruction of each sample, all as one program. Returns how many there were."""
    kept, sources = b"", []
    for sample in samples:
        line = disassemble(sample)[0]
        source = text_of(line)
        if source != "???":
            raw = bytes.fromhex(line[9:].partition("  ")[0])
            kept += raw
            sources.append((source, raw))
    image = assemble(source for source, _ in sources)
    if image != kept:
        at = 0
        for source, raw in sources:
            assert image[at : at + len(raw)] == raw, source
            at += len(raw)
    assert image == kept
    return len(sources)


@pytest.mark.parametrize(
    "vector", [vector for vector in all_vectors() if not vector.is_later], ids=lambda vector: vector.source
)
def test_worked_example(vector: Vector):
    (line,) = disassemble(vector.data, start=START)
    assert assemble([text_of(line)]) == vector.data


def test_every_two_byte_prefix():
    samples = (prefix.to_bytes(2, "little") + bytes(LONGEST) for prefix in range(0x10000))
    assert check_first_instructions(samples) > 40_000


def test_random_bytes():
    """Operands of every size and sign, in every mode."""
    random_bytes = random.Random(32016).randbytes
    assert check_first_instructions(random_bytes(LONGEST) for _ in range(50_000)) > 25_000
