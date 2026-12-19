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
from beebium.client.library import LibraryItemKind, LibraryItemOrigin
from beebium.client.exceptions import ServerNotFoundError
from beebium.client.installation import ServerInstallation

pytestmark = pytest.mark.smoke

MUSIC_SYSTEM = "hybrid-music-5000-system-4"
MUSIC_SYSTEM_TITLE = "Hybrid Music 5000 System Disc 4"
MUSIC_PRESET = "model-b-plus-128k-music-5000"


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
    # The Music 5000 disc needs the board, which a plain B+ lacks.
    music = _item(bbc_b_plus, MUSIC_SYSTEM)
    assert not music.usable
    assert music.reason == "Needs the Hybrid Music 5000 fitted."
    assert music.writable
    assert music.title == MUSIC_SYSTEM_TITLE
    assert music.origin is LibraryItemOrigin.BUILTIN


def test_could_fit_marks_what_the_machine_could_still_gain(bbc_b_plus: Beebium) -> None:
    # The Music 5000 disc wants a board the B+ could be fitted with.
    music = _item(bbc_b_plus, MUSIC_SYSTEM)
    assert not music.usable
    assert music.could_fit
    items = bbc_b_plus.library.items()
    # A usable item needs nothing, so nothing could be fitted for it; one
    # not offered on the model cannot be made usable at all.
    usable = [item for item in items if item.usable]
    assert usable, "the B+ can use some library item"
    assert not any(item.could_fit for item in usable)
    for item in items:
        if item.reason.startswith("Not offered on"):
            assert not item.could_fit, item.id


def test_a_borrowed_disc_is_this_users_working_copy(bbc_b_plus: Beebium,
                                                    user_dirpath: Path) -> None:
    item = _item(bbc_b_plus, MUSIC_SYSTEM)
    metadata = bbc_b_plus.disc.drive(0).insert_from_library(MUSIC_SYSTEM)
    assert metadata.name == item.title

    status = bbc_b_plus.disc.status.drives[0]
    assert status.library_id == MUSIC_SYSTEM
    assert status.library_title == item.title
    assert status.disc_name == item.title
    assert status.disc_url == MUSIC_SYSTEM

    copy_filepath = user_dirpath / "library" / "discs" / item.filename
    assert copy_filepath.is_file()
    assert hashlib.sha1(copy_filepath.read_bytes()).hexdigest() == item.sha1


def test_the_same_library_disc_cannot_be_in_both_drives(bbc_b_plus: Beebium) -> None:
    _item(bbc_b_plus, MUSIC_SYSTEM)
    bbc_b_plus.disc.drive(0).insert_from_library(MUSIC_SYSTEM)
    with pytest.raises(DiscError) as excinfo:
        bbc_b_plus.disc.drive(1).insert_from_library(MUSIC_SYSTEM)
    assert excinfo.value.kind is DiscErrorKind.LIBRARY_DISC_IN_OTHER_DRIVE
    assert f"{MUSIC_SYSTEM_TITLE} is already in drive 0." in str(excinfo.value)


def test_an_unknown_library_id_is_refused(bbc_b_plus: Beebium) -> None:
    with pytest.raises(DiscError) as excinfo:
        bbc_b_plus.disc.drive(0).insert_from_library("no-such-disc")
    assert excinfo.value.kind is DiscErrorKind.UNKNOWN_LIBRARY_DISC
    assert "There is no library disc called 'no-such-disc'." in str(excinfo.value)


def test_a_launch_disc_named_by_library_id_is_borrowed(
        run, user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    _skip_without_floppy(run, MUSIC_SYSTEM)
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--floppy", f"0:{MUSIC_SYSTEM}"]) as bbc:
            _item(bbc, MUSIC_SYSTEM)
            status = bbc.disc.status.drives[0]
            assert status.library_id == MUSIC_SYSTEM
            assert status.disc_url == MUSIC_SYSTEM
            assert (user_dirpath / "library" / "discs" / f"{MUSIC_SYSTEM}.ssd").is_file()
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_a_machine_with_no_disc_controller_can_use_no_library_disc(
        user_dirpath: Path, beebium_server_filepath: Path | None) -> None:
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b") as bbc:
            items = bbc.library.floppy_discs()
            if not items:
                pytest.skip("the server's library is empty")
            # `models` is judged first, so an item not offered on the model
            # gives that reason; every other item, the missing controller.
            for item in items:
                assert not item.usable
                assert item.reason in ("Not offered on the BBC Model B.",
                                       "This machine has no disc controller.")
            assert any(item.reason == "This machine has no disc controller." for item in items)
    except ServerNotFoundError as e:
        pytest.skip(str(e))


# ---------------------------------------------------------------------------
# A preset never borrows; a saved machine may
# ---------------------------------------------------------------------------

PRESET_REFUSAL = f"A preset names its disc file; '{MUSIC_SYSTEM}' is a library id."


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


def _skip_without_floppy(run, library_id: str) -> None:
    """Skip when the server's built-in floppy library has no `library_id`."""
    listed = run("--format", "jsonl", "list-library", "floppy-disc")
    ids = {json.loads(line)["id"] for line in listed.stdout.splitlines() if line}
    if library_id not in ids:
        pytest.skip(f"the server's library has no {library_id}")


def test_create_preset_refuses_a_library_id(run, tmp_path: Path) -> None:
    _skip_without_floppy(run, MUSIC_SYSTEM)
    result = run("create-preset", "--name", "Borrowing", "--floppy", f"0:{MUSIC_SYSTEM}",
                 "--output", tmp_path / "borrowing.beebium-preset")
    assert result.returncode != 0
    assert PRESET_REFUSAL in result.stderr
    assert not (tmp_path / "borrowing.beebium-preset").exists()


def test_a_preset_naming_a_library_id_is_refused_at_load(run, tmp_path: Path) -> None:
    _skip_without_floppy(run, MUSIC_SYSTEM)
    preset = _preset_naming(tmp_path / "borrowing", MUSIC_SYSTEM)
    result = run("start", "--preset", preset, "--port", "0", "--wait=api")
    assert result.returncode != 0
    assert PRESET_REFUSAL in result.stderr


def test_import_preset_refuses_a_library_id(run, tmp_path: Path) -> None:
    _skip_without_floppy(run, MUSIC_SYSTEM)
    preset = _preset_naming(tmp_path / "borrowing", MUSIC_SYSTEM)
    result = run("import-preset", preset)
    assert result.returncode != 0
    assert PRESET_REFUSAL in result.stderr


def test_a_saved_machine_launched_with_a_library_disc_borrows_it_again(
        run, user_dirpath: Path, beebium_server_filepath: Path | None, tmp_path: Path) -> None:
    _skip_without_floppy(run, MUSIC_SYSTEM)
    machine = tmp_path / "Borrower.beebium-machine"
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--floppy", f"0:{MUSIC_SYSTEM}"]) as bbc:
            _item(bbc, MUSIC_SYSTEM)
            bbc.run_until_or_timeout(lambda: False, 0.5, chunk_seconds=0.5)
            bbc.debugger.ensure_running()
            bbc.system.save_machine(machine)
        recorded = json.loads((machine / "preset.json").read_text())
        assert recorded["storage"]["floppy_drives"][0]["image_uri"] == MUSIC_SYSTEM
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus",
                     ["--machine", str(machine)]) as bbc:
            status = bbc.disc.status.drives[0]
            assert status.library_id == MUSIC_SYSTEM
            assert status.disc_url == MUSIC_SYSTEM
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
    item = _item(bbc_b_plus, MUSIC_SYSTEM)
    working = bbc_b_plus.disc.drive(0)
    working.insert_from_library(MUSIC_SYSTEM)
    own = working.save_copy(tmp_path / "own")
    assert own.name == item.filename.replace(MUSIC_SYSTEM, "own")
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
    _skip_without_floppy(run, MUSIC_SYSTEM)
    result = run("copy-from-library", MUSIC_SYSTEM, tmp_path / "mine")
    assert result.returncode == 0, result.stderr
    copy = Path(result.stdout.strip())
    assert copy == tmp_path / "mine.ssd"
    sha1 = hashlib.sha1(copy.read_bytes()).hexdigest()
    assert sha1 == "610adb59b970db94105bf303921bbb61d2eee97f"  # the master, as its sidecar says
    assert os.access(copy, os.W_OK)

    again = run("copy-from-library", MUSIC_SYSTEM, copy)
    assert again.returncode != 0
    assert f"{MUSIC_SYSTEM_TITLE} cannot be copied: destination already exists" in again.stderr
    assert run("copy-from-library", MUSIC_SYSTEM, copy, "--overwrite").returncode == 0

    wrong = run("copy-from-library", MUSIC_SYSTEM, tmp_path / "mine.dsd")
    assert wrong.returncode != 0
    assert "destination must end in .ssd" in wrong.stderr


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
    # Bank 10 named: part 2 goes to the nearest free bank below instead.
    apart = _rom_rows(run, "--sideways", f"slot=11:type=rom:image={LOGO}",
                      "--sideways", "slot=10:type=empty")
    assert apart[LOGO]["reason"] == "Already fitted."
    # The B+'s user sockets are banks 2-11 (14 and 15 hold MOS and BASIC and
    # cannot be emptied): with 2-10 named, no free bank is left for part 2.
    others = [arg for bank in range(2, 11) for arg in ("--sideways", f"slot={bank}:type=empty")]
    full = run("list-library", "rom", "--sideways", f"slot=11:type=rom:image={LOGO}", *others)
    assert full.returncode != 0
    assert ("Logo 1.0e, fitted from sideways bank 11, has no free sideways bank left for "
            "its part 2.") in full.stderr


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
                          "usable", "reason", "could_fit", "writable", "socket", "parts", "origin"]


# ---------------------------------------------------------------------------
# A preset's own library: the Music 5000 preset's Amplinex discs
# ---------------------------------------------------------------------------

AMPLINEX_IDS = [f"amplinex_{issue:03d}" for issue in range(1, 17)] + ["amplinex-music_001-005"]


@pytest.fixture
def music_5000(user_dirpath: Path, beebium_server_filepath: Path | None) -> Iterator[Beebium]:
    """A machine made from the Music 5000 preset, which carries a library."""
    try:
        with _launch(user_dirpath, beebium_server_filepath, "model-b-plus-128k",
                     ["--preset", MUSIC_PRESET]) as bbc:
            if not any(item.origin is LibraryItemOrigin.PRESET
                       for item in bbc.library.floppy_discs()):
                pytest.skip(f"the {MUSIC_PRESET} preset carries no library")
            yield bbc
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def test_the_preset_lists_its_own_discs_and_hides_the_built_in_ones(music_5000: Beebium) -> None:
    discs = music_5000.library.floppy_discs()
    assert [item.id for item in discs] == AMPLINEX_IDS
    assert all(item.origin is LibraryItemOrigin.PRESET for item in discs)
    assert all(item.usable for item in discs), [item.reason for item in discs]
    assert music_5000.library.items(LibraryItemKind.TAPE) == ()
    # ROMs are not hidden: the built-in ones follow the preset's own.
    roms = music_5000.library.items(LibraryItemKind.ROM)
    assert roms and all(item.origin is LibraryItemOrigin.BUILTIN for item in roms)


def test_the_presets_drive_1_disc_is_its_own_library_item(music_5000: Beebium) -> None:
    status = music_5000.disc.status.drives[1]
    assert status.library_id == "amplinex_001"
    assert status.library_title == "Amplinex 001"
    machine_dirpath = Path(music_5000.system.machine_dirpath)
    assert (machine_dirpath / "library" / "working-copies" / "amplinex_001.ssd").is_file()


def test_a_preset_library_disc_is_borrowed_into_the_machine_directory(
        music_5000: Beebium, user_dirpath: Path, tmp_path: Path) -> None:
    item = _item(music_5000, "amplinex_002")
    drive = music_5000.disc.drive(1)
    drive.eject(immediate=True)
    metadata = drive.insert_from_library("amplinex_002")
    assert metadata.name == "Amplinex 002"
    status = music_5000.disc.status.drives[1]
    assert status.library_id == "amplinex_002"
    assert status.library_title == "Amplinex 002"

    machine_dirpath = Path(music_5000.system.machine_dirpath)
    working_filepath = machine_dirpath / "library" / "working-copies" / item.filename
    assert hashlib.sha1(working_filepath.read_bytes()).hexdigest() == item.sha1
    # Not this user's: the per-user working copies are the built-in library's.
    assert not (user_dirpath / "library" / "discs" / item.filename).exists()

    copy = drive.save_copy(tmp_path / "mine")
    assert copy == tmp_path / "mine.ssd"
    assert hashlib.sha1(copy.read_bytes()).hexdigest() == item.sha1
    working_filepath.write_bytes(b"\0" * len(working_filepath.read_bytes()))
    assert drive.restore_original().name == "Amplinex 002"
    assert hashlib.sha1(working_filepath.read_bytes()).hexdigest() == item.sha1
    assert music_5000.disc.status.drives[1].library_id == "amplinex_002"


def test_a_saved_machine_made_from_the_preset_lists_its_library_again(
        music_5000: Beebium, user_dirpath: Path, beebium_server_filepath: Path | None,
        tmp_path: Path) -> None:
    machine = tmp_path / "Music.beebium-machine"
    music_5000.system.save_machine(machine)
    music_5000.close()
    assert sorted(p.stem for p in (machine / "library").glob("*.json")) == sorted(AMPLINEX_IDS)
    recorded = json.loads((machine / "preset.json").read_text())
    assert recorded["library"] == {"hide_builtin": ["floppy-disc", "tape"]}
    with _launch(user_dirpath, beebium_server_filepath, "model-b-plus-128k",
                 ["--machine", str(machine)]) as bbc:
        assert [item.id for item in bbc.library.floppy_discs()] == AMPLINEX_IDS
        assert bbc.disc.status.drives[1].library_id == "amplinex_001"


def _music_preset_rows(run_128k, *args: str) -> list[dict]:
    listed = run_128k("--format", "jsonl", "list-library", *args, "--preset", MUSIC_PRESET)
    assert listed.returncode == 0, listed.stderr
    return [json.loads(line) for line in listed.stdout.splitlines() if line]


@pytest.fixture
def run_128k(beebium_server_filepath: Path | None, user_dirpath: Path):
    """Run a B+ 128K server subcommand with a scratch per-user directory."""
    try:
        installation = (ServerInstallation.default() if beebium_server_filepath is None
                        else ServerInstallation.coerce(beebium_server_filepath))
        command = installation.command("model-b-plus-128k")
    except ServerNotFoundError as e:
        pytest.skip(str(e))

    def _run(*args: str | Path) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [*command, *map(str, args)], capture_output=True, text=True, timeout=120,
            env={**os.environ, "BEEBIUM_USER_DIRPATH": str(user_dirpath)})

    return _run


def test_list_library_with_a_preset_lists_its_items_first_with_their_origin(run_128k) -> None:
    rows = _music_preset_rows(run_128k)
    if not any(row["origin"] == "preset" for row in rows):
        pytest.skip(f"the {MUSIC_PRESET} preset carries no library")
    origins = [row["origin"] for row in rows]
    assert origins == sorted(origins, key=lambda origin: origin != "preset")
    assert [row["id"] for row in rows if row["origin"] == "preset"] == AMPLINEX_IDS
    assert not [row for row in rows
                if row["origin"] == "builtin" and row["kind"] in ("floppy-disc", "tape")]
    assert list(rows[0])[-1] == "origin"


def test_list_library_without_a_preset_lists_every_item_as_builtin(run) -> None:
    listed = run("--format", "jsonl", "list-library")
    assert listed.returncode == 0, listed.stderr
    rows = [json.loads(line) for line in listed.stdout.splitlines() if line]
    assert rows and {row["origin"] for row in rows} == {"builtin"}


def _blank_ssd() -> bytes:
    """An 80-track DFS disc with an empty catalogue."""
    data = bytearray(80 * 10 * 256)
    data[0x106] = 0x03  # the sector count, 800 = &320: its top two bits, boot option 0
    data[0x107] = 0x20  # and its low byte
    return bytes(data)


def _own_library_preset(dirpath: Path, item_id: str, title: str) -> Path:
    """A B+ preset carrying one disc of its own, named by its id in drive 0."""
    library = dirpath / "library"
    library.mkdir(parents=True)
    payload = _blank_ssd()
    (library / f"{item_id}.ssd").write_bytes(payload)
    (library / f"{item_id}.json").write_text(json.dumps({
        "schema": 1, "kind": "floppy-disc", "filename": f"{item_id}.ssd",
        "sha1": hashlib.sha1(payload).hexdigest(), "title": title, "publisher": "The test",
        "description": "A blank disc.", "source": "The test.", "licence": "The test's.",
        "requires": {"recording": "fm", "filing_system": "dfs"},
    }))
    (dirpath / "preset.json").write_text(json.dumps({
        "name": "Own library",
        "model": "model-b-plus",
        "storage": {"floppy_drives": [{"drive": 0, "image_uri": item_id}]},
    }))
    return dirpath


def test_a_preset_may_name_its_own_library_disc_by_id(run, tmp_path: Path) -> None:
    preset = _own_library_preset(tmp_path / "own", "blank_001", "Blank 001")
    listed = run("--format", "jsonl", "list-library", "floppy-disc", "--preset", preset)
    assert listed.returncode == 0, listed.stderr
    rows = [json.loads(line) for line in listed.stdout.splitlines() if line]
    assert rows[0]["id"] == "blank_001"
    assert rows[0]["origin"] == "preset"
    assert [row["origin"] for row in rows[1:]] == ["builtin"] * (len(rows) - 1)


def test_a_preset_item_with_a_built_in_id_takes_its_place(run, tmp_path: Path) -> None:
    _skip_without_floppy(run, MUSIC_SYSTEM)
    preset = _own_library_preset(tmp_path / "own", MUSIC_SYSTEM, "My system disc")
    listed = run("--format", "jsonl", "list-library", "floppy-disc", "--preset", preset)
    assert listed.returncode == 0, listed.stderr
    rows = [json.loads(line) for line in listed.stdout.splitlines() if line]
    assert [(row["id"], row["origin"]) for row in rows if row["id"] == MUSIC_SYSTEM] == [
        (MUSIC_SYSTEM, "preset")]
    assert (f"Note: the machine's library item {MUSIC_SYSTEM} (My system disc) takes the "
            f"place of the built-in {MUSIC_SYSTEM_TITLE}.") in listed.stderr


def test_create_preset_carries_a_library_and_names_its_item_by_id(run, tmp_path: Path) -> None:
    source = _own_library_preset(tmp_path / "own", "blank_001", "Blank 001")
    output = tmp_path / "made"
    result = run("create-preset", "--name", "Made", "--library", source / "library",
                 "--floppy", "0:blank_001", "--hide-builtin-library", "tape,floppy-disc",
                 "--output", output, "--unpack")
    assert result.returncode == 0, result.stderr
    assert sorted(p.name for p in (output / "library").iterdir()) == [
        "blank_001.json", "blank_001.ssd"]
    document = json.loads((output / "preset.json").read_text())
    assert document["storage"]["floppy_drives"] == [{"drive": 0, "image_uri": "blank_001"}]
    assert document["library"] == {"hide_builtin": ["floppy-disc", "tape"]}
    listed = run("--format", "jsonl", "list-library", "--preset", output)
    assert listed.returncode == 0, listed.stderr
    rows = [json.loads(line) for line in listed.stdout.splitlines() if line]
    assert [(row["id"], row["origin"]) for row in rows if row["kind"] != "rom"] == [
        ("blank_001", "preset")]


def test_create_preset_refuses_an_unsound_library_item(run, tmp_path: Path) -> None:
    source = _own_library_preset(tmp_path / "own", "blank_001", "Blank 001")
    (source / "library" / "blank_001.ssd").write_bytes(b"changed")
    result = run("create-preset", "--name", "Made", "--library", source / "library",
                 "--output", tmp_path / "made.beebium-preset")
    assert result.returncode != 0
    assert ("The library item blank_001 cannot be carried, because its sha1 is not its "
            "payload's.") in result.stderr


def test_hide_builtin_library_refuses_an_unknown_kind(run) -> None:
    result = run("list-library", "--hide-builtin-library", "floppy-disc,cartridge")
    assert result.returncode != 0
    assert ("'cartridge' is not a library kind; the kinds are floppy-disc, tape and rom."
            in result.stderr)
