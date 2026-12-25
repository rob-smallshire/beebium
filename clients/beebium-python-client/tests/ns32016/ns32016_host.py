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


def _need_tool(package):
    """Skips the test unless uvx can provide the package: the disc tools are developer tools, not a
    test dependency. Python is run in the package's environment, not the tool itself, so only a
    package that cannot be had skips, and a tool that is there but broken is left to fail."""
    try:
        subprocess.run(["uvx", "--from", package, "python", "-c", ""],
                       capture_output=True, text=True, timeout=180, check=True)
    except FileNotFoundError:
        missing(f"uvx (from uv) was not found. It is needed to run {package}.")
    except subprocess.TimeoutExpired:
        missing(f"uvx did not provide {package} within 180 seconds.")
    except subprocess.CalledProcessError as error:
        missing(f"uvx could not provide {package}. It said:\n{error.stderr}")


def _run_tool(package, *arguments, cwd):
    """Runs a package's tool of the same name, and fails the test if the tool fails."""
    command = ["uvx", "--from", package, package, *arguments]
    try:
        result = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired as error:
        stderr = error.stderr or b""  # bytes here, whatever text= says
        if isinstance(stderr, bytes):
            stderr = stderr.decode("utf-8", "replace")
        pytest.fail(f"`{' '.join(command)}` did not finish within 180 seconds. It said:\n{stderr}")
    if result.returncode != 0:
        pytest.fail(f"`{' '.join(command)}` failed with exit code {result.returncode}. "
                    f"It said:\n{result.stderr}")


def build_entry_disc(tmp_dirpath, boot=False):
    """Assembles entry.s (a 2-byte program at H'1000) with panasm and puts it on a DFS SSD with
    oaknut-disc, both run through uvx, and returns the SSD path. The test skips if the tools cannot
    be had, and fails if one of them fails. With boot, the program is the disc's $.!BOOT instead,
    with *OPT 4,2, so SHIFT-BREAK launches it."""
    _need_tool("panasm")
    _need_tool("oaknut-disc")
    work = Path(tmp_dirpath)
    build = work / "build"
    files = work / "files"
    build.mkdir(parents=True, exist_ok=True)
    files.mkdir(parents=True, exist_ok=True)
    # panasm writes its output beside the source, so assemble a copy in a build directory (not the
    # committed entry.s in the test tree), then put only the program and its .inf on the disc.
    shutil.copy(ENTRY_SOURCE_FILEPATH, build / "entry.s")
    _run_tool("panasm", "asm", "entry.s", "--name", "ENTRY", cwd=build)
    if boot:
        # The program itself is $.!BOOT, loaded at H'1000 over the Tube during the DFS boot service
        # call with *OPT 4,2. That takes Pandora's fresh-stack entry, not the * prompt the typed
        # path uses (the research peer, 18 Dec 2026); a *OPT 4,3 !BOOT that *RUNs the program would be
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
    _run_tool("oaknut-disc", "create", str(ssd_filepath), "--geometry", "40t-ss",
              "--title", "NS32016", cwd=work)
    _run_tool("oaknut-disc", "import", str(ssd_filepath), str(files),
              "--meta-format", "inf-trad", cwd=work)
    if boot:
        _run_tool("oaknut-disc", "opt", str(ssd_filepath), "2", cwd=work)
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
