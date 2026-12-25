#!/usr/bin/env python3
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

"""Check the library's sidecar manifests (#321), as docs/library-manifest.md
"What CI checks" lists, or render them as one review table for the curator.

    python tools/library/validate_sidecars.py            # check; exit 1 on a fault
    python tools/library/validate_sidecars.py --review   # the Markdown review table
    python tools/library/validate_sidecars.py --require-rom-sidecars  # every ROM described

Every sidecar in a library directory (the built-in library's, a plugin's, and
each preset's own under discs/preset-libraries/<preset id>/) is checked: it
parses; `schema` is 1; `kind` is the directory's; `filename` is the stem plus
an extension the kind takes, and the payload exists in the directory; `sha1`
is the payload's; a ROM set's `parts`, in place of those two, name the stem,
a dot and the part numbers 1, 2, ... in order, and each part exists and
hashes; the required fields are present and non-empty; `models` holds only known model ids, is never an empty list,
and is present for a ROM; no key is one the schema does not have;
`requires` and `provides` hold only the keys and values the kind takes;
a ROM's `palprom` block holds a window, triggers the image's banks can
meet and an image of whole banks; `source` and `licence` name no private
path or host. A payload without a
sidecar is not a fault: the count of them in each directory is printed, as is
the matrix of models against the ROMs each is offered. With
--require-rom-sidecars, a ROM in roms/ or a plugin's roms/ without a sidecar
is a fault, unless it is firmware the plugin's manifest.json names in its
`roms`; a set's parts are described by the set's sidecar.

The script reads the source tree, standard library only, so it runs before
anything is built. Run it from anywhere; --root names another tree.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]

FLOPPY = "floppy-disc"
TAPE = "tape"
ROM = "rom"

EXTENSIONS = {
    FLOPPY: {".ssd", ".dsd", ".adf", ".adl", ".adm", ".ads", ".hfe"},
    TAPE: {".uef", ".csw", ".wav"},
    ROM: {".rom"},
}

# Every key a sidecar may have (docs/library-manifest.md, "Fields").
KEYS = {"schema", "kind", "filename", "sha1", "parts", "title", "publisher", "version", "date",
        "description", "keywords", "source", "licence", "requires", "provides", "models", "notes",
        "pointers", "palprom"}
REQUIRED_FIELDS = ("kind", "filename", "sha1", "title", "publisher", "description",
                   "source", "licence")
# The fields a ROM set's `parts` stand in for.
PAYLOAD_FIELDS = ("filename", "sha1")

COMMON_REQUIRES = {"extension", "rom", "econet", "coprocessor_family"}
REQUIRES_BY_KIND = {
    FLOPPY: COMMON_REQUIRES | {"recording", "filing_system"},
    TAPE: COMMON_REQUIRES,
    ROM: COMMON_REQUIRES | {"socket", "fdc_chip", "mos"},
}
ENUMERATED_VALUES = {
    "recording": {"fm", "mfm"},
    "filing_system": {"dfs", "adfs"},
    "socket": {"mos", "sideways", "phrom", "cartridge"},
    "fdc_chip": {"8271", "WD1770"},
    # The CPU families the coprocessor plugins' descriptors name.
    "coprocessor_family": {"6502", "arm1", "ns32016"},
}
POINTER_KEYS = {"x", "y", "gain", "units", "ranges", "address_space", "notes", "program"}
POINTER_UNITS = {"graphics", "pixels"}
ADDRESS_SPACES = {"main", "shadow"} | {f"sideways:{slot}" for slot in range(16)}
PROVIDES = {"filing_system": {"dfs", "adfs"}}
# A PALPROM's block (docs/library-manifest.md, "PALPROM ROMs"): each window's
# bank size, and the keys a block and a trigger take.
PALPROM_WINDOWS = {"16k": 16384, "upper-8k": 8192}
PALPROM_KEYS = {"window", "triggers"}
PALPROM_TRIGGER_KEYS = {"mask", "match", "bank", "when_bank"}
PALPROM_MAX_SIZE = 128 * 1024

# A private location: a home directory, a Windows user profile, a file URL, or
# a host on a local network.
PRIVATE_PATTERN = re.compile(
    r"(/Users/|/home/|[A-Za-z]:\\\\|\\\\Users\\\\|~/|file://|\b[\w-]+\.(local|lan|internal)\b)")


@dataclass
class Directory:
    """A library directory, relative to the root, and the kind it holds
    (None for a plugin's directory, which may hold any)."""

    relpath: str
    kind: str | None


@dataclass
class Sidecar:
    path: Path
    directory: Directory
    data: dict
    kind: str


@dataclass
class Report:
    faults: list[str] = field(default_factory=list)
    sidecars: list[Sidecar] = field(default_factory=list)
    undescribed: dict[str, int] = field(default_factory=dict)

    def fault(self, path: Path, root: Path, message: str) -> None:
        self.faults.append(f"{path.relative_to(root).as_posix()}: {message}")


def library_directories(root: Path) -> Iterator[Directory]:
    yield Directory("discs/library", FLOPPY)
    yield Directory("tapes/library", TAPE)
    yield Directory("roms", ROM)
    # A preset's own library, built into the preset it is named after; it
    # may hold any kind.
    preset_libraries = root / "discs" / "preset-libraries"
    if preset_libraries.is_dir():
        for preset in sorted(p for p in preset_libraries.iterdir() if p.is_dir()):
            yield Directory(f"discs/preset-libraries/{preset.name}", None)
    extensions = root / "src" / "extensions"
    if extensions.is_dir():
        for plugin in sorted(p for p in extensions.iterdir() if p.is_dir()):
            yield Directory(f"src/extensions/{plugin.name}/roms", ROM)
            yield Directory(f"src/extensions/{plugin.name}/library", None)


def known_model_ids(root: Path) -> set[str]:
    """The model ids MachineModels.hpp defines: the first string of each
    MachineModel."""
    header = (root / "src" / "core" / "include" / "beebium" / "MachineModels.hpp").read_text()
    return set(re.findall(r"MachineModel\s+k\w+\s*\{\s*\"([a-z0-9-]+)\"", header))


def plugin_firmware_filenames(plugin_dirpath: Path) -> set[str]:
    """The firmware a plugin's manifest.json names in its `roms`: the
    plugin's own, loaded by the plugin, not library items. Empty for a
    directory with no plugin manifest (the server's roms/)."""
    try:
        manifest = json.loads((plugin_dirpath / "manifest.json").read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError):
        return set()
    roms = manifest.get("roms") if isinstance(manifest, dict) else None
    if not isinstance(roms, list):
        return set()
    return {r["filename"] for r in roms if isinstance(r, dict) and isinstance(r.get("filename"), str)}


def payloads(dirpath: Path) -> dict[str, bytes | None]:
    """Every payload in `dirpath` by file name, each read when asked."""
    return {path.name: None for path in sorted(dirpath.iterdir())
            if path.is_file() and path.suffix != ".json"}


def check_requires(sidecar: Sidecar, root: Path, report: Report) -> None:
    requires = sidecar.data.get("requires")
    if not isinstance(requires, dict):
        report.fault(sidecar.path, root, "'requires' is missing or not an object")
        return
    allowed = REQUIRES_BY_KIND[sidecar.kind]
    for key, value in requires.items():
        if key not in allowed:
            report.fault(sidecar.path, root, f"requires.{key} is not a key a {sidecar.kind} takes")
        elif key in ENUMERATED_VALUES and value not in ENUMERATED_VALUES[key]:
            report.fault(sidecar.path, root, f"requires.{key} is {value!r}, not one of "
                         + ", ".join(sorted(ENUMERATED_VALUES[key])))
        elif key == "econet" and value is not True:
            report.fault(sidecar.path, root, "requires.econet is not true")
        elif key in ("extension", "rom"):
            names = [value] if isinstance(value, str) else value
            if not isinstance(names, list) or not names or \
                    not all(isinstance(n, str) and n for n in names):
                report.fault(sidecar.path, root, f"requires.{key} is not a name or a list of names")
        elif key == "mos" and (not isinstance(value, str) or not value):
            report.fault(sidecar.path, root, "requires.mos is not a MOS ROM id")
    if sidecar.kind == ROM and "socket" not in requires:
        report.fault(sidecar.path, root, "requires.socket is missing, which a rom must give")


def check_provides(sidecar: Sidecar, root: Path, report: Report) -> None:
    if "provides" not in sidecar.data:
        return
    provides = sidecar.data["provides"]
    if sidecar.kind != ROM:
        report.fault(sidecar.path, root, "'provides' is given, which only a rom takes")
        return
    if not isinstance(provides, dict):
        report.fault(sidecar.path, root, "'provides' is not an object")
        return
    for key, value in provides.items():
        if key not in PROVIDES:
            report.fault(sidecar.path, root, f"provides.{key} is not a key a rom takes")
        elif value not in PROVIDES[key]:
            report.fault(sidecar.path, root, f"provides.{key} is {value!r}, not one of "
                         + ", ".join(sorted(PROVIDES[key])))


def is_whole(value) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def check_pointers(sidecar: Sidecar, root: Path, report: Report) -> None:
    """The server's rules, in LibraryLoader.hpp: `pointers` is a list of one
    or more, each as parse_pointer() takes it."""
    if "pointers" not in sidecar.data:
        return
    pointers = sidecar.data["pointers"]
    if sidecar.kind == TAPE:
        report.fault(sidecar.path, root, "'pointers' is given, which a tape does not take")
        return
    if not isinstance(pointers, list) or not pointers:
        report.fault(sidecar.path, root, "'pointers' is not a list of one or more pointers")
        return
    for index, pointer in enumerate(pointers):
        check_pointer(sidecar, root, report, pointer, f"pointers[{index}]")


def check_pointer(sidecar: Sidecar, root: Path, report: Report, pointer, name: str) -> None:
    """One entry of `pointers`, called `name` in a fault."""

    def fault(message: str) -> None:
        report.fault(sidecar.path, root, message)

    if not isinstance(pointer, dict):
        fault(f"{name} is not an object")
        return
    for key in pointer:
        if key not in POINTER_KEYS:
            fault(f"{name}.{key} is not a key a pointer takes")
    if not isinstance(pointer.get("program", ""), str):
        fault(f"{name}.program is not text")
    units = pointer.get("units")
    ranges = pointer.get("ranges")
    for axis in ("x", "y"):
        at = pointer.get(axis)
        if not isinstance(at, dict) or set(at) != {"address", "width"} or \
                not re.fullmatch(r"&[0-9A-Fa-f]{1,4}", str(at["address"])) or \
                not is_whole(at["width"]) or at["width"] not in (1, 2):
            fault(f"{name}.{axis} is not an address like '&0D5E' and a width of 1 or 2")
        values = ranges.get(axis) if isinstance(ranges, dict) else None
        if not isinstance(values, list) or len(values) != 2 or \
                not all(is_whole(v) for v in values) or values[0] == values[1]:
            fault(f"{name}.ranges has no two values for {axis}")
        elif units == "graphics" and values[0] > values[1]:
            fault(f"{name}.ranges has no two values for {axis}, lowest first")
    gain = pointer.get("gain")
    if not is_whole(gain) or gain < 1:
        fault(f"{name}.gain is not a number of units")
    if units not in POINTER_UNITS:
        fault(f"{name}.units is {units!r}, not one of " + ", ".join(sorted(POINTER_UNITS)))
    space = pointer.get("address_space", "main")
    if space not in ADDRESS_SPACES:
        fault(f"{name}.address_space is {space!r}, not main, shadow or sideways:<slot>")


def palprom_offset(text) -> int | None:
    """An offset in the window, '&' and up to four hex digits within
    &0000-&3FFF, or None."""
    if not isinstance(text, str) or not re.fullmatch(r"&[0-9A-Fa-f]{1,4}", text):
        return None
    value = int(text[1:], 16)
    return value if value <= 0x3FFF else None


def check_palprom(sidecar: Sidecar, root: Path, report: Report) -> None:
    """The server's rules, in LibraryLoader.hpp and PalpromCarrier.hpp: a
    ROM's `palprom` block, against its single image's size."""
    if "palprom" not in sidecar.data:
        return
    path, data = sidecar.path, sidecar.data

    def fault(message: str) -> None:
        report.fault(path, root, message)

    if sidecar.kind != ROM:
        fault("'palprom' is given, which only a rom takes")
        return
    if "parts" in data:
        fault("'palprom' is given alongside 'parts', which a set does not take")
        return
    block = data["palprom"]
    if not isinstance(block, dict) or "window" not in block or "triggers" not in block:
        fault("'palprom' is not an object with a 'window' and 'triggers'")
        return
    for key in block:
        if key not in PALPROM_KEYS:
            fault(f"palprom.{key} is not a key a palprom block takes")
    window = block["window"]
    if window not in PALPROM_WINDOWS:
        fault(f"palprom.window is {window!r}, not one of " + ", ".join(sorted(PALPROM_WINDOWS)))
        return
    bank_size = PALPROM_WINDOWS[window]
    filename = data.get("filename")
    payload_path = path.parent / filename if isinstance(filename, str) else None
    if payload_path is None or not payload_path.is_file():
        return  # the payload's own fault is reported
    size = payload_path.stat().st_size
    if size % bank_size or size // bank_size < 2 or size > PALPROM_MAX_SIZE:
        fault(f"its payload is {size} bytes, not two or more {bank_size // 1024}K banks, "
              f"at most 128K, for the {window!r} window")
        return
    banks = size // bank_size
    triggers = block["triggers"]
    if not isinstance(triggers, list) or not triggers:
        fault("palprom.triggers is not a list of one or more triggers")
        return
    for index, trigger in enumerate(triggers):
        name = f"palprom.triggers[{index}]"
        if not isinstance(trigger, dict):
            fault(f"{name} is not an object")
            continue
        for key in trigger:
            if key not in PALPROM_TRIGGER_KEYS:
                fault(f"{name}.{key} is not a key a trigger takes")
        offsets = {}
        for key in ("mask", "match"):
            offsets[key] = palprom_offset(trigger.get(key))
            if offsets[key] is None:
                fault(f"{name}.{key} is not an offset like '&3FE0' within &0000-&3FFF")
        if None not in offsets.values() and offsets["match"] & offsets["mask"] != offsets["match"]:
            fault(f"{name}.match has bits its mask does not test")
        bank = trigger.get("bank")
        bits = re.fullmatch(r"address-bits:([0-9]+)", bank) if isinstance(bank, str) else None
        if not ((is_whole(bank) and 0 <= bank < banks) or
                (bits and int(bits.group(1)) >= 1 and 2 ** int(bits.group(1)) <= banks)):
            fault(f"{name}.bank is not a bank below {banks} or 'address-bits:N' for {banks} banks")
        if "when_bank" in trigger:
            when = trigger["when_bank"]
            if not (is_whole(when) and 0 <= when < banks):
                fault(f"{name}.when_bank is not a bank below {banks}")


def check_payload(path: Path, filename: str, sha1, found: dict[str, bytes | None], root: Path,
                  report: Report, what: str) -> None:
    """That the payload `filename` is there and `sha1` is its hash; `what`
    names the field the hash came from, in a fault."""
    if filename not in found:
        report.fault(path, root, f"its payload {filename} is not there")
        return
    payload = found[filename]
    if payload is None:
        payload = (path.parent / filename).read_bytes()
    if hashlib.sha1(payload).hexdigest() != sha1:
        report.fault(path, root, f"{what} is not its payload's")


def check_parts(sidecar: Sidecar, found: dict[str, bytes | None], root: Path,
                report: Report) -> None:
    """A ROM set's `parts`: two or more {filename, sha1}, named the stem, a
    dot and the part number from 1 without gaps, each there and hashing."""
    path, data = sidecar.path, sidecar.data
    if sidecar.kind != ROM:
        report.fault(path, root, "'parts' is given, which only a rom takes")
        return
    for name in PAYLOAD_FIELDS:
        if name in data:
            report.fault(path, root, f"'{name}' is given alongside 'parts', which a set does not take")
    parts = data["parts"]
    if not isinstance(parts, list) or len(parts) < 2:
        report.fault(path, root, "'parts' is not a list of two or more parts")
        return
    for number, part in enumerate(parts, start=1):
        if not isinstance(part, dict) or set(part) != set(PAYLOAD_FIELDS) or \
                not all(isinstance(part[k], str) and part[k] for k in PAYLOAD_FIELDS):
            report.fault(path, root, f"part {number} is not a filename and a sha1")
            continue
        expected = f"{path.stem}.{number}.rom"
        if part["filename"] != expected:
            report.fault(path, root, f"part {number}'s filename {part['filename']!r} is not {expected}")
            continue
        check_payload(path, part["filename"], part["sha1"], found, root, report,
                      f"part {number}'s 'sha1'")


def part_filenames(sidecar: Sidecar) -> set[str]:
    """The payloads a set's sidecar describes; empty for one that is not a set."""
    parts = sidecar.data.get("parts")
    if not isinstance(parts, list):
        return set()
    return {p["filename"] for p in parts if isinstance(p, dict) and isinstance(p.get("filename"), str)}


def check_sidecar(path: Path, directory: Directory, found: dict[str, bytes | None],
                  models: set[str], root: Path, report: Report) -> None:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as e:
        report.fault(path, root, f"does not parse: {e}")
        return
    if not isinstance(data, dict):
        report.fault(path, root, "is not a JSON object")
        return
    if data.get("schema") != 1:
        report.fault(path, root, "'schema' is not 1")
    kind = data.get("kind")
    if kind not in EXTENSIONS:
        report.fault(path, root, f"'kind' is {kind!r}, not rom, floppy-disc or tape")
        return
    if directory.kind is not None and kind != directory.kind:
        report.fault(path, root, f"'kind' is {kind!r}, but {directory.relpath} holds {directory.kind}")
    sidecar = Sidecar(path, directory, data, kind)
    is_set = "parts" in data
    for name in REQUIRED_FIELDS:
        if is_set and name in PAYLOAD_FIELDS:
            continue
        if not isinstance(data.get(name), str) or not data[name].strip():
            report.fault(path, root, f"'{name}' is missing or empty")
    filename = data.get("filename")
    if is_set:
        check_parts(sidecar, found, root, report)
    elif isinstance(filename, str) and filename:
        stem, dot, extension = filename.rpartition(".")
        if not dot or stem != path.stem or "/" in filename or "\\" in filename:
            report.fault(path, root, f"'filename' {filename!r} is not {path.stem} with an extension")
        elif f".{extension.lower()}" not in EXTENSIONS[kind]:
            report.fault(path, root, f"'filename' {filename!r} has an extension a {kind} does not take")
        else:
            check_payload(path, filename, data.get("sha1"), found, root, report, "'sha1'")
    listed = data.get("models")
    if listed is None:
        if kind == ROM:
            report.fault(path, root, "'models' is missing, which a rom must give")
    elif not isinstance(listed, list) or not all(isinstance(m, str) for m in listed):
        report.fault(path, root, "'models' is not a list of model ids")
    else:
        for model in listed:
            if model not in models:
                report.fault(path, root, f"'models' names {model!r}, which is not a model")
        if not listed:
            report.fault(path, root, "'models' is empty, which a rom's may not be" if kind == ROM
                         else f"'models' is empty, which would offer the {kind} on no model; "
                         "leave it out to offer it on any")
    for key in data:
        if key not in KEYS:
            report.fault(path, root, f"'{key}' is not a key a sidecar takes")
    check_requires(sidecar, root, report)
    check_provides(sidecar, root, report)
    check_pointers(sidecar, root, report)
    check_palprom(sidecar, root, report)
    for name in ("source", "licence"):
        value = data.get(name)
        if isinstance(value, str) and PRIVATE_PATTERN.search(value):
            report.fault(path, root, f"'{name}' names a private path or host")
    report.sidecars.append(sidecar)


def validate(root: Path, require_rom_sidecars: bool = False) -> Report:
    report = Report()
    models = known_model_ids(root)
    for directory in library_directories(root):
        dirpath = root / directory.relpath
        if not dirpath.is_dir():
            continue
        found = payloads(dirpath)
        sidecar_paths = sorted(dirpath.glob("*.json"))
        first = len(report.sidecars)
        for path in sidecar_paths:
            check_sidecar(path, directory, found, models, root, report)
        described = {p.stem for p in sidecar_paths}
        described_parts = set().union(*(part_filenames(s) for s in report.sidecars[first:]))
        kinds = EXTENSIONS[directory.kind] if directory.kind else set().union(*EXTENSIONS.values())
        # A plugin's own firmware is not a library item, so it is not counted.
        firmware = plugin_firmware_filenames(dirpath.parent) if directory.kind == ROM else set()
        undescribed = [name for name in found
                       if Path(name).suffix.lower() in kinds and Path(name).stem not in described
                       and name not in firmware and name not in described_parts]
        if found:
            report.undescribed[directory.relpath] = len(undescribed)
        if require_rom_sidecars and directory.kind == ROM:
            for name in sorted(undescribed):
                report.fault(dirpath / name, root, "has no sidecar, which every shipped rom must")
    return report


def rom_matrix(report: Report, models: list[str]) -> list[str]:
    """One line per model: the ROMs its sidecars list for it. Whether a
    machine of that model is offered one is the server's, by what it has
    fitted."""
    roms = [s for s in report.sidecars if s.kind == ROM]
    lines = []
    for model in models:
        ids = sorted(s.path.stem for s in roms if model in (s.data.get("models") or []))
        lines.append(f"  {model}: {len(ids)}" + (f" ({', '.join(ids)})" if ids else ""))
    return lines


def _summarise(value) -> str:
    if value is None or value == {} or value == []:
        return ""
    if isinstance(value, dict):
        return "; ".join(f"{k}={_summarise(v)}" for k, v in value.items())
    if isinstance(value, list):
        return ", ".join(str(v) for v in value)
    return str(value)


def _cell(text: str, limit: int | None = None) -> str:
    text = " ".join(str(text).split()).replace("|", "\\|")
    if limit and len(text) > limit:
        text = text[: limit - 1].rstrip() + "..."
    return text


def review_table(report: Report) -> str:
    lines = ["| id | kind | title | models | requires | provides | date | licence |",
             "|---|---|---|---|---|---|---|---|"]
    for s in sorted(report.sidecars, key=lambda s: (s.kind, s.data.get("title", ""))):
        d = s.data
        lines.append("| " + " | ".join([
            _cell(s.path.stem), _cell(s.kind), _cell(d.get("title", "")),
            _cell(_summarise(d.get("models"))) or "any",
            _cell(_summarise(d.get("requires"))), _cell(_summarise(d.get("provides"))),
            _cell(d.get("date", "")), _cell(d.get("licence", ""), limit=60),
        ]) + " |")
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--review", action="store_true",
                        help="print every sidecar as one Markdown review table, and check nothing")
    parser.add_argument("--require-rom-sidecars", action="store_true",
                        help="fault every ROM in roms/ or a plugin's roms/ that has no sidecar")
    parser.add_argument("--root", type=Path, default=REPO_ROOT,
                        help="the source tree (default: this repository)")
    args = parser.parse_args(argv)
    root = args.root.resolve()
    report = validate(root, require_rom_sidecars=args.require_rom_sidecars)
    if args.review:
        sys.stdout.write(review_table(report))
        return 0
    print(f"Library sidecars: {len(report.sidecars)} read.")
    print("Files with no sidecar, by directory:")
    for relpath, count in report.undescribed.items():
        print(f"  {relpath}: {count}")
    models = sorted(known_model_ids(root))
    print("ROMs offered, by model:")
    for line in rom_matrix(report, models):
        print(line)
    if report.faults:
        print(f"{len(report.faults)} fault(s):", file=sys.stderr)
        for fault in report.faults:
            print(f"  {fault}", file=sys.stderr)
        return 1
    print("No faults.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
