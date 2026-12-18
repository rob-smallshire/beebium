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
"""Assemble tests/cases.txt with panasm into tests/data/cases.tsv. Run it in any environment that has panasm."""
from pathlib import Path

from panasm.assembler import Assembler

TESTS_DIRPATH = Path(__file__).resolve().parents[1]


def main() -> None:
    rows = ["name\tevidence\tsource\thex\tcount\tbefore\tafter"]
    for line in (TESTS_DIRPATH / "cases.txt").read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, evidence, source, before, after = (cell.strip() for cell in line.split("|"))
        instructions = source.split(";")
        text = ".org H'9000\n" + "\n".join(instructions) + "\n"
        result = Assembler("32016").assemble_text(text)
        assert result and result.image, name
        image = bytes(result.image)
        rows.append("\t".join((name, evidence, source, image.hex(), str(len(instructions)), before, after)))
    (TESTS_DIRPATH / "data/cases.tsv").write_text("\n".join(rows) + "\n")
    print(f"{len(rows) - 1} cases")


if __name__ == "__main__":
    main()
