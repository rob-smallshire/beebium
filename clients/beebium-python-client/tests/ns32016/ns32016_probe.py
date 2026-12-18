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

"""Runs the ns32k-probe programs under the plugin and reads back their results files.

The probes ran on a real Acorn 32016 second processor, and the results are in the ns32k-probe
checkout, NS32K_PROBE_DIRPATH or ~/Code/ns32k-probe. Nothing is written there: programs, discs and
results go to the test's own folder. Only the exact programs that ran on the board are used, checked
by SHA-256, because results of different builds cannot be compared.
"""
import hashlib
import io
import os
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

from beebium.client.screen import read_mode7_screen, screen_contains

import ns32016_host as host

CHECKOUT_DIRPATH = Path(os.environ.get("NS32K_PROBE_DIRPATH") or Path.home() / "Code" / "ns32k-probe")
RESULTS_DIRPATH = CHECKOUT_DIRPATH / "results"
# PROBE and PROBE5 were not kept beside their results; this commit builds both exactly.
REBUILD_COMMIT = "206ce43"
PROGRAM_SHA256 = {
    "PROBE": "b955d26e44a198e02264301e55776fb728dbaf5b02cb240b2d063fc03ed07a6a",
    "PROBE5": "36ae9df329342d3c7fcccfaa552d88a4f92ec05e3ea24b0b5c2a42c87a6f355d",
    "PROBE6": "3fda0a88ceb1b3a1610a6f7d7b4c04c25c19d84049a7382ef72a83c6d67f0621",
}
LOAD_ADDRESS = 0x1000
SECTOR_BYTES, DISC_SECTORS = 256, 800  # an 80-track single-sided DFS disc


def _tool_filepath(name):
    """A program in the checkout's own virtual environment, run directly so that uv changes nothing."""
    folder, suffix = ("Scripts", ".exe") if sys.platform == "win32" else ("bin", "")
    filepath = CHECKOUT_DIRPATH / ".venv" / folder / (name + suffix)
    if not filepath.is_file():
        host.missing(f"no {filepath}: clone ns32k-probe and run `uv sync` there")
    return filepath


def need_checkout():
    if not RESULTS_DIRPATH.is_dir():
        host.missing(f"no ns32k-probe results at {RESULTS_DIRPATH}: set NS32K_PROBE_DIRPATH")


def _checked(name, program):
    assert hashlib.sha256(program).hexdigest() == PROGRAM_SHA256[name], (
        f"this {name} is not the build that ran on the board")
    return program


def program_from_zip(name, zip_filepath):
    need_checkout()
    with zipfile.ZipFile(zip_filepath) as archive:
        return _checked(name, archive.read(name))


def rebuilt_program(name, builder, work_dirpath):
    """The program as REBUILD_COMMIT builds it, with the checkout's panasm. `builder` is the function
    in that commit's ns32k_probe.build."""
    need_checkout()
    python_filepath = _tool_filepath("python")
    source_dirpath = Path(work_dirpath) / "probe-source"
    built_dirpath = Path(work_dirpath) / "probe-built"
    try:
        archive = subprocess.run(["git", "-C", str(CHECKOUT_DIRPATH), "archive", REBUILD_COMMIT, "src"],
                                 capture_output=True, check=True, timeout=60).stdout
        with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
            tar.extractall(source_dirpath, filter="data")
        subprocess.run(
            [str(python_filepath), "-c",
             "import sys; from pathlib import Path; from ns32k_probe import build;"
             f"build.{builder}(Path(sys.argv[1]))", str(built_dirpath)],
            env={**os.environ, "PYTHONPATH": str(source_dirpath / "src"), "PYTHONDONTWRITEBYTECODE": "1"},
            capture_output=True, text=True, check=True, timeout=300)
    except (OSError, subprocess.SubprocessError) as error:
        host.missing(f"cannot rebuild {name} at {REBUILD_COMMIT}: {error} {getattr(error, 'stderr', '')}")
    return _checked(name, (built_dirpath / name).read_bytes())


def write_probe_disc(ssd_filepath, name, program):
    """A new DFS disc holding just the program. Always a new one: a probe carries on from any results
    file it finds, which would mix two runs."""
    sectors = bytearray(DISC_SECTORS * SECTOR_BYTES)
    sectors[0x008:0x010] = name.ljust(7).encode("ascii") + b"$"
    sectors[0x105] = 8  # one file, eight bytes of catalogue
    sectors[0x106], sectors[0x107] = DISC_SECTORS >> 8, DISC_SECTORS & 0xFF
    start, length = 2, len(program)
    sectors[0x108:0x110] = (LOAD_ADDRESS.to_bytes(2, "little") * 2 + (length & 0xFFFF).to_bytes(2, "little")
                            + bytes([(length >> 16) << 4 | start >> 8, start & 0xFF]))
    sectors[start * SECTOR_BYTES:start * SECTOR_BYTES + length] = program
    Path(ssd_filepath).write_bytes(sectors)


def read_disc_file(ssd_filepath, name):
    """A file's bytes, from the DFS catalogue."""
    data = Path(ssd_filepath).read_bytes()
    for at in range(8, 8 + data[0x105], 8):
        if data[at:at + 7].decode("latin-1").rstrip() == name:
            entry = data[0x100 + at:0x108 + at]
            length = entry[4] | entry[5] << 8 | (entry[6] >> 4 & 3) << 16
            start = (entry[7] | (entry[6] & 3) << 8) * SECTOR_BYTES
            return data[start:start + length]
    raise KeyError(f"no file {name!r} on {ssd_filepath}")


# A probe prints something for each test, at most some tens of emulated seconds apart.
STUCK_SECONDS = 120.0


def _run_once(bbc, name, screen, emulated_seconds):
    """Starts the program at Pandora's prompt and runs it until it finishes (True), or until it is
    stuck, when nothing new has appeared for STUCK_SECONDS or it has started itself again (False)."""
    assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                    emulated_seconds=30.0), screen()
    bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
    bbc.keyboard.type("*DISC\n")
    bbc.run_until_or_timeout(lambda: False, emulated_seconds=2.0)
    bbc.keyboard.type(f"{name}\n")
    used, unchanged, last, step = 0.0, 0.0, "", 10.0
    while used < emulated_seconds and unchanged < STUCK_SECONDS:
        if bbc.run_until_or_timeout(lambda: screen_contains(bbc, "inished"), emulated_seconds=step,
                                    chunk_seconds=1.0):
            return True
        used += step
        now = screen()
        if now.count("probe (PROBE") > 1:
            return False
        unchanged = unchanged + step if now == last else 0.0
        last = now
    return False


def run_probe(name, program, results_name, work_dirpath, emulated_seconds, starts=1, progress=print):
    """Runs the program to its end on a Master 128, as the board's own host was, from DFS in the
    Master's MOS 3.20, and returns the path of its results file. The program is started by typing
    its name alone, as the tester did, because it records the registers it was entered with.

    `starts` is how many times it may be started. Some of PROBE6's tests crash the real machine, so
    its instructions are to press BREAK and start it again; it then skips the test it died in."""
    host.need_extension()
    ssd_filepath = Path(work_dirpath) / f"{name}.ssd"
    write_probe_disc(ssd_filepath, name, program)
    with host.launch(["--floppy", f"0:{ssd_filepath}"] + host.tube_args(), variant="master-128") as bbc:
        def screen():
            return "\n".join(line.rstrip() for line in read_mode7_screen(bbc) if line.strip())

        for start in range(1, starts + 1):
            finished = _run_once(bbc, name, screen, emulated_seconds)
            progress(f"--- {name}, start {start}\n{screen()}")
            if finished or start == starts:
                break
            bbc.debugger.ensure_running()
            bbc.keyboard.press_break()
            bbc.run_until_or_timeout(lambda: False, emulated_seconds=1.0)
        bbc.run_until_or_timeout(lambda: False, emulated_seconds=5.0)  # back to the prompt
        assert finished, f"{name} did not finish in {starts} starts\n{screen()}"
    results_filepath = Path(work_dirpath) / results_name
    results_filepath.write_bytes(read_disc_file(ssd_filepath, results_name))
    return results_filepath


def probe_tool(*arguments):
    """The checkout's ns32k-probe command, returning what it prints."""
    done = subprocess.run([str(_tool_filepath("ns32k-probe")), *map(str, arguments)],
                          capture_output=True, text=True, timeout=120, encoding="utf-8")
    assert done.returncode == 0, done.stderr
    return done.stdout
