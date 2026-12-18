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
"""Assemble tests/cases.txt and tests/programs.txt with panasm into tests/data. Run it in any environment that
has panasm."""
from pathlib import Path

from panasm.assembler import Assembler

TESTS_DIRPATH = Path(__file__).resolve().parents[1]


def records(filename: str) -> list[list[str]]:
    lines = (TESTS_DIRPATH / filename).read_text().splitlines()
    return [[cell.strip() for cell in line.split("|")] for line in lines if line.strip() and not line.startswith("#")]


def assemble(source: str) -> str:
    result = Assembler("32016").assemble_text(".org H'9000\n" + "\n".join(source.split(";")) + "\n")
    assert result and result.image, source
    return bytes(result.image).hex()


def write(filename: str, columns: str, rows: list[tuple[str, ...]]) -> None:
    lines = ["\t".join(columns.split()), *("\t".join(row) for row in rows)]
    (TESTS_DIRPATH / "data" / filename).write_text("\n".join(lines) + "\n")
    print(f"{filename}: {len(rows)}")


def main() -> None:
    write("cases.tsv", "name evidence source hex count before after",
          [(name, evidence, source, assemble(source), str(len(source.split(";"))), before, after)
           for name, evidence, source, before, after in records("cases.txt")])
    write("programs.tsv", "name source hex",
          [(name, source, assemble(source)) for name, source in records("programs.txt")])


if __name__ == "__main__":
    main()
