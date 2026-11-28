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

"""The disc library (#321) against a real server: the listing judged against
the running machine, and borrowing a disc by its id."""

from __future__ import annotations

import hashlib
import json
import os
import subprocess
from collections.abc import Iterator
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.disc import DiscError, DiscErrorKind
from beebium.client.library import LibraryItemKind
from beebium.client.exceptions import ServerNotFoundError
from beebium.client.installation import ServerInstallation

AMPLINEX = "amplinex-001-002"
MUSIC_SYSTEM = "hybrid-music-5000-system-4"


def _launch(user_dirpath: Path, beebium_server_filepath: Path | None, variant: str,
            extra_args: list[str] | None = None) -> Beebium:
    return Beebium.launch(
        variant=variant,
        server=beebium_server_filepath,
        extra_args=extra_args or [],
        extra_env={"BEEBIUM_USER_DIRPATH": str(user_dirpath)},
        startup_timeout=20.0,
    )


@pytest.fixture
def user_dirpath(tmp_path: Path) -> Path:
    path = tmp_path / "user"
    path.mkdir()
    return path


@pytest.fixture
def bbc_b_plus(user_dirpath: Path, beebium_server_filepath: Path | None) -> Iterator[Beebium]:
    """A Model B+, its 1770 and DFS built in."""
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus") as bbc:
            yield bbc
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def _item(bbc: Beebium, library_id: str):
    for item in bbc.library.floppy_discs():
        if item.id == library_id:
            return item
    pytest.skip(f"the server's library has no {library_id}")


def test_the_library_judges_each_disc_against_the_machine(bbc_b_plus: Beebium) -> None:
    # Both Music 5000 discs need the board, which a plain B+ lacks.
    amplinex = _item(bbc_b_plus, AMPLINEX)
    assert not amplinex.usable
    assert amplinex.reason == "Needs the Hybrid Music 5000 fitted."
    assert amplinex.writable
    assert amplinex.title == "Amplinex 001 and 002"
    music = _item(bbc_b_plus, MUSIC_SYSTEM)
    assert not music.usable
    assert music.reason == "Needs the Hybrid Music 5000 fitted."


def test_the_music_5000_discs_are_usable_on_the_music_5000_preset(
        user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    """The preset fits the board and the AMPLE ROM the discs need."""
    try:
        bbc = _launch(user_dirpath, beebium_server_filepath, "model-b-plus-128k",
                      ["--preset", "model-b-plus-128k-music-5000"])
    except ServerNotFoundError as e:
        pytest.skip(str(e))
    with bbc:
        for library_id in (AMPLINEX, MUSIC_SYSTEM):
            item = _item(bbc, library_id)
            assert item.usable, item.reason
            assert item.reason == ""


def test_a_borrowed_disc_is_this_users_working_copy(bbc_b_plus: Beebium,
                                                    user_dirpath: Path) -> None:
    item = _item(bbc_b_plus, AMPLINEX)
    metadata = bbc_b_plus.disc.drive(0).insert_from_library(AMPLINEX)
    assert metadata.name == item.title

    status = bbc_b_plus.disc.status.drives[0]
    assert status.library_id == AMPLINEX
    assert status.library_title == item.title
    assert status.disc_name == item.title
    assert status.disc_url == AMPLINEX

    copy_filepath = user_dirpath / "library" / "discs" / item.filename
    assert copy_filepath.is_file()
    assert hashlib.sha1(copy_filepath.read_bytes()).hexdigest() == item.sha1


def test_the_same_library_disc_cannot_be_in_both_drives(bbc_b_plus: Beebium) -> None:
    _item(bbc_b_plus, AMPLINEX)
    bbc_b_plus.disc.drive(0).insert_from_library(AMPLINEX)
    with pytest.raises(DiscError) as excinfo:
        bbc_b_plus.disc.drive(1).insert_from_library(AMPLINEX)
    assert excinfo.value.kind is DiscErrorKind.LIBRARY_DISC_IN_OTHER_DRIVE
    assert "Amplinex 001 and 002 is already in drive 0." in str(excinfo.value)


def test_an_unknown_library_id_is_refused(bbc_b_plus: Beebium) -> None:
    with pytest.raises(DiscError) as excinfo:
        bbc_b_plus.disc.drive(0).insert_from_library("no-such-disc")
    assert excinfo.value.kind is DiscErrorKind.UNKNOWN_LIBRARY_DISC
    assert "There is no library disc called 'no-such-disc'." in str(excinfo.value)


def test_a_launch_disc_named_by_library_id_is_borrowed(
        user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--floppy", f"0:{AMPLINEX}"]) as bbc:
            _item(bbc, AMPLINEX)
            status = bbc.disc.status.drives[0]
            assert status.library_id == AMPLINEX
            assert status.disc_url == AMPLINEX
            assert (user_dirpath / "library" / "discs" / f"{AMPLINEX}.dsd").is_file()
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_machine_with_no_disc_controller_can_use_no_library_disc(
        user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b") as bbc:
            items = bbc.library.floppy_discs()
            if not items:
                pytest.skip("the server's library is empty")
            for item in items:
                assert not item.usable
                assert item.reason == "This machine has no disc controller."
    except ServerNotFoundError as e:
        pytest.skip(str(e))


# ---------------------------------------------------------------------------
# A preset never borrows; a saved machine may
# ---------------------------------------------------------------------------

PRESET_REFUSAL = f"A preset names its disc file; '{AMPLINEX}' is a library id."


@pytest.fixture
def run(beebium_server_filepath: Path | None, user_dirpath: Path):
    """Run a server subcommand of a variant with a scratch per-user directory."""
    try:
        installation = (ServerInstallation.default() if beebium_server_filepath is None
                        else ServerInstallation.coerce(beebium_server_filepath))
        command = installation.command("model-b-plus")
    except ServerNotFoundError as e:
        pytest.skip(str(e))

    def _run(*args: str | Path) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [*command, *map(str, args)], capture_output=True, text=True, timeout=60,
            env={**os.environ, "BEEBIUM_USER_DIRPATH": str(user_dirpath)})

    return _run


def _preset_naming(dirpath: Path, image_uri: str) -> Path:
    dirpath.mkdir()
    (dirpath / "preset.json").write_text(json.dumps({
        "name": "Borrowing",
        "model": "model-b-plus",
        "storage": {"floppy_drives": [{"drive": 0, "image_uri": image_uri}]},
    }))
    return dirpath


def test_create_preset_refuses_a_library_id(run, tmp_path: Path) -> None:
    result = run("create-preset", "--name", "Borrowing", "--floppy", f"0:{AMPLINEX}",
                 "--output", tmp_path / "borrowing.beebium-preset")
    assert result.returncode != 0
    assert PRESET_REFUSAL in result.stderr
    assert not (tmp_path / "borrowing.beebium-preset").exists()


def test_a_preset_naming_a_library_id_is_refused_at_load(run, tmp_path: Path) -> None:
    preset = _preset_naming(tmp_path / "borrowing", AMPLINEX)
    result = run("start", "--preset", preset, "--port", "0", "--wait=api")
    assert result.returncode != 0
    assert PRESET_REFUSAL in result.stderr


def test_import_preset_refuses_a_library_id(run, tmp_path: Path) -> None:
    preset = _preset_naming(tmp_path / "borrowing", AMPLINEX)
    result = run("import-preset", preset)
    assert result.returncode != 0
    assert PRESET_REFUSAL in result.stderr


def test_a_saved_machine_launched_with_a_library_disc_borrows_it_again(
        user_dirpath: Path, beebium_server_filepath: Path | None, tmp_path: Path) -> None:
    machine = tmp_path / "Borrower.beebium-machine"
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--floppy", f"0:{AMPLINEX}"]) as bbc:
            _item(bbc, AMPLINEX)
            bbc.run_until_or_timeout(lambda: False, 0.5, chunk_seconds=0.5)
            bbc.debugger.ensure_running()
            bbc.system.save_machine(machine)
        recorded = json.loads((machine / "preset.json").read_text())
        assert recorded["storage"]["floppy_drives"][0]["image_uri"] == AMPLINEX
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--machine", str(machine)]) as bbc:
            status = bbc.disc.status.drives[0]
            assert status.library_id == AMPLINEX
            assert status.disc_url == AMPLINEX
    except ServerNotFoundError as e:
        pytest.skip(str(e))


# ---------------------------------------------------------------------------
# Save a Copy and Restore Original
# ---------------------------------------------------------------------------

SAVE_ADDRESS = 0x3000
SAVE_DATA = bytes((i * 7 + 3) & 0xFF for i in range(256))


def test_a_saved_copy_holds_what_the_guest_wrote_and_restore_brings_back_the_master(
        bbc_b_plus: Beebium, user_dirpath: Path, tmp_path: Path) -> None:
    item = _item(bbc_b_plus, MUSIC_SYSTEM)
    bbc_b_plus.wait_until_ready()
    drive = bbc_b_plus.disc.drive(0)
    drive.insert_from_library(MUSIC_SYSTEM)

    bbc_b_plus.memory.address.bus.write(SAVE_ADDRESS, SAVE_DATA)
    bbc_b_plus.keyboard.type(f"*SAVE LIBTEST {SAVE_ADDRESS:X} +100\r"
                             'PRINT "SAV";"ED"\r')
    assert bbc_b_plus.run_until_or_timeout(
        lambda: "SAVED" in bbc_b_plus.video.screen_text().text, emulated_seconds=30.0
    ), bbc_b_plus.video.screen_text().text

    copy = drive.save_copy(tmp_path / "mine")
    assert copy == tmp_path / "mine.ssd"
    assert SAVE_DATA in copy.read_bytes()
    working_filepath = user_dirpath / "library" / "discs" / item.filename
    assert hashlib.sha1(working_filepath.read_bytes()).hexdigest() != item.sha1

    with pytest.raises(DiscError) as excinfo:
        drive.save_copy(tmp_path / "mine.dsd")
    assert excinfo.value.kind is DiscErrorKind.WRONG_EXTENSION

    metadata = drive.restore_original()
    assert metadata.name == item.title
    assert hashlib.sha1(working_filepath.read_bytes()).hexdigest() == item.sha1
    assert bbc_b_plus.disc.status.drives[0].library_id == MUSIC_SYSTEM


def test_save_copy_refuses_your_own_file(bbc_b_plus: Beebium, tmp_path: Path) -> None:
    item = _item(bbc_b_plus, AMPLINEX)
    working = bbc_b_plus.disc.drive(0)
    working.insert_from_library(AMPLINEX)
    own = working.save_copy(tmp_path / "own")
    assert own.name == item.filename.replace(AMPLINEX, "own")
    drive = bbc_b_plus.disc.drive(1)
    drive.insert(own)
    with pytest.raises(DiscError) as excinfo:
        drive.save_copy(tmp_path / "again")
    assert excinfo.value.kind is DiscErrorKind.NOT_BORROWED
    with pytest.raises(DiscError) as excinfo:
        drive.restore_original()
    assert excinfo.value.kind is DiscErrorKind.NOT_BORROWED


# ---------------------------------------------------------------------------
# copy-from-library
# ---------------------------------------------------------------------------


def test_copy_from_library_copies_the_master(run, tmp_path: Path) -> None:
    listed = run("--format", "jsonl", "list-library", "floppy-disc")
    if AMPLINEX not in listed.stdout:
        pytest.skip(f"the server's library has no {AMPLINEX}")
    result = run("copy-from-library", AMPLINEX, tmp_path / "mine")
    assert result.returncode == 0, result.stderr
    copy = Path(result.stdout.strip())
    assert copy == tmp_path / "mine.dsd"
    sha1 = hashlib.sha1(copy.read_bytes()).hexdigest()
    assert sha1 == "dce7728f3ce3b411e7c60291e905c1b1d4b853ee"  # the master, as its sidecar says
    assert os.access(copy, os.W_OK)

    again = run("copy-from-library", AMPLINEX, copy)
    assert again.returncode != 0
    assert "Amplinex 001 and 002 cannot be copied: destination already exists" in again.stderr
    assert run("copy-from-library", AMPLINEX, copy, "--overwrite").returncode == 0

    wrong = run("copy-from-library", AMPLINEX, tmp_path / "mine.ssd")
    assert wrong.returncode != 0
    assert "destination must end in .dsd" in wrong.stderr


def test_copy_from_library_refuses_an_unknown_id(run, tmp_path: Path) -> None:
    result = run("copy-from-library", "no-such-item", tmp_path / "x")
    assert result.returncode != 0
    assert "there is no library item called 'no-such-item'" in result.stderr


# ---------------------------------------------------------------------------
# ROM sets: one item, fitted whole
# ---------------------------------------------------------------------------

LOGO = "acornsoft-logo_1_0e"


def _rom_rows(run, *machine_options: str) -> dict[str, dict]:
    listed = run("--format", "jsonl", "list-library", "rom", *machine_options)
    assert listed.returncode == 0, listed.stderr
    rows = [json.loads(line) for line in listed.stdout.splitlines() if line]
    return {row["id"]: row for row in rows}


def test_a_rom_set_is_one_row_of_the_listing(run) -> None:
    rows = _rom_rows(run)
    if LOGO not in rows:
        pytest.skip(f"the server's library has no {LOGO}")
    assert not any(id.startswith(f"{LOGO}.") for id in rows)
    assert rows[LOGO]["title"] == "Logo 1.0e"
    assert rows[LOGO]["usable"], rows[LOGO]["reason"]


def test_a_rom_set_named_by_its_id_is_fitted_whole(run) -> None:
    if LOGO not in _rom_rows(run):
        pytest.skip(f"the server's library has no {LOGO}")
    rows = _rom_rows(run, "--sideways", f"slot=11:type=rom:image={LOGO}")
    assert rows[LOGO]["reason"] == "Already fitted."
    taken = run("list-library", "rom", "--sideways", f"slot=11:type=rom:image={LOGO}",
                "--sideways", "slot=10:type=empty")
    assert taken.returncode != 0
    assert ("Logo 1.0e, fitted from sideways bank 11, needs bank 10 for its part 2, "
            "which another entry already names.") in taken.stderr


def test_copy_from_library_copies_each_part_of_a_rom_set(run, tmp_path: Path) -> None:
    if LOGO not in _rom_rows(run):
        pytest.skip(f"the server's library has no {LOGO}")
    result = run("copy-from-library", LOGO, tmp_path / "logo.rom")
    assert result.returncode == 0, result.stderr
    copies = [Path(line) for line in result.stdout.splitlines()]
    assert copies == [tmp_path / "logo.1.rom", tmp_path / "logo.2.rom"]
    assert [hashlib.sha1(c.read_bytes()).hexdigest() for c in copies] == [
        "57fdd30894679400cb7c10b331cefd1a2362aeae", "9a22a865ae594a91f0c3c4a88861ae6050d025c3"]
    again = run("copy-from-library", LOGO, tmp_path / "logo")
    assert again.returncode != 0
    assert "already exists" in again.stderr


def test_each_rom_row_says_its_socket(run) -> None:
    rows = _rom_rows(run)
    if "bbc-basic_2" not in rows:
        pytest.skip("the server's library has no bbc-basic_2")
    assert rows["bbc-basic_2"]["socket"] == "sideways"
    assert rows["acorn-mos_2_0"]["socket"] == "mos"
    assert {row["socket"] for row in rows.values()} <= {"mos", "sideways", "phrom", "cartridge"}


def test_the_library_facade_gives_each_rom_its_socket(bbc_b_plus: Beebium) -> None:
    roms = {item.id: item for item in bbc_b_plus.library.items(LibraryItemKind.ROM)}
    if "bbc-basic_2" not in roms:
        pytest.skip("the server's library has no bbc-basic_2")
    assert roms["bbc-basic_2"].socket == "sideways"
    assert all(item.socket == "" for item in bbc_b_plus.library.floppy_discs())


def test_a_rom_set_row_gives_its_part_count(run) -> None:
    rows = _rom_rows(run)
    if LOGO not in rows:
        pytest.skip(f"the server's library has no {LOGO}")
    assert rows[LOGO]["parts"] == 2
    assert rows["bbc-basic_2"]["parts"] == 0


def test_the_library_facade_gives_a_sets_parts(bbc_b_plus: Beebium) -> None:
    roms = {item.id: item for item in bbc_b_plus.library.items(LibraryItemKind.ROM)}
    if LOGO not in roms:
        pytest.skip(f"the server's library has no {LOGO}")
    logo = roms[LOGO]
    assert (logo.parts, logo.part_filenames, logo.filename) == (
        2, (f"{LOGO}.1.rom", f"{LOGO}.2.rom"), "")
    assert (roms["bbc-basic_2"].parts, roms["bbc-basic_2"].part_filenames) == (0, ())


def test_a_rom_row_carries_what_a_tooltip_shows(run) -> None:
    rows = _rom_rows(run)
    if LOGO not in rows:
        pytest.skip(f"the server's library has no {LOGO}")
    logo = rows[LOGO]
    assert (logo["publisher"], logo["version"]) == ("Acornsoft", "1.0e")
    assert logo["description"].startswith("Acornsoft's Logo")
    assert list(logo) == ["id", "title", "kind", "description", "publisher", "version",
                          "usable", "reason", "writable", "socket", "parts"]
