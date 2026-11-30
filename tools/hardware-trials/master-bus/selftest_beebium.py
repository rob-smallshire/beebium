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

"""Run the whole trial disc on a Beebium Master 128, as a tester would.

Copies the disc and starts it. The master-128 preset's CMOS says ADFS, so it
types *DISC and CHAIN"MASTER", as a tester with ADFS configured would. It
answers N to "is anything plugged in?", waits for the summary screen, ejects
the disc so the results are flushed, and prints the summary. The copy is left
for decode_results.py.

These are real measurements of Beebium's model, not made-up data.

Run with the Python client's environment, from the repository root:

    cd clients/beebium-python-client
    uv run python ../../tools/hardware-trials/master-bus/selftest_beebium.py \\
        DISC_FILEPATH OUTPUT_DISC_FILEPATH [PRESET]

PRESET is master-128 (MOS 3.20, the default) or master-128-mos-3-50.
"""

import shutil
import sys
from pathlib import Path

from beebium.client import Beebium
from beebium.client.installation import ServerInstallation
from beebium.client.pytest_plugin import resolve_preset

WAITING = 0x8F
PROMPT_ID = 0x8E
ANSWERS = {1: "N"}  # anything plugged into a cartridge socket or the 1 MHz bus?
START = '*DISC\rCHAIN"MASTER"\r'
BUDGET_SECONDS = 600.0


def screen(bbc):
    try:
        return bbc.video.screen_text().text.rstrip()
    except Exception as error:  # the log is a convenience only
        return f"(screen unreadable: {error})"


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    preset_name = sys.argv[3] if len(sys.argv) == 4 else "master-128"
    source_filepath = Path(sys.argv[1]).resolve()
    disc_filepath = Path(sys.argv[2]).resolve()
    shutil.copyfile(source_filepath, disc_filepath)

    preset = resolve_preset(preset_name, server=ServerInstallation.default(), variant="master-128")
    with Beebium.launch(variant="master-128", preset=preset,
                        extra_args=["--floppy", f"0:{disc_filepath}"]) as bbc:
        drive = bbc.disc.drive(0)
        peek = bbc.memory.address.peek
        bus = bbc.memory.address.bus
        bbc.system.set_speed_multiplier(0.0)
        bbc.run_for_emulated_seconds(3)
        bus[WAITING] = 0
        bbc.debugger.ensure_running()
        bbc.keyboard.type(START)

        while True:
            ok = bbc.run_until_or_timeout(lambda: peek[WAITING] in (1, 4, 5),
                                          emulated_seconds=BUDGET_SECONDS)
            if not ok:
                sys.exit(f"Timed out waiting for the disc. Screen:\n{screen(bbc)}")
            state = peek[WAITING]
            if state == 4:
                break
            if state == 5:
                bbc.debugger.ensure_running()
                bbc.run_for_emulated_seconds(1)
                sys.exit(f"The disc stopped. Screen:\n{screen(bbc)}")
            bus[WAITING] = 0
            bbc.debugger.ensure_running()
            answer = ANSWERS[peek[PROMPT_ID]]
            print(f"question {peek[PROMPT_ID]} -> {answer}", flush=True)
            bbc.keyboard.type(answer)

        print(screen(bbc))
        bbc.debugger.ensure_running()
        drive.eject()
        if not drive.wait_for_eject(timeout=60):
            sys.exit("The disc did not eject.")
    print(f"Results are on {disc_filepath}")


if __name__ == "__main__":
    main()
