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
"""Write the instruction data in tests/data, from panasm's table, the NS32000 Guide and ns32k-research.

    cd ns32k-probe && uv run python .../tests/tools/generate_instructions.py GUIDE_DIRPATH RESEARCH_DIRPATH

Run it in the probe project's environment, which has panasm. Each file begins with its columns:

    encodings.tsv         the fixed bits of every instruction that an NS32016 system may have
    decoder-vectors.tsv   instructions and what they decode to, as `describe` writes it
    semantics.tsv         the flags that each family may change, and the traps it may cause
    examples.tsv          the Guide's examples that show values before and after
"""
import json
import random
import re
import sys
import tomllib
from pathlib import Path

from panasm import isa
from panasm.assembler import Assembler
from panasm.diagnostics import DiagnosticSink

DATA_DIRPATH = Path(__file__).resolve().parents[1] / "data"
RANDOM_VECTORS = 12         # for each instruction
BASES = ("R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "FP", "SP", "SB", "PC")
INSTRUCTIONS = [ins for ins in isa.all_instructions() if isa.PROCESSOR_SETS["32016"].admits(ins)]


def assemble(text: str) -> bytes | None:
    result = Assembler("32016", sink=DiagnosticSink(muted=True)).assemble_text(".org 0\n" + text + "\n")
    return bytes(result.image) if result and result.image else None


def size_of(ins: isa.Instruction, letter: str) -> int:
    return isa.LENGTHS[ins.choice[letter]] if letter in ins.choice else 0


def general_operands(ins: isa.Instruction) -> list[isa.Operand]:
    """In the order of their extensions: the one whose field is highest comes first."""
    return sorted((op for op in ins.family.operands if op.is_gen), key=lambda op: -ins.fields[op.name][0])


def operand_size(ins: isa.Instruction, op: isa.Operand) -> int:
    return ins.operand_length(op) or size_of(ins, "i") or 4


class Decoder:
    """Takes one instruction apart by panasm's table, independently of Decoder.cpp."""

    def __init__(self, data: bytes):
        self.data, self.at = data, 0

    def constant(self, size: int) -> int:
        piece = self.data[self.at:self.at + size]
        assert len(piece) == size, self.data.hex()
        self.at += size
        return int.from_bytes(piece, "big")

    def displacement(self) -> str:
        first = self.data[self.at]
        size = 1 if first < 0x80 else 2 if first < 0xC0 else 4
        bits = 8 * size - {1: 1, 2: 2, 4: 2}[size]
        value = self.constant(size) & (1 << bits) - 1
        return f"{value - (value >> bits - 1 << bits)}:{size}"

    def operand(self, mode: int, is_float: bool, size: int, index: int | None) -> str:
        if mode >= 28:
            return f"{self.operand(index >> 3, False, size, None)}[R{index & 7}*{1 << (mode & 3)}]"
        if mode < 8:
            return f"{'F' if is_float else 'R'}{mode}"
        if mode < 16:
            return f"{BASES[mode - 8]}+{self.displacement()}"
        if mode < 19:
            return f"({BASES[mode - 8]}+{self.displacement()})+{self.displacement()}"
        if mode == 20:
            return f"#{self.constant(size):X}"
        if mode == 21:
            return f"@{self.displacement()}"
        if mode == 22:
            return f"ext({self.displacement()})+{self.displacement()}"
        if mode == 23:
            return "TOS"
        return f"{BASES[mode - 16]}+{self.displacement()}"

    def describe(self) -> str:
        """Family, integer size, float size, basic length and length, then the operands with their access
        and size, then the other fields."""
        word = int.from_bytes(self.data[:3].ljust(3, b"\0"), "little")
        matches = [ins for ins in INSTRUCTIONS if word & ins.mask == ins.value]
        assert matches, self.data.hex()
        ins = max(matches, key=lambda i: i.mask.bit_count())
        field = {name: word >> lsb & (1 << width) - 1 for name, (lsb, width) in ins.fields.items()}
        self.at = ins.width // 8
        generals = general_operands(ins)
        indexes = [self.constant(1) if field[op.name] >= 28 else None for op in generals]
        basic = self.at
        texts = [f"{op.access_class}.{operand_size(ins, op)}="
                 + self.operand(field[op.name], ins.is_float_operand(op), operand_size(ins, op), index)
                 for op, index in zip(generals, indexes)]
        for op in ins.family.operands:
            if op.kind.startswith("disp"):
                texts.append(f"disp={self.displacement()}")
            elif op.kind.startswith("imm"):
                texts.append(f"constant={self.constant(1)}")
            elif op.kind == "short.options":
                # Our field includes the T bit below these three.
                texts.append(f"field={field[op.name] << 1 | ins.family.mnemonic.endswith('ST')}")
            elif not op.is_gen:
                texts.append(f"field={field[op.name]}")
        if "cond" in ins.choice:
            texts.append(f"field={int(isa.ALL_CONDITIONS[ins.choice['cond']], 2)}")
        sizes = f"{size_of(ins, 'i')} {size_of(ins, 'f')}"
        return " ".join([ins.family.mnemonic, sizes, str(basic), str(self.at), *texts])


def random_encoding(ins: isa.Instruction, rng: random.Random) -> bytes:
    """The instruction with any operands that are defined, followed by more than it needs."""
    word = ins.value
    generals = general_operands(ins)
    modes = {}
    for op in ins.family.operands:
        if not op.is_gen and op.name in ins.fields:
            lsb, width = ins.fields[op.name]
            word |= rng.randrange(1 << width) << lsb
    indexes = []
    for op in generals:
        choices = [m for m in range(32) if m != 19 and (m != 20 or op.access_class == "read")]
        modes[op.name] = mode = rng.choice(choices)
        if ins.is_float_operand(op) and operand_size(ins, op) == 8 and mode < 8:
            modes[op.name] = mode = mode & ~1
        word |= mode << ins.fields[op.name][0]
        if mode >= 28:
            indexes.append(rng.choice([m for m in range(28) if m not in (19, 20)]) << 3 | rng.randrange(8))
    return word.to_bytes(ins.width // 8, "little") + bytes(indexes) + rng.randbytes(32)


def vectors(guide_dirpath: Path, research_dirpath: Path) -> list[tuple]:
    rows, reassembled = [], 0
    sources = []
    for line in (research_dirpath / "docs/spec/test-vectors.tsv").read_text().splitlines():
        if line.startswith("#") or line.startswith("source\t"):
            continue
        cells = line.split("\t")
        if cells[4] != "erratum":
            sources.append((f"ISR {cells[2]}", cells[0], bytes.fromhex(cells[1])))
    examples = json.loads((guide_dirpath / "data/examples.json").read_text())
    sources += [("Guide", source, bytes.fromhex(text)) for source, text in examples.items()]
    for origin, source, data in sources:
        word = int.from_bytes(data[:3].ljust(3, b"\0"), "little")
        if not any(word & ins.mask == ins.value for ins in INSTRUCTIONS):
            rows.append((origin, source, data.hex(), "UND"))       # for a later processor
            continue
        text = Decoder(data).describe()
        assert text.split()[4] == str(len(data)), (source, text)
        rows.append((origin, source, data.hex(), text))
        encoded = assemble(source)
        if encoded is not None:
            assert encoded == data, (source, encoded.hex(), data.hex())
            reassembled += 1
    print(f"{reassembled} of {len(sources)} printed examples reassemble to their bytes; the rest name labels or options")
    rng = random.Random(32016)
    for ins in INSTRUCTIONS:
        for _ in range(RANDOM_VECTORS):
            data = random_encoding(ins, rng)
            text = Decoder(data).describe()
            rows.append(("random", ins.mnemonic, data[:int(text.split()[4])].hex(), text))
    return rows


def semantics(guide_dirpath: Path) -> list[tuple]:
    table = tomllib.loads((guide_dirpath / "data/semantics.toml").read_text())
    rows = []
    for name in dict.fromkeys(ins.family.mnemonic for ins in INSTRUCTIONS):
        row = table[name]
        # OVF belongs to later processors: its phrase says so.
        traps = [t for t, when in row.get("traps", {}).items() if t != "OVF" and "NS32532" not in when]
        rows.append((name, "".join(sorted(row.get("flags", {}))), " ".join(sorted(traps))))
    return rows


EXAMPLE = re.compile(r"^```\{example\} (.+?)\n(.*?)^```$", re.MULTILINE | re.DOTALL)


def examples_with_values(guide_dirpath: Path) -> list[tuple]:
    encodings = json.loads((guide_dirpath / "data/examples.json").read_text())
    rows = []
    for page_filepath in sorted((guide_dirpath / "docs").rglob("*.md")):
        for source, body in EXAMPLE.findall(page_filepath.read_text()):
            if ":values:" not in body:
                continue
            data = bytes.fromhex(encodings[source])
            word = int.from_bytes(data[:3].ljust(3, b"\0"), "little")
            if not any(word & ins.mask == ins.value for ins in INSTRUCTIONS):
                continue                                            # for a later processor
            cells = [[c.strip() for c in line[1:].split("|")] for line in body.splitlines()
                     if line.startswith(":") and line.count("|") == 2]
            states = []
            for column in (1, 2):
                state = []
                for row in cells:
                    value = re.match(r"H'([0-9A-F]+)|(\d+)$", row[column])
                    if value:
                        state.append(f"{row[0]}={value[1] or value[2]}")
                    else:
                        assert row[column] == "any", (source, row)
                states.append("; ".join(state))
            rows.append((page_filepath.stem, source, data.hex(), *states))
    return rows


def write(filename: str, columns: str, rows: list[tuple]) -> None:
    lines = ["\t".join(columns.split()), *("\t".join(map(str, row)) for row in rows)]
    (DATA_DIRPATH / filename).write_text("\n".join(lines) + "\n")
    print(f"{filename}: {len(rows)} rows")


def main() -> None:
    guide_dirpath, research_dirpath = map(Path, sys.argv[1:])
    write("encodings.tsv", "width mask value family size float_size",
          [(ins.width, f"{ins.mask:X}", f"{ins.value:X}", ins.family.mnemonic, size_of(ins, "i"), size_of(ins, "f"))
           for ins in INSTRUCTIONS])
    write("decoder-vectors.tsv", "origin source hex decoded", vectors(guide_dirpath, research_dirpath))
    write("semantics.tsv", "family flags traps", semantics(guide_dirpath))
    write("examples.tsv", "page source hex before after", examples_with_values(guide_dirpath))


if __name__ == "__main__":
    main()
