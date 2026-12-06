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

"""The library sidecar validator, on small trees made for each test, and on
this repository."""

from __future__ import annotations

import hashlib
import importlib.util
import json
import sys
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[1] / "validate_sidecars.py"
REPO_ROOT = Path(__file__).resolve().parents[3]

_spec = importlib.util.spec_from_file_location("validate_sidecars", SCRIPT)
validate_sidecars = importlib.util.module_from_spec(_spec)
sys.modules["validate_sidecars"] = validate_sidecars  # dataclasses look their module up
_spec.loader.exec_module(validate_sidecars)


@pytest.fixture
def root(tmp_path: Path) -> Path:
    header = tmp_path / "src" / "core" / "include" / "beebium" / "MachineModels.hpp"
    header.parent.mkdir(parents=True)
    header.write_text((REPO_ROOT / "src/core/include/beebium/MachineModels.hpp").read_text())
    for relpath in ("discs/library", "tapes/library", "roms"):
        (tmp_path / relpath).mkdir(parents=True)
    return tmp_path


def sidecar(stem: str, item_kind: str, extension: str, payload: bytes, **fields) -> dict:
    data = {
        "schema": 1, "kind": item_kind, "filename": stem + extension,
        "sha1": hashlib.sha1(payload).hexdigest(), "title": stem.title(), "publisher": "Acorn",
        "description": "A test item.", "source": "The test.", "licence": "The test's.",
        "requires": {},
    }
    data.update(fields)
    return data


def add(root: Path, relpath: str, stem: str, item_kind: str, extension: str,
        payload: bytes = b"payload", **fields) -> None:
    (root / relpath / (stem + extension)).write_bytes(payload)
    (root / relpath / f"{stem}.json").write_text(
        json.dumps(sidecar(stem, item_kind, extension, payload, **fields)))


def faults(root: Path) -> list[str]:
    return validate_sidecars.validate(root).faults


def test_a_good_tree_has_no_faults(root: Path) -> None:
    add(root, "discs/library", "welcome", "floppy-disc", ".ssd",
        requires={"recording": "fm", "filing_system": "dfs"})
    add(root, "tapes/library", "tape", "tape", ".uef")
    add(root, "roms", "dfs", "rom", ".rom", models=["model-b"],
        requires={"socket": "sideways", "fdc_chip": "WD1770"}, provides={"filing_system": "dfs"})
    assert faults(root) == []


def test_a_presets_own_library_is_checked_and_may_hold_any_kind(root: Path) -> None:
    relpath = "discs/preset-libraries/some-preset"
    (root / relpath).mkdir(parents=True)
    add(root, relpath, "issue_001", "floppy-disc", ".ssd",
        requires={"recording": "fm", "filing_system": "dfs"})
    add(root, relpath, "cassette", "tape", ".uef", sha1="0" * 40)
    assert faults(root) == [f"{relpath}/cassette.json: 'sha1' is not its payload's"]
    assert validate_sidecars.validate(root).undescribed[relpath] == 0


@pytest.mark.parametrize("change, expected", [
    ({"schema": 2}, "'schema' is not 1"),
    ({"kind": "tape"}, "'kind' is 'tape', but discs/library holds floppy-disc"),
    ({"title": ""}, "'title' is missing or empty"),
    ({"sha1": "0" * 40}, "'sha1' is not its payload's"),
    ({"filename": "other.ssd"}, "'filename' 'other.ssd' is not item with an extension"),
    ({"models": ["model-c"]}, "'models' names 'model-c', which is not a model"),
    ({"requires": {"socket": "mos"}}, "requires.socket is not a key a floppy-disc takes"),
    ({"requires": {"recording": "gcr"}}, "requires.recording is 'gcr', not one of fm, mfm"),
    ({"requires": {"econet": False}}, "requires.econet is not true"),
    ({"provides": {"filing_system": "dfs"}}, "'provides' is given, which only a rom takes"),
    ({"source": "Copied from /Users/someone/discs."}, "'source' names a private path or host"),
    ({"licence": "See file://server/share."}, "'licence' names a private path or host"),
])
def test_a_faulty_floppy_sidecar_is_reported(root: Path, change: dict, expected: str) -> None:
    add(root, "discs/library", "item", "floppy-disc", ".ssd", **change)
    # The fault the change makes comes first; a wrong kind makes the
    # extension wrong for the kind too.
    assert faults(root)[0] == f"discs/library/item.json: {expected}"


def pointer(**change) -> dict:
    return {
        "x": {"address": "&0903", "width": 2}, "y": {"address": "&0905", "width": 2},
        "gain": 1, "units": "pixels", "ranges": {"x": [0, 635], "y": [507, 0]},
        "address_space": "main", "notes": "From its listing.",
    } | change


def test_a_rom_or_a_disc_may_say_where_its_pointer_is(root: Path) -> None:
    add(root, "discs/library", "disc", "floppy-disc", ".ssd",
        pointers=[pointer(program="PBALL1"), pointer(x={"address": "&1A2B", "width": 2})])
    add(root, "roms", "mouse", "rom", ".rom", models=["model-b"], requires={"socket": "sideways"},
        pointers=[pointer(units="graphics", ranges={"x": [0, 1276], "y": [0, 1020]})])
    assert faults(root) == []
    add(root, "tapes/library", "tape", "tape", ".uef", pointers=[pointer()])
    assert faults(root) == ["tapes/library/tape.json: 'pointers' is given, which a tape does not take"]


def test_a_pointer_may_keep_a_coordinate_in_a_byte(root: Path) -> None:
    add(root, "discs/library", "disc", "floppy-disc", ".ssd", requires={"recording": "fm"},
        pointers=[pointer(program="GAME", x={"address": "&0070", "width": 1},
                          ranges={"x": [0, 255], "y": [507, 0]})])
    assert faults(root) == []


@pytest.mark.parametrize("pointers", [[], pointer()])
def test_pointers_that_are_not_a_list_are_reported(root: Path, pointers) -> None:
    add(root, "discs/library", "item", "floppy-disc", ".ssd", pointers=pointers)
    assert faults(root) == [
        "discs/library/item.json: 'pointers' is not a list of one or more pointers"]


def test_the_old_single_pointer_is_reported(root: Path) -> None:
    add(root, "discs/library", "item", "floppy-disc", ".ssd", pointer=pointer())
    assert any("'pointer'" in fault for fault in faults(root))


@pytest.mark.parametrize("change, expected", [
    ({"speed": 2}, "pointers[1].speed is not a key a pointer takes"),
    ({"program": 7}, "pointers[1].program is not text"),
    ({"x": {"address": "0903", "width": 2}}, "pointers[1].x is not an address like '&0D5E' and a width of 1 or 2"),
    ({"y": {"address": "&0905", "width": 4}}, "pointers[1].y is not an address like '&0D5E' and a width of 1 or 2"),
    ({"ranges": {"x": [0, 635]}}, "pointers[1].ranges has no two values for y"),
    ({"units": "graphics"}, "pointers[1].ranges has no two values for y, lowest first"),
    ({"gain": 0}, "pointers[1].gain is not a number of units"),
    ({"units": "furlongs"}, "pointers[1].units is 'furlongs', not one of graphics, pixels"),
    ({"address_space": "sideways:16"}, "pointers[1].address_space is 'sideways:16', not main, shadow or sideways:<slot>"),
])
def test_a_faulty_pointer_is_reported(root: Path, change: dict, expected: str) -> None:
    add(root, "discs/library", "item", "floppy-disc", ".ssd",
        pointers=[pointer(), pointer(**change)])
    assert faults(root) == [f"discs/library/item.json: {expected}"]


def test_a_missing_payload_is_reported(root: Path) -> None:
    (root / "discs/library/gone.json").write_text(
        json.dumps(sidecar("gone", "floppy-disc", ".ssd", b"x")))
    assert faults(root) == ["discs/library/gone.json: its payload gone.ssd is not there"]


def test_a_rom_needs_models_and_a_socket(root: Path) -> None:
    add(root, "roms", "bare", "rom", ".rom")
    assert faults(root) == [
        "roms/bare.json: 'models' is missing, which a rom must give",
        "roms/bare.json: requires.socket is missing, which a rom must give",
    ]
    add(root, "roms", "bare", "rom", ".rom", models=[], requires={"socket": "sideways"},
        provides={"language": "basic"})
    assert faults(root) == [
        "roms/bare.json: 'models' is empty, which a rom's may not be",
        "roms/bare.json: provides.language is not a key a rom takes",
    ]


def test_a_key_the_schema_does_not_have_is_a_fault(root: Path) -> None:
    add(root, "roms", "basic", "rom", ".rom", models=["master-128"], offered=False,
        requires={"socket": "sideways"})
    add(root, "discs/library", "disc", "floppy-disc", ".ssd", colour="blue")
    assert faults(root) == [
        "discs/library/disc.json: 'colour' is not a key a sidecar takes",
        "roms/basic.json: 'offered' is not a key a sidecar takes",
    ]


@pytest.mark.parametrize("relpath, item_kind, extension", [
    ("discs/library", "floppy-disc", ".ssd"),
    ("tapes/library", "tape", ".uef"),
])
def test_an_empty_models_list_on_a_disc_or_tape_is_a_fault(
        root: Path, relpath: str, item_kind: str, extension: str) -> None:
    add(root, relpath, "item", item_kind, extension, models=[])
    assert faults(root) == [f"{relpath}/item.json: 'models' is empty, which would offer the "
                            f"{item_kind} on no model; leave it out to offer it on any"]


def test_a_wrong_extension_for_the_kind_is_reported(root: Path) -> None:
    add(root, "tapes/library", "tape", "tape", ".ssd")
    assert faults(root) == ["tapes/library/tape.json: 'filename' 'tape.ssd' has an extension a tape "
                            "does not take"]


def test_undescribed_files_are_counted_not_faulted(root: Path) -> None:
    add(root, "roms", "known", "rom", ".rom", models=["model-b"], requires={"socket": "sideways"})
    (root / "roms/unknown.rom").write_bytes(b"rom")
    (root / "roms/other.rom").write_bytes(b"rom")
    report = validate_sidecars.validate(root)
    assert report.faults == []
    assert report.undescribed["roms"] == 2


def test_require_rom_sidecars_faults_a_rom_without_one(root: Path) -> None:
    add(root, "roms", "known", "rom", ".rom", models=["model-b"], requires={"socket": "sideways"})
    (root / "roms/unknown.rom").write_bytes(b"rom")
    plugin_roms = root / "src/extensions/some-plugin/roms"
    plugin_roms.mkdir(parents=True)
    (plugin_roms / "firmware.rom").write_bytes(b"rom")
    (plugin_roms / "extra.rom").write_bytes(b"rom")
    (plugin_roms.parent / "manifest.json").write_text(json.dumps(
        {"name": "some-plugin", "roms": [{"key": "client", "filename": "firmware.rom"}]}))
    (root / "discs/library/loose.ssd").write_bytes(b"disc")
    # The plugin's own firmware, named in its manifest, is not a library item.
    assert validate_sidecars.validate(root, require_rom_sidecars=True).faults == [
        "roms/unknown.rom: has no sidecar, which every shipped rom must",
        "src/extensions/some-plugin/roms/extra.rom: has no sidecar, which every shipped rom must",
    ]
    assert validate_sidecars.validate(root).undescribed["src/extensions/some-plugin/roms"] == 1
    assert validate_sidecars.main(["--root", str(root), "--require-rom-sidecars"]) == 1
    assert validate_sidecars.main(["--root", str(root)]) == 0


def add_set(root: Path, stem: str, halves: list[bytes], **fields) -> dict:
    """A ROM set in roms/: its parts' files and its sidecar, `fields`
    replacing the sidecar's own."""
    parts = []
    for number, payload in enumerate(halves, start=1):
        (root / "roms" / f"{stem}.{number}.rom").write_bytes(payload)
        parts.append({"filename": f"{stem}.{number}.rom", "sha1": hashlib.sha1(payload).hexdigest()})
    data = sidecar(stem, "rom", ".rom", b"", models=["model-b"], requires={"socket": "sideways"})
    del data["filename"], data["sha1"]
    data["parts"] = parts
    data.update(fields)
    (root / "roms" / f"{stem}.json").write_text(json.dumps(data))
    return data


def test_a_good_rom_set_has_no_faults_and_describes_its_parts(root: Path) -> None:
    add_set(root, "logo", [b"first half", b"second half"])
    report = validate_sidecars.validate(root, require_rom_sidecars=True)
    assert report.faults == []
    assert report.undescribed["roms"] == 0


def test_a_gap_in_a_sets_numbering_is_a_fault(root: Path) -> None:
    data = add_set(root, "logo", [b"first half", b"second half"])
    (root / "roms/logo.2.rom").rename(root / "roms/logo.3.rom")
    data["parts"][1]["filename"] = "logo.3.rom"
    (root / "roms/logo.json").write_text(json.dumps(data))
    assert faults(root) == ["roms/logo.json: part 2's filename 'logo.3.rom' is not logo.2.rom"]


def test_a_flat_payload_field_alongside_parts_is_a_fault(root: Path) -> None:
    add_set(root, "logo", [b"first half", b"second half"], filename="logo.rom")
    assert faults(root) == [
        "roms/logo.json: 'filename' is given alongside 'parts', which a set does not take"]


def test_a_parts_hash_mismatch_is_a_fault(root: Path) -> None:
    data = add_set(root, "logo", [b"first half", b"second half"])
    data["parts"][0]["sha1"] = "0" * 40
    (root / "roms/logo.json").write_text(json.dumps(data))
    assert faults(root) == ["roms/logo.json: part 1's 'sha1' is not its payload's"]


@pytest.mark.parametrize("parts, expected", [
    ([], "'parts' is not a list of two or more parts"),
    ([{"filename": "logo.1.rom", "sha1": "0" * 40}], "'parts' is not a list of two or more parts"),
    ([{"filename": "logo.1.rom"}, {"filename": "logo.2.rom", "sha1": "0" * 40}],
     "part 1 is not a filename and a sha1"),
])
def test_a_malformed_parts_list_is_a_fault(root: Path, parts: list, expected: str) -> None:
    add_set(root, "logo", [b"first half", b"second half"], parts=parts)
    assert faults(root)[0] == f"roms/logo.json: {expected}"


def test_a_missing_part_is_a_fault(root: Path) -> None:
    add_set(root, "logo", [b"first half", b"second half"])
    (root / "roms/logo.2.rom").unlink()
    assert faults(root) == ["roms/logo.json: its payload logo.2.rom is not there"]


def test_parts_on_a_disc_is_a_fault(root: Path) -> None:
    add(root, "discs/library", "disc", "floppy-disc", ".ssd",
        parts=[{"filename": "disc.1.ssd", "sha1": "0" * 40}])
    assert faults(root) == ["discs/library/disc.json: 'parts' is given, which only a rom takes"]


def test_the_rom_matrix_lists_each_models_roms(root: Path) -> None:
    add(root, "roms", "adfs", "rom", ".rom", models=["master-128"], requires={"socket": "sideways"})
    report = validate_sidecars.validate(root)
    lines = validate_sidecars.rom_matrix(report, ["master-128", "model-b"])
    assert lines == ["  master-128: 1 (adfs)", "  model-b: 0"]


def test_the_review_table_has_a_row_per_sidecar(root: Path) -> None:
    add(root, "discs/library", "welcome", "floppy-disc", ".ssd", date="1983",
        requires={"recording": "fm"})
    table = validate_sidecars.review_table(validate_sidecars.validate(root))
    rows = table.splitlines()
    assert rows[0].startswith("| id | kind | title | models | requires |")
    assert rows[2] == "| welcome | floppy-disc | Welcome | any | recording=fm |  | 1983 | The test's. |"


def test_main_exits_1_on_a_fault(root: Path, capsys) -> None:
    add(root, "discs/library", "item", "floppy-disc", ".ssd", schema=2)
    assert validate_sidecars.main(["--root", str(root)]) == 1
    assert "1 fault(s)" in capsys.readouterr().err


def test_this_repository_has_no_faults() -> None:
    assert validate_sidecars.validate(REPO_ROOT).faults == []


@pytest.mark.parametrize("relpath", ["roms/amx-super-rom_3_41.json",
                                     "discs/library/marconi-rb2-softball.json",
                                     "discs/library/amx-paintpot.json",
                                     "roms/amx-max-desktop_1_2.json"])
def test_the_shipped_pointer_lists_have_no_faults(root: Path, relpath: str) -> None:
    source = REPO_ROOT / relpath
    data = json.loads(source.read_text())
    assert isinstance(data["pointers"], list) and data["pointers"]
    target = root / relpath
    target.write_text(source.read_text())
    (target.parent / data["filename"]).write_bytes((source.parent / data["filename"]).read_bytes())
    assert faults(root) == []


INTER_WORD = {
    "window": "16k",
    "triggers": [
        {"mask": "&3FE0", "match": "&0060", "bank": 0},
        {"mask": "&3FE0", "match": "&3FC0", "bank": 0},
        {"mask": "&3FE0", "match": "&0040", "bank": 1},
        {"mask": "&3FE0", "match": "&3FA0", "bank": 1},
        {"mask": "&3FE0", "match": "&3FE0", "bank": 1},
    ],
}


def add_palprom(root: Path, palprom, size: int = 32768, **fields) -> None:
    add(root, "roms", "pal", "rom", ".rom", payload=bytes(size), models=["model-b"],
        requires={"socket": "sideways"}, palprom=palprom, **fields)


def test_a_palprom_block_describes_how_a_rom_switches_banks(root: Path) -> None:
    add_palprom(root, INTER_WORD)
    assert faults(root) == []


def test_a_palprom_block_may_take_the_bank_from_address_bits_or_need_a_bank(root: Path) -> None:
    add_palprom(root, {"window": "16k", "triggers": [
        {"mask": "&3FFF", "match": "&3FE0", "bank": 0},
        {"mask": "&3FE0", "match": "&3FC0", "bank": 1, "when_bank": 0},
        {"mask": "&3FF8", "match": "&3FF8", "bank": "address-bits:2"}]}, size=65536)
    assert faults(root) == []


def test_an_upper_8k_window_counts_8k_banks(root: Path) -> None:
    add_palprom(root, {"window": "upper-8k", "triggers": [
        {"mask": "&3FE0", "match": "&1FE0", "bank": 3}]})
    assert faults(root) == []


def trigger(**change) -> dict:
    return {"window": "16k", "triggers": [{"mask": "&3FE0", "match": "&3FE0", "bank": 1, **change}]}


@pytest.mark.parametrize("palprom, size, expected", [
    ([], 32768, "'palprom' is not an object with a 'window' and 'triggers'"),
    ({"window": "16k", "triggers": INTER_WORD["triggers"], "banks": 2}, 32768,
     "palprom.banks is not a key a palprom block takes"),
    ({"window": "8k", "triggers": INTER_WORD["triggers"]}, 32768,
     "palprom.window is '8k', not one of 16k, upper-8k"),
    (INTER_WORD, 16384,
     "its payload is 16384 bytes, not two or more 16K banks, at most 128K, for the '16k' window"),
    (INTER_WORD, 40000,
     "its payload is 40000 bytes, not two or more 16K banks, at most 128K, for the '16k' window"),
    (INTER_WORD, 262144,
     "its payload is 262144 bytes, not two or more 16K banks, at most 128K, for the '16k' window"),
    ({"window": "16k", "triggers": []}, 32768,
     "palprom.triggers is not a list of one or more triggers"),
    ({"window": "16k", "triggers": ["&3FE0"]}, 32768, "palprom.triggers[0] is not an object"),
    (trigger(write=True), 32768, "palprom.triggers[0].write is not a key a trigger takes"),
    (trigger(mask="3FE0"), 32768,
     "palprom.triggers[0].mask is not an offset like '&3FE0' within &0000-&3FFF"),
    (trigger(match="&4000"), 32768,
     "palprom.triggers[0].match is not an offset like '&3FE0' within &0000-&3FFF"),
    (trigger(match="&3FE1"), 32768,
     "palprom.triggers[0].match has bits its mask does not test"),
    (trigger(bank=2), 32768,
     "palprom.triggers[0].bank is not a bank below 2 or 'address-bits:N' for 2 banks"),
    (trigger(bank="address-bits:2"), 32768,
     "palprom.triggers[0].bank is not a bank below 2 or 'address-bits:N' for 2 banks"),
    (trigger(bank=True), 32768,
     "palprom.triggers[0].bank is not a bank below 2 or 'address-bits:N' for 2 banks"),
    (trigger(when_bank=2), 32768, "palprom.triggers[0].when_bank is not a bank below 2"),
])
def test_a_faulty_palprom_block_is_reported(root: Path, palprom, size: int, expected: str) -> None:
    add_palprom(root, palprom, size=size)
    assert faults(root) == [f"roms/pal.json: {expected}"]


def test_a_palprom_block_is_for_a_single_rom_image(root: Path) -> None:
    add_set(root, "logo", [b"first half", b"second half"], palprom=INTER_WORD)
    assert faults(root) == ["roms/logo.json: 'palprom' is given alongside 'parts', "
                            "which a set does not take"]
    (root / "roms/logo.json").unlink()
    add(root, "discs/library", "disc", "floppy-disc", ".ssd", palprom=INTER_WORD)
    assert faults(root) == ["discs/library/disc.json: 'palprom' is given, which only a rom takes"]
