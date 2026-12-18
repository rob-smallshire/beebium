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

"""NS32016 disassembler, with the NS32081 FPU and NS32082 MMU instructions.

The instructions come from National's encodings, as the table in
``data/ns32000-instructions.tsv`` gives them. The syntax is National's, as the panasm assembler
accepts it, so a disassembly can be assembled again to the same bytes.

Usage::

    from beebium.client.disassemble_ns32016 import disassemble

    for line in disassemble(data, start=0xF00000):
        print(line)

What the bytes hold is not always what an assembler would choose, or has a way to write:

- A displacement longer than its value needs has a length attribute: ``4:D(FP)``.
- A program-relative operand is written as the encoding holds it, ``*+10``, and so is a negative
  absolute address, ``@-12``. The address that it reaches follows in a comment.
- An encoding that means something to the processor, but that has no syntax (an immediate as a
  destination, say), is written as ``.byte``, with its meaning in a comment.
- Anything else is ``???``, one byte at a time. That includes the instructions of later processors,
  and three things that a real NS32016 was seen to run though National leaves them undefined: ADDR
  of a byte or a word, the length code 10 in formats 6 and 7, and an index on an index.
"""

from __future__ import annotations

import re
import struct
from collections.abc import Iterator
from dataclasses import dataclass
from functools import cache
from importlib import resources
from itertools import product

_INTEGER_CODES = {"B": 0b00, "W": 0b01, "D": 0b11}
_FLOAT_CODES = {"F": 1, "L": 0}
# The last two are the datasheets' names for codes that the ISR leaves out.
_CONDITIONS = ("EQ", "NE", "CS", "CC", "HI", "LS", "GT", "LE", "FS", "FC", "LO", "HS", "LT", "GE", "UT", "UF")
_SIZES = {"B": 1, "W": 2, "D": 4, "F": 4, "L": 8}
_SIZE_LETTERS = {1: "B", 2: "W", 4: "D"}

_PROCESSOR_REGISTERS = {
    0b0000: "UPSR", 0b1000: "FP", 0b1001: "SP", 0b1010: "SB", 0b1101: "PSR", 0b1110: "INTBASE", 0b1111: "MOD",
}  # fmt: skip
_MMU_REGISTERS = {
    0b0000: "BPR0", 0b0001: "BPR1", 0b0100: "PF0", 0b0101: "PF1", 0b1000: "SC",
    0b1010: "MSR", 0b1011: "BCNT", 0b1100: "PTB0", 0b1101: "PTB1", 0b1111: "EIA",
}  # fmt: skip

_CONFIGURATION_BITS = {"I": 1, "M": 4, "F": 2, "C": 8}  # in the order that the ISR lists them
# These work on bits, so their immediates are shown in hexadecimal.
_LOGICAL = re.compile("(AND|OR|XOR|BIC|BICPSR|BISPSR)[BWD]")

_MEMORY_BASES = ("FP", "SP", "SB", "PC")
_SCALES = "BWDQ"
_ADDRESS_MASK = 0xFFFFFF  # the NS32016 has 24 address lines

# panasm has no constant below this: a displacement may not start with the byte E0 (ISR 4-12).
_LOWEST_DISPLACEMENT = -(1 << 29) + (1 << 24)

# The widest of the byte column. Longer instructions push the text to the right.
_BYTES_WIDTH = 8 * 3 - 1


class _UndefinedError(Exception):
    """The bytes are no instruction."""


class _TruncatedError(Exception):
    """The instruction runs past the end of the bytes."""


@dataclass(frozen=True)
class _Operand:
    name: str
    kind: str  # gen, reg, quick, short.procreg, disp.pc, ...
    access: str  # of a gen operand: read, write, rmw, addr or regaddr
    length: int  # of a gen operand, in bytes
    is_float: bool


@dataclass(frozen=True)
class _Instruction:
    mnemonic: str
    element_size: int  # what the suffix i stands for, in bytes, or 0
    width: int  # in bytes
    value: int  # of the fixed bits
    mask: int
    fields: dict[str, tuple[int, int]]  # name: (lowest bit, width)
    operands: tuple[_Operand, ...]


def _rows() -> Iterator[dict[str, str]]:
    table = resources.files("beebium.client").joinpath("data", "ns32000-instructions.tsv").read_text(encoding="utf-8")
    lines = [line.split("\t") for line in table.splitlines() if line and not line.startswith("#")]
    for columns in lines[1:]:
        yield dict(zip(lines[0], columns, strict=True))


def _suffix_choices(text: str, format_number: str) -> dict[str, list[str]]:
    choices: dict[str, list[str]] = {}
    for item in text.split():
        if item == "cond":
            # Format 0 with the condition UT is BR, which has a row of its own.
            choices["cond"] = [name for name in _CONDITIONS if format_number != "0" or name != "UT"]
        elif item != "-":
            key, _, values = item.partition("=")
            choices[key] = list(values)
    return choices


def _operand(text: str, choice: dict[str, str]) -> _Operand:
    name, kind, *rest = text.split(":")
    access, _, length = rest[0].partition(".") if rest else ("", "", "")
    if length in ("i", "2i"):
        size = _SIZES[choice["i"]] * (2 if length == "2i" else 1)
    elif length == "f":
        size = _SIZES[choice["f"]]
    else:
        # The table gives an address no length. It matters only for an immediate, which the
        # processor takes at the instruction's length (MEASURED: ns32k-probe's PROBE6).
        size = _SIZES[length or choice.get("i", "D")]
    return _Operand(name, kind, access, size, length in ("f", "F", "L"))


def _expand(row: dict[str, str]) -> Iterator[_Instruction]:
    """The instructions that a row stands for: ADDi is ADDB, ADDW and ADDD."""
    choices = _suffix_choices(row["suffixes"], row["format"])
    encoding = [token.partition(":") for token in row["encoding"].split()]
    width = sum(int(size) if size else len(token) for token, _, size in encoding)
    for values in product(*choices.values()):
        choice = dict(zip(choices, values, strict=True))
        mnemonic = row["mnemonic"]
        if "cond" in choice:
            mnemonic = mnemonic.replace("cond", choice["cond"])
        for suffix in ("i", "f"):
            mnemonic = mnemonic.replace(suffix, choice.get(suffix, suffix))

        value = mask = 0
        fields = {}
        lowest = width
        for token, _, size in encoding:
            bits = int(size) if size else len(token)
            lowest -= bits
            if not size:
                fixed = int(token, 2)
            elif token == "i":
                fixed = _INTEGER_CODES[choice["i"]]
            elif token == "f":
                fixed = _FLOAT_CODES[choice["f"]]
            elif token == "cond":
                fixed = _CONDITIONS.index(choice["cond"])
            else:
                fields[token] = (lowest, bits)
                continue
            value |= fixed << lowest
            mask |= ((1 << bits) - 1) << lowest
        yield _Instruction(
            mnemonic,
            _SIZES[choice["i"]] if "i" in choice else 0,
            width // 8,
            value,
            mask,
            fields,
            tuple(_operand(text, choice) for text in row["operands"].split(",") if text),
        )


@cache
def _instructions_by_first_byte() -> tuple[tuple[_Instruction, ...], ...]:
    instructions = [instruction for row in _rows() if row["since"] == "32016" for instruction in _expand(row)]
    return tuple(
        tuple(each for each in instructions if (first ^ each.value) & each.mask & 0xFF == 0) for first in range(256)
    )


def _number(value: int) -> str:
    """A number that is a quantity when it is small and more likely a pattern when it is not."""
    return str(value) if -256 < value < 256 else f"H'{value & 0xFFFFFFFF:X}"


def _float(bits: bytes) -> str:
    """The shortest decimal that gives these bits, or the bits themselves if none does."""
    layout = ">f" if len(bits) == 4 else ">d"
    (value,) = struct.unpack(layout, bits)
    for digits in range(1, 10 if len(bits) == 4 else 18):
        text = f"{value:.{digits}G}"
        try:
            found = struct.pack(layout, float(text)) == bits
        except OverflowError:
            continue
        # Minus zero, an infinity and a NaN have no decimal form.
        if found and value - value == 0 and (value or bits[0] == 0):
            mantissa, exponent, power = text.partition("E")
            return (mantissa if "." in mantissa else f"{mantissa}.0") + exponent + power
    return f"{'F' if len(bits) == 4 else 'L'}'{bits.hex().upper()}"


class _Decoder:
    """Decodes one instruction, and writes it out."""

    def __init__(self, data: bytes, offset: int, end: int, address: int) -> None:
        self._data = data
        self._start = offset
        self._at = offset
        self._end = end
        self._address = address
        self._is_logical = False
        self._has_syntax = True
        self._targets: list[int] = []

    def decode(self) -> tuple[str, int]:
        """The instruction's text, and its length in bytes."""
        instruction, word = self._find()
        self._is_logical = _LOGICAL.fullmatch(instruction.mnemonic) is not None
        fields = {name: word >> low & ((1 << width) - 1) for name, (low, width) in instruction.fields.items()}

        # The operand in the higher bits has its index byte and its extensions first (ISR 4-14).
        general = sorted(
            (operand for operand in instruction.operands if operand.kind == "gen"),
            key=lambda operand: -instruction.fields[operand.name][0],
        )
        index_bytes = {each.name: self._take(1)[0] for each in general if fields[each.name] >= 0b11100}
        texts = {each.name: self._general(each, fields[each.name], index_bytes.get(each.name)) for each in general}

        operands = []
        for operand in instruction.operands:
            if operand.kind == "gen":
                operands.append(texts[operand.name])
            else:
                operands.extend(self._other(operand, fields.get(operand.name, 0), instruction))

        text = f"{instruction.mnemonic} {', '.join(operands)}".rstrip()
        comments = [f"H'{target:06X}" for target in self._targets]
        length = self._at - self._start
        if not self._has_syntax:
            raw = ", ".join(f"H'{byte:02X}" for byte in self._data[self._start : self._at])
            comments.insert(0, text)
            text = f".byte {raw}"
        return f"{text}  ; {', '.join(comments)}" if comments else text, length

    def _find(self) -> tuple[_Instruction, int]:
        candidates = _instructions_by_first_byte()[self._data[self._at]]
        if not candidates:
            raise _UndefinedError
        # All the instructions that share a first byte have the same width.
        word = int.from_bytes(self._take(candidates[0].width), "little")
        for instruction in candidates:
            if word & instruction.mask == instruction.value:
                return instruction, word
        raise _UndefinedError

    def _take(self, count: int) -> bytes:
        taken = self._data[self._at : min(self._at + count, self._end)]
        if len(taken) < count:
            raise _TruncatedError
        self._at += count
        return taken

    def _displacement(self) -> tuple[int, str]:
        """A displacement, and the length attribute that keeps it as long as it is."""
        first = self._take(1)[0]
        size = 1 if first < 0x80 else 2 if first < 0xC0 else 4
        raw = first
        for byte in self._take(size - 1):
            raw = raw << 8 | byte
        width = {1: 7, 2: 14, 4: 30}[size]
        raw &= (1 << width) - 1
        value = raw - (1 << width) if raw >> (width - 1) else raw
        if value < _LOWEST_DISPLACEMENT:
            self._has_syntax = False
        shortest = 1 if -64 <= value < 64 else 2 if -8192 <= value < 8192 else 4
        return value, "" if size == shortest else f":{_SIZE_LETTERS[size]}"

    def _offset(self) -> str:
        value, attribute = self._displacement()
        return f"{value}{attribute}"

    def _program_relative(self) -> str:
        value, attribute = self._displacement()
        self._targets.append((self._address + value) & _ADDRESS_MASK)
        return f"*{value:+d}{attribute}"

    def _general(self, operand: _Operand, mode: int, index_byte: int | None) -> str:
        if index_byte is None:
            return self._unindexed(operand, mode, is_base=False)
        mode_of_base = index_byte >> 3
        if mode_of_base >= 0b11100:  # an index on an index
            raise _UndefinedError
        return f"{self._unindexed(operand, mode_of_base, is_base=True)}[R{index_byte & 7}:{_SCALES[mode & 3]}]"

    def _unindexed(self, operand: _Operand, mode: int, is_base: bool) -> str:
        if mode < 0b01000:
            # The base of an index is an address, whatever the operand is.
            is_float = operand.is_float and not is_base
            if is_float and operand.length == 8 and mode & 1:
                self._has_syntax = False  # an NS32081's long operand has an even register
            return f"{'F' if is_float else 'R'}{mode}"
        if mode < 0b10000:
            return f"{self._offset()}(R{mode & 7})"
        if mode < 0b10100:
            base = _MEMORY_BASES[mode & 3]
            if base == "PC":
                self._has_syntax = False  # reserved, but it works as the others do (MEASURED: PROBE6)
            inner = self._offset()
            return f"{self._offset()}({inner}({base}))"
        if mode == 0b10100:
            if is_base or operand.access != "read":
                self._has_syntax = False
            constant = self._take(operand.length)
            if operand.is_float:
                return _float(constant)
            if self._is_logical:
                value = int.from_bytes(constant, "big")
                return str(value) if value < 10 else f"H'{value:X}"
            return _number(int.from_bytes(constant, "big", signed=True))
        if mode == 0b10101:
            value, attribute = self._displacement()
            if value < 0:
                self._targets.append(value & _ADDRESS_MASK)
            return f"@{value if value < 0 else f"H'{value:X}"}{attribute}"
        if mode == 0b10110:
            link = self._offset()
            value, attribute = self._displacement()
            return f"EXT({link}){value:+d}{attribute}"
        if mode == 0b10111:
            return "TOS"
        if mode == 0b11011:
            return self._program_relative()
        return f"{self._offset()}({_MEMORY_BASES[mode & 3]})"

    def _other(self, operand: _Operand, field: int, instruction: _Instruction) -> list[str]:
        """An operand that is a field of the instruction, or that follows it."""
        match operand.kind:
            case "reg":
                return [f"R{field}"]
            case "quick":
                return [str(field - 16 if field & 8 else field)]
            case "short.procreg":
                return [self._named(_PROCESSOR_REGISTERS, field)]
            case "short.mmureg":
                return [self._named(_MMU_REGISTERS, field)]
            case "short.cfglist":
                return [f"[{', '.join(name for name, bit in _CONFIGURATION_BITS.items() if field & bit)}]"]
            case "short.options":
                options = ["B"] if field & 1 else []
                match field >> 1:
                    case 0b01:
                        options.append("W")
                    case 0b11:
                        options.append("U")
                    case 0b10:
                        self._has_syntax = False
                        options.append("option 2")
                return options
            case "disp":
                value, attribute = self._displacement()
                if instruction.mnemonic[:3] in ("EXT", "INS") and not 1 <= value <= 32:
                    self._has_syntax = False
                return [f"{value}{attribute}"]
            case "disp.pc":
                return [self._program_relative()]
            case "disp.cxp":
                link = self._offset()
                if ":" in link:
                    self._has_syntax = False  # panasm ignores a length attribute here
                return [f"EXT({link})"]
            case "disp.movm":
                # The length less one element, in bytes.
                value, attribute = self._displacement()
                if value < 0 or value % instruction.element_size:
                    self._has_syntax = False
                    return [f"{value + instruction.element_size} bytes"]
                return [f"{value // instruction.element_size + 1}{attribute}"]
            case "imm.reglist.save" | "imm.reglist.restore":
                bits = self._take(1)[0]
                # RESTORE and EXIT have R0 in the highest bit, and SAVE and ENTER in the lowest.
                highest_first = operand.kind.endswith("restore")
                registers = [n for n in range(8) if bits >> (7 - n if highest_first else n) & 1]
                return [f"[{', '.join(f'R{n}' for n in registers)}]"]
            case "imm.offlen":
                both = self._take(1)[0]
                return [str(both >> 5), str((both & 0b11111) + 1)]
        raise AssertionError(operand.kind)

    def _named(self, names: dict[int, str], field: int) -> str:
        if field not in names:
            self._has_syntax = False
        return names.get(field, f"register {field}")


def disassemble(data: bytes | list[int], start: int = 0, length: int | None = None) -> list[str]:
    """Disassemble NS32016 machine code.

    Args:
        data: Raw bytes to disassemble.
        start: Address of the first byte in *data*.
        length: Number of bytes to disassemble (default: all of *data*).

    Returns:
        List of formatted disassembly lines, e.g.
        ``"$F00000: 03 D6 04 7C              ADDD 4(SB), -4(FP)"``. An instruction that the
        bytes end in the middle of is left out.
    """
    if not isinstance(data, (bytes, bytearray)):
        data = bytes(data)
    end = len(data) if length is None else min(length, len(data))

    lines: list[str] = []
    offset = 0
    while offset < end:
        address = start + offset
        try:
            text, size = _Decoder(data, offset, end, address).decode()
        except _TruncatedError:
            break
        except _UndefinedError:
            text, size = "???", 1
        raw = data[offset : offset + size].hex(" ").upper()
        lines.append(f"${address:06X}: {raw:<{_BYTES_WIDTH}s}  {text}")
        offset += size
    return lines
