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

"""Installs Panos 1.40 on a blank Winchester disc image, as its user would have done.

The product is discs/library/panos-1_40-winchester-30mb.dat and its .dsc: the committed image is
what Beebium ships, and this program is the record of how it was made. It drives a headless Model
B+ with the Acorn 32016 Co-Processor, DFS 2.26, ADFS 1.40 and one floppy drive, types the commands
the Cambridge Co-Processor User Guide gives, and changes the floppies in discs/library/ when the
installer needs the next. From the checkout's root, with the server built:

    uv run --project clients/beebium-python-client python packaging/discs/build-panos-image.py WORK_DIRPATH

WORK_DIRPATH must not exist. The image, its .dsc and transcript.txt, everything that was on the
screen, are left there; copy the image to discs/library/ when the transcript has been read.

The options make other discs. One for the Cambridge Workstation (ACW 443), which Beebium does not
ship yet, would be made on its own board and drive (an Adaptec ACB-4000 with 615 cylinders, 4 heads
and 33 sectors a track) with the ADFS it shipped with:

    ... build-panos-image.py WORK_DIRPATH --image-id panos-1_40-winchester-20mb \
        --geometry 615x4x33 --adfs acorn-adfs_1_30.rom --tube=--tube-acw-32016

The procedure is the User Guide's sections 3.2 (start Panos, set the date), 3.4 (Panos onto the
ADFS) and 5.1.2 to 8.1.2 (the languages), with one difference: section 3.4 says to press RETURN
after changing disc 1 for disc 2, but disc 1's own closing text says to give the Install command
again, and that is what works. Panos is restarted from the Winchester after disc 2, as that disc
asks, so the later discs are installed with dfs:Install.

The date is fixed, because Panos stamps the files that it writes: the languages' checks compile and
link a program each and leave the results in $.PanosTests. Two runs still differ in a few bytes: some
of those stamps, which are to a hundredth of a second, come out a tick or so apart.
"""
import argparse
import shutil
import sys
from pathlib import Path

from beebium.client import Beebium
from oaknut.adfs import ADFS

REPO_DIRPATH = Path(__file__).resolve().parents[2]
LIBRARY_DIRPATH = REPO_DIRPATH / "discs" / "library"
IMAGE_ID = "panos-1_40-winchester-30mb"
DISC_IDS = [
    "panos-1_40-disc-1-startup-and-utilities",
    "panos-1_40-disc-2-system",
    "panos-1_40-disc-3-fortran-77",
    "panos-1_40-disc-4-iso-pascal",
    "panos-1_40-disc-5-c",
    "panos-1_40-disc-6-cambridge-lisp",
    "panos-1_40-disc-7-welcome",
]
# The Acorn Winchester Disc 130's drive, a Rodime RO203E. 33 sectors a track is what Beebium's
# hard discs and their .dsc files use.
CYLINDERS, HEADS, SECTORS_PER_TRACK = 640, 6, 33
# After every date on the discs. The clock restarts at CTRL-BREAK, so it is set again, later.
FIRST_DATE, SECOND_DATE = "1-dec-86 12:00", "1-dec-86 14:00"
CHUNK_SECONDS = 0.2
PROMPT = "->"


class Operator:
    """Types at the machine and reads its screen, keeping a transcript of everything seen."""

    def __init__(self, bbc, transcript_filepath):
        self._bbc = bbc
        self._transcript_filepath = transcript_filepath
        self._seen = []
        self.transcript = []

    def screen(self):
        text = self._bbc.video.screen_text(search="aligned").text
        lines = [line.rstrip() for line in text.splitlines() if line.strip()]
        if lines:
            lines[-1] = lines[-1].rstrip("_ ")  # the flashing cursor
        return [line for line in lines if line]

    def _record(self, lines):
        """Adds what is new on the screen, which is what follows its overlap with the last one."""
        if lines == self._seen:
            return False
        settled = self._seen[:-1]  # the last line may have been half written
        for start in range(len(settled) + 1):
            overlap = settled[start:]
            if lines[:len(overlap)] == overlap:
                break
        if not overlap and settled:
            self.transcript.append("[[ screen changed completely ]]")
        if self._seen and self.transcript:
            if overlap or not settled:
                self.transcript.pop()
        self.transcript.extend(lines[len(overlap):])
        self._seen = lines
        return True

    def run_until(self, condition, emulated_seconds, what):
        """Runs until condition(screen) has held, with the screen still, for a second."""
        still = 0.0

        def settled():
            nonlocal still
            lines = self.screen()
            still = 0.0 if self._record(lines) else still + CHUNK_SECONDS
            return still >= 1.0 and condition(lines)

        done = self._bbc.run_until_or_timeout(
            settled, emulated_seconds=emulated_seconds, chunk_seconds=CHUNK_SECONDS)
        self._transcript_filepath.write_text("\n".join(self.transcript) + "\n", encoding="utf-8")
        if not done:
            raise SystemExit(f"{what}: timed out. On the screen:\n" + "\n".join(self.screen()))

    def command(self, text, then=PROMPT, emulated_seconds=60.0):
        """Types a command, runs it to the prompt that should follow it, and returns what it printed.

        Nothing here waits in the host's time, so that every run gives the machine the same thing at
        the same moment."""
        print(f"{self._seen[-1]} {text}", flush=True)
        start = len(self.transcript)
        self._bbc.keyboard.type(text + "\n")
        self.run_until(lambda lines: at_prompt(lines, then), emulated_seconds, text)
        return self.transcript[max(0, start - 1):]

    def change_disc(self, disc_filepath):
        print(f"[{disc_filepath.stem}]", flush=True)
        drive = self._bbc.disc.drive(0)
        if drive.status.disc is not None:
            drive.eject(immediate=True)
        drive.insert(disc_filepath, write_protect=True)
        self.transcript.insert(len(self.transcript) - 1, f"[[ {disc_filepath.stem} in drive 0 ]]")


def at_prompt(lines, prompt):
    """A bare prompt on the last line."""
    return bool(lines) and lines[-1] == prompt


def need(lines, text):
    if not any(text in line for line in lines):
        raise SystemExit(f"expected {text!r} in:\n" + "\n".join(lines))


def install(bbc, disc_filepaths, transcript_filepath):
    user = Operator(bbc, transcript_filepath)
    user.run_until(lambda lines: at_prompt(lines, "*"), 30.0, "Pandora")

    # User Guide 3.2: start Panos from disc 1, and set the date.
    user.command("DISC", then="*")
    user.change_disc(disc_filepaths[0])
    start_panos(user, FIRST_DATE)

    # 3.4: Panos itself, discs 1 and 2. Part 2 ends by checking the installation.
    user.command("Install ADFS", emulated_seconds=900.0)
    user.change_disc(disc_filepaths[1])
    need(user.command("Install ADFS", emulated_seconds=900.0), "Panos now installed on ADFS")

    # "Complete the installation check by rebooting the installed software."
    bbc.debugger.ensure_running()
    bbc.keyboard.ctrl_break()
    user.run_until(lambda lines: at_prompt(lines, "*") and "Pandora" in lines[0], 30.0, "CTRL-BREAK")
    user.command("ADFS", then="*")
    start_panos(user, SECOND_DATE)

    # 5.1.2 to 8.1.2 and 3.2.3: the languages and the Welcome programs.
    for disc_filepath in disc_filepaths[2:]:
        user.change_disc(disc_filepath)
        need(user.command("dfs:Install ADFS", emulated_seconds=1800.0), "now installed on ADFS")

    need(user.command("$.PanosTests.check", emulated_seconds=300.0), "Panos installation check completed")
    user.command("cat adfs::0.$ -depth 4 -full", emulated_seconds=300.0)
    user.command(".quit", then="*")


def start_panos(user, date):
    user.command("Panos", emulated_seconds=120.0)
    need(user.command(f"Set date {date}"), "Date set to")


def geometry(text):
    """CxHxS, as 640x6x33."""
    try:
        cylinders, heads, sectors_per_track = (int(part) for part in text.split("x"))
    except ValueError:
        raise argparse.ArgumentTypeError(f"{text!r} is not CxHxS, as 640x6x33") from None
    return cylinders, heads, sectors_per_track


def main():
    parser = argparse.ArgumentParser(description="Install Panos 1.40 on a blank Winchester image.")
    parser.add_argument("work_dirpath", type=Path, help="a new directory for the image and transcript")
    parser.add_argument("--server", type=Path,
                        default=REPO_DIRPATH / "build" / "src" / "server" / "beebium-model-b-plus")
    parser.add_argument("--image-id", default=IMAGE_ID, help=f"the image's name (default {IMAGE_ID})")
    parser.add_argument("--geometry", type=geometry, default=(CYLINDERS, HEADS, SECTORS_PER_TRACK),
                        metavar="CxHxS", help="cylinders, heads and sectors a track "
                        f"(default {CYLINDERS}x{HEADS}x{SECTORS_PER_TRACK})")
    parser.add_argument("--adfs", default="acorn-adfs_1_40.rom",
                        help="the ADFS ROM, a file in roms/ (default acorn-adfs_1_40.rom)")
    parser.add_argument("--tube", default="--tube-32016",
                        help="the server's flag for the second processor (default --tube-32016)")
    arguments = parser.parse_args()
    cylinders, heads, sectors_per_track = arguments.geometry
    work_dirpath = arguments.work_dirpath.resolve()
    work_dirpath.mkdir()
    disc_filepaths = [Path(shutil.copy(LIBRARY_DIRPATH / f"{disc_id}.dsd", work_dirpath))
                      for disc_id in DISC_IDS]
    image_filepath = work_dirpath / f"{arguments.image_id}.dat"
    with ADFS.create_file(image_filepath, cylinders=cylinders, heads=heads,
                          sectors_per_track=sectors_per_track, title="Panos 1.40"):
        pass
    # DFS above ADFS, the reverse of the shipped preset on purpose: the installation starts from floppies.
    machine = ["--acorn-scsi", "--scsi-hdd", f"0:{image_filepath}",
               "--sideways", "slot=11:type=rom:image=acorn-dfs_2_26.rom",
               "--sideways", f"slot=9:type=rom:image={REPO_DIRPATH / 'roms' / arguments.adfs}",
               arguments.tube]
    with Beebium.launch(server=arguments.server, variant="model-b-plus", extra_args=machine,
                        startup_timeout=20.0, extra_env={"BEEBIUM_NO_PACING": "1"}) as bbc:
        install(bbc, disc_filepaths, work_dirpath / "transcript.txt")
    for disc_filepath, disc_id in zip(disc_filepaths, DISC_IDS, strict=True):
        if disc_filepath.read_bytes() != (LIBRARY_DIRPATH / f"{disc_id}.dsd").read_bytes():
            raise SystemExit(f"the installation wrote to {disc_id}")
        disc_filepath.unlink()
    print(f"wrote {image_filepath}")


if __name__ == "__main__":
    sys.exit(main())
