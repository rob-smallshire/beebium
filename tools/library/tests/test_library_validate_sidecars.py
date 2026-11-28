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
import io
import json
import sys
import tarfile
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


def test_a_payload_in_a_tarball_master_is_found(root: Path) -> None:
    payload = b"disc in a tarball"
    buffer = io.BytesIO(payload)
    with tarfile.open(root / "discs/library/packed.tar.xz", "w:xz") as tar:
        info = tarfile.TarInfo("packed.ssd")
        info.size = len(payload)
        tar.addfile(info, buffer)
    (root / "discs/library/packed.json").write_text(
        json.dumps(sidecar("packed", "floppy-disc", ".ssd", payload)))
    assert faults(root) == []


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


def test_a_rom_may_be_never_offered(root: Path) -> None:
    add(root, "roms", "basic", "rom", ".rom", models=["master-128"], offered=False,
        requires={"socket": "sideways"})
    add(root, "roms", "dfs", "rom", ".rom", models=["model-b"], offered=True,
        requires={"socket": "sideways"})
    assert faults(root) == []


def test_offered_must_be_a_boolean_on_a_rom(root: Path) -> None:
    add(root, "roms", "basic", "rom", ".rom", models=["master-128"], offered="no",
        requires={"socket": "sideways"})
    add(root, "discs/library", "disc", "floppy-disc", ".ssd", offered=False)
    assert faults(root) == [
        "discs/library/disc.json: 'offered' is given, which only a rom takes",
        "roms/basic.json: 'offered' is not true or false",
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


def test_the_rom_matrix_lists_each_models_roms(root: Path) -> None:
    add(root, "roms", "adfs", "rom", ".rom", models=["master-128"], requires={"socket": "sideways"})
    report = validate_sidecars.validate(root)
    lines = validate_sidecars.rom_matrix(report, ["master-128", "model-b"])
    assert lines == ["  master-128: 1 (adfs)", "  model-b: 0", "  never offered: 0"]


def test_the_rom_matrix_lists_never_offered_roms_on_their_own_line(root: Path) -> None:
    add(root, "roms", "basic", "rom", ".rom", models=["master-128"], offered=False,
        requires={"socket": "sideways"})
    add(root, "roms", "adfs", "rom", ".rom", models=["master-128"], requires={"socket": "sideways"})
    lines = validate_sidecars.rom_matrix(validate_sidecars.validate(root), ["master-128"])
    assert lines == ["  master-128: 1 (adfs)", "  never offered: 1 (basic)"]
    table = validate_sidecars.review_table(validate_sidecars.validate(root))
    assert "| basic | rom | Basic | master-128; never offered |" in table
    assert "| adfs | rom | Adfs | master-128 |" in table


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
