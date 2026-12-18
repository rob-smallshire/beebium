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

"""The worked examples that the NS32016 disassembler's tests share. data/SOURCES.md says where they came from."""

import csv
import json
from dataclasses import dataclass
from pathlib import Path

DATA_DIRPATH = Path(__file__).parent / "data"

# Of processors and coprocessors later than the NS32016, NS32081 and NS32082.
LATER_INSTRUCTIONS = frozenset(
    "BBAND BBFOR BBOR BBSTOD BBXOR BITWT CINV CMACD CMULD DOTF EXTBLT LOGBF MACL MACTD MOVMPD MULWD POLYF SBITPS SBITS "
    "SCALBF SQRTL TBITS".split()
)


@dataclass(frozen=True)
class Vector:
    source: str
    data: bytes

    @property
    def is_later(self) -> bool:
        return self.source.split()[0] in LATER_INSTRUCTIONS


def manual_vectors() -> list[Vector]:
    with open(DATA_DIRPATH / "ns32000-test-vectors.tsv", encoding="utf-8", newline="") as file:
        rows = csv.DictReader(
            (line for line in file if not line.startswith("#")), delimiter="\t", quoting=csv.QUOTE_NONE
        )
        return [Vector(row["source"], bytes.fromhex(row["hex"])) for row in rows if row["status"] != "erratum"]


def guide_vectors() -> list[Vector]:
    examples = json.loads((DATA_DIRPATH / "ns32000-examples.json").read_text(encoding="utf-8"))
    return [Vector(source, bytes.fromhex(data)) for source, data in examples.items()]


def text_of(line: str) -> str:
    """The instruction in a line of disassembly, without its address and bytes."""
    _, _, rest = line.partition(": ")
    return rest.partition("  ")[2].lstrip()


def all_vectors() -> list[Vector]:
    return manual_vectors() + guide_vectors()
