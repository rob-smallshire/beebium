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

"""Drives a Beebium server with the Acorn 32016 Co-Processor plugin, for the Python tests.

Nothing is discovered: the server under test is always named. A result here says what Beebium's
server does with the plugin; it is not evidence of what a real 32016 board does. Paths go to this
module through configure(), from conftest.py, never into os.environ, so a value set here cannot
reach every other server the pytest run launches.
"""
import hashlib
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from beebium.client import Beebium

# The panasm source the entry-SP test assembles (a 2-byte NS32016 program at H'1000).
ENTRY_SOURCE_FILEPATH = Path(__file__).resolve().parent / "entry.s"

# The plugin's directory in the checkout, and the firmware it ships.
PLUGIN_FOLDER = Path(__file__).resolve().parents[4] / "src" / "extensions" / "acorn-32016-coprocessor"
MANIFEST = PLUGIN_FOLDER / "manifest.json"
ROMS_FOLDER = PLUGIN_FOLDER / "roms"
# The bundled Pandora images, with the SHA-256 Rob approved for shipping (the brief of 18 Dec 2026).
BUNDLED_PANDORA = {
    "acorn-pandora_0_61.rom": "d16832e4d9edf32b7c823fb9df4a5e1629fc588fc102b0e8455bdef9905cab15",
    "acorn-pandora_1_00.rom": "20756de1013856e9f581ddbc8490428d02c304572681ca059249081c42c04889",
    "acorn-pandora_2_00.rom": "81460fc6b4596e0811afbed4a038ce84da30dd1d1ce6195ad3dee1091d626bbb",
}
DEFAULT_PANDORA = "acorn-pandora_2_00.rom"  # the measured board's ROM; the only one analysed.
HOST_VARIANT = "model-b-plus"  # the shipped preset's host; any host with a filing system boots the banner.

# Set by configure(), from conftest.py, before any test uses them.
SERVER = ""
ROMS = Path()  # the host's ROM folder (DFS and friends).
SERVER_ENV = {"BEEBIUM_NO_PACING": "1"}  # full speed; emulated time is what the tests count.


def configure(server_filepath, rom_dirpath):
    """The server under test (or None), and the host's ROM folder."""
    global SERVER, ROMS
    ROMS = Path(rom_dirpath)
    SERVER = "" if server_filepath is None else str(server_filepath)


def dfs_filepath():
    return ROMS / "acorn-dfs_2_26.rom"


def missing(why):
    """A test that cannot run says why. NS32016_REQUIRE_ALL makes that a failure, on the model of
    Beebium's BEEBIUM_REQUIRE_MDNS; otherwise a skip, as Beebium's fixtures do."""
    if "NS32016_REQUIRE_ALL" in os.environ:
        pytest.fail(f"skipped under NS32016_REQUIRE_ALL: {why}")
    pytest.skip(why)


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def server(*arguments):
    """Runs the server under test with the given subcommand and returns the finished process. The
    one multi-call executable needs the model as its first argument; a per-model link does not, so
    prepend the host variant only when the executable is the bare beebium-server dispatcher."""
    command = [SERVER]
    if Path(SERVER).name in ("beebium-server", "beebium-server.exe"):
        command.append(HOST_VARIANT)
    return subprocess.run([*command, *arguments], capture_output=True, text=True, timeout=30)


def extension_available():
    """True once this server carries the plugin: the board, the core and the beebium/ Tube side are
    all built, so the shared plugin is deployed beside the server and list-extensions shows it. The
    board slice builds first, so until the Tube side lands the server tests skip here."""
    try:
        return "tube-32016" in server("list-extensions").stdout
    except Exception:
        return False


def need_extension():
    if not Path(SERVER).is_file():
        missing(f"no server at {SERVER!r}: build first, or give --beebium-server")
    if not extension_available():
        missing("this server has no tube-32016 extension yet (the plugin's Tube side lands in phase 4)")


def host_args(variant=HOST_VARIANT):
    """A host with a filing system, so its Tube client code boots the coprocessor's banner. A
    Master 128 carries DFS and ADFS in its MOS and a 1770 of its own, so it needs nothing; a Model B
    has no filing system of its own and a Model B+ has an integral DFS, but giving both the 1770 DFS
    in a sideways slot is harmless and boots either."""
    if variant == "master-128":
        return []
    return ["--fdc", "acorn-1770", "--sideways", f"slot=14:type=rom:image={dfs_filepath()}"]


def tube_args(*settings):
    """--tube-32016 with any extra settings; the ROM defaults to the bundled Pandora V2.00."""
    return ["--tube-32016", ":".join(settings)] if settings else ["--tube-32016"]


def launch(extra_args, variant=HOST_VARIANT, **options):
    return Beebium.launch(server=SERVER, variant=variant, extra_args=extra_args,
                          startup_timeout=20.0, extra_env=SERVER_ENV, **options)


def _run_tool(command, cwd):
    """Runs a build tool, returning True on success. Any failure -- the tool missing, a non-zero
    exit, a timeout -- returns False so the caller skips rather than fails: panasm and oaknut-disc
    are developer tools, not a test dependency."""
    try:
        subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=180, check=True)
        return True
    except (OSError, subprocess.SubprocessError):
        return False


def build_entry_disc(tmp_dirpath, boot=False):
    """Assembles entry.s (a 2-byte program at H'1000) with panasm and puts it on a DFS SSD with
    oaknut-disc, both run through uvx. Returns the SSD path, or None when the tools are not there or
    fail (the caller skips). With boot, the disc also gets a !BOOT that *RUNs ENTRY and *OPT4,3, so
    SHIFT-BREAK launches the program."""
    if shutil.which("uvx") is None:
        return None
    work = Path(tmp_dirpath)
    build = work / "build"
    files = work / "files"
    build.mkdir(parents=True, exist_ok=True)
    files.mkdir(parents=True, exist_ok=True)
    # panasm writes its output beside the source, so assemble a copy in a build directory (not the
    # committed entry.s in the test tree), then put only the program and its .inf on the disc.
    shutil.copy(ENTRY_SOURCE_FILEPATH, build / "entry.s")
    if not _run_tool(["uvx", "panasm", "asm", "entry.s", "--name", "ENTRY"], build):
        return None
    if boot:
        # The program itself is $.!BOOT, loaded at H'1000 over the Tube during the DFS boot service
        # call with *OPT 4,2. That takes Pandora's fresh-stack entry, not the * prompt the typed
        # path uses (ns32k-research, 18 Dec 2026); a *OPT 4,3 !BOOT that *RUNs the program would be
        # the prompt path instead.
        #
        # The .inf line needs all three fields -- name, load, exec AND length. oaknut-disc's
        # inf-trad import silently sets load and exec to 0 if the length field is missing (a
        # two-field line, however it is spaced or terminated), which looks exactly like a program
        # loaded at address 0; the length is the size of the assembled program.
        program = (build / "entry").read_bytes()
        shutil.copy(build / "entry", files / "!BOOT")
        (files / "!BOOT.inf").write_text(
            f"!BOOT    00001000 00001000 {len(program):08X}\n")
    else:
        shutil.copy(build / "entry", files / "entry")
        shutil.copy(build / "entry.inf", files / "entry.inf")
    ssd_filepath = work / ("entryboot.ssd" if boot else "entry.ssd")
    oaknut = ["uvx", "--from", "oaknut-disc", "oaknut-disc"]
    if not _run_tool(oaknut + ["create", str(ssd_filepath), "--format", "ssd",
                               "--tracks", "40", "--title", "NS32016"], work):
        return None
    if not _run_tool(oaknut + ["import", str(ssd_filepath), str(files),
                               "--meta-format", "inf-trad"], work):
        return None
    if boot and not _run_tool(oaknut + ["opt", str(ssd_filepath), "2"], work):
        return None
    return ssd_filepath


def disc_file_load_exec(ssd_filepath, name):
    """Returns (load, exec) from the DFS catalogue entry for `name` on a single-sided SSD, so a test
    can confirm the addresses it meant to build before it trusts a launch (a bad .inf must not be
    able to masquerade as an emulator fault). The DFS catalogue holds names in sector 0 and the
    matching load/exec/length/start in sector 1, eight bytes each, with the high address bits packed
    into byte 6."""
    data = Path(ssd_filepath).read_bytes()
    for slot in range(31):
        base = 0x008 + slot * 8
        entry_name = bytes(data[base:base + 7]).decode("latin1").strip()
        if entry_name != name:
            continue
        a = data[0x108 + slot * 8:0x108 + slot * 8 + 8]
        packed = a[6]
        load = (a[0] | a[1] << 8) | (((packed >> 2) & 3) << 16)
        exec_ = (a[2] | a[3] << 8) | (((packed >> 6) & 3) << 16)
        return load, exec_
    raise KeyError(f"no file {name!r} in the catalogue of {ssd_filepath}")
