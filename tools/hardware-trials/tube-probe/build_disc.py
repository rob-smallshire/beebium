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

"""Build tube-probe-trials.ssd, the bootable Master 128 Tube probe trial disc.

Each program (TUBE.bas, T1.bas, T2.bas) has COMMON.bas appended, is
tokenised with oaknut-basic and put on a fresh DFS image with oaknut-disc,
alongside a !BOOT that chains TUBE, with the boot option set to EXEC.

Usage: build_disc.py [OUTPUT_DIRPATH]   (default: the current directory)

Needs only the Python standard library and uvx on the PATH.
"""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCE_DIRPATH = Path(__file__).resolve().parent
PROGRAM_NAMES = ["TUBE", "T1", "T2"]
COMMON_FILENAME = "COMMON.bas"
BOOT_FILENAME = "BOOT.txt"
SSD_FILENAME = "tube-probe-trials.ssd"
TITLE = "TUBE PROBE"
# 12.10.0 is the first release that writes the DFS catalogue in descending
# start-sector order; with earlier ones a *SAVE on the BBC overwrites a file.
OAKNUT_DISC = ["uvx", "--from", "oaknut-disc>=12.10.0", "oaknut-disc"]
OAKNUT_BASIC = ["uvx", "oaknut-basic"]
LOAD_ADDRESS = "0x1900"
EXEC_ADDRESS = "0x8023"


def run(args):
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f"Command failed: {' '.join(args)}\n{result.stdout}{result.stderr}")
    return result.stdout


def read_ascii(filepath):
    data = filepath.read_bytes()
    bad = [i for i, b in enumerate(data) if b > 0x7E or (b < 0x20 and b not in (0x0A, 0x0D))]
    if bad:
        sys.exit(f"{filepath.name} is not 7-bit printable ASCII (byte offset {bad[0]}).")
    return data.decode("ascii")


def line_numbers(text):
    return [int(line.split(None, 1)[0]) for line in text.splitlines() if line.strip()]


def combined_source(program_name, common_text):
    text = read_ascii(SOURCE_DIRPATH / f"{program_name}.bas")
    if max(line_numbers(text)) >= min(line_numbers(common_text)):
        sys.exit(f"{program_name}.bas uses a line number that clashes with {COMMON_FILENAME}.")
    return text.rstrip("\n") + "\n" + common_text


def check_first_line(tokenised):
    """TUBE's first line sits at PAGE (&0E00). The Break test was designed when
    Beebium reset the 6845 at Break, so that the external probe's second read
    returned the byte at &0E02 or &0E03 (raster 2 or 3): the line number's low
    byte or the line length. Both must have bit 0 clear for the workspace fill
    alone to decide Break test B. The check keeps the disc as the testers have
    it."""
    if tokenised[2] & 1 or tokenised[3] & 1:
        sys.exit(f"TUBE's first line has number low byte &{tokenised[2]:02X} and length "
                 f"&{tokenised[3]:02X}; both must be even. Lengthen or shorten its REM.")


def build(output_dirpath):
    if shutil.which("uvx") is None:
        sys.exit("uvx was not found on the PATH; install uv first.")
    output_dirpath.mkdir(parents=True, exist_ok=True)
    ssd_filepath = output_dirpath / SSD_FILENAME
    if ssd_filepath.exists():
        ssd_filepath.unlink()
    common_text = read_ascii(SOURCE_DIRPATH / COMMON_FILENAME)

    with tempfile.TemporaryDirectory() as work_dirname:
        work_dirpath = Path(work_dirname)
        run([*OAKNUT_DISC, "create", str(ssd_filepath), "--title", TITLE])
        for name in PROGRAM_NAMES:
            source_filepath = work_dirpath / f"{name}.bas"
            source_filepath.write_text(combined_source(name, common_text), encoding="ascii")
            tokenised_filepath = work_dirpath / f"{name}.tok"
            run([*OAKNUT_BASIC, "tokenise", str(source_filepath), str(tokenised_filepath)])
            print(f"{name:5} {tokenised_filepath.stat().st_size:6d} bytes tokenised")
            if name == "TUBE":
                check_first_line(tokenised_filepath.read_bytes())
            run([*OAKNUT_DISC, "put", "--load", LOAD_ADDRESS, "--exec", EXEC_ADDRESS,
                 f"{ssd_filepath}:$.{name}", str(tokenised_filepath)])
        boot_text = read_ascii(SOURCE_DIRPATH / BOOT_FILENAME)
        boot_filepath = work_dirpath / "BOOT.bin"
        boot_filepath.write_bytes(boot_text.replace("\r\n", "\n").replace("\n", "\r").encode("ascii"))
        run([*OAKNUT_DISC, "put", "--meta-format", "none", f"{ssd_filepath}:$.!BOOT", str(boot_filepath)])
        run([*OAKNUT_DISC, "opt", str(ssd_filepath), "3"])
    print(f"Built {ssd_filepath}")
    return ssd_filepath


def main():
    build(Path(sys.argv[1]) if len(sys.argv) > 1 else Path.cwd())


if __name__ == "__main__":
    main()
