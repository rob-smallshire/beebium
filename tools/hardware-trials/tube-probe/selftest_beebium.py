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

Copies the disc and starts it. The master-128 preset's CMOS says ADFS and
TUBE, so it types *DISC and CHAIN "TUBE", as a tester with ADFS configured
would. It answers N to "is anything fitted?" and Y to "run test 3?", and
presses SHIFT+BREAK when asked. When the machine hangs in the Tube host, it
does what the screen tells the tester to: switch off and on (a power-on
reset). After each Break it types *DISC and CHAIN "TUBE" again, since ADFS
does not boot the DFS disc. Ejects the disc at the end so the results are
flushed, and prints the summary screen. The copy is left for
decode_results.py.

These are real measurements of Beebium's model, not made-up data.

Run with the Python client's environment, from the repository root:

    cd clients/beebium-python-client
    uv run python ../../tools/hardware-trials/tube-probe/selftest_beebium.py \
        DISC_FILEPATH OUTPUT_DISC_FILEPATH
"""

import shutil
import sys
from pathlib import Path

from beebium.client import Beebium
from beebium.client.installation import ServerInstallation
from beebium.client.pytest_plugin import resolve_preset

WAITING = 0x8F
PROMPT_ID = 0x8E
ANSWERS = {1: "N", 2: "Y"}  # anything fitted? run test 3?
RESTART = '*DISC\rCHAIN"TUBE"\r'
TUBE_PRESENT = 0x27A
BUDGET_SECONDS = 300.0


def screen(bbc):
    try:
        return bbc.video.screen_text().text.rstrip()
    except Exception as error:  # the log is a convenience only
        return f"(screen unreadable: {error})"


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source_filepath = Path(sys.argv[1]).resolve()
    disc_filepath = Path(sys.argv[2]).resolve()
    shutil.copyfile(source_filepath, disc_filepath)

    preset = resolve_preset("master-128", server=ServerInstallation.default(), variant="master-128")
    with Beebium.launch(variant="master-128", preset=preset,
                        extra_args=["--floppy", f"0:{disc_filepath}"]) as bbc:
        drive = bbc.disc.drive(0)
        peek = bbc.memory.address.peek
        bus = bbc.memory.address.bus
        bbc.system.set_speed_multiplier(0.0)
        bbc.run_for_emulated_seconds(3)
        bus[WAITING] = 0
        bbc.debugger.ensure_running()
        bbc.keyboard.type(RESTART)

        breaks = 0
        while True:
            ok = bbc.run_until_or_timeout(lambda: peek[WAITING] in (1, 2, 4, 5),
                                          emulated_seconds=BUDGET_SECONDS)
            if not ok:
                sys.exit(f"Timed out waiting for the disc. Screen:\n{screen(bbc)}")
            state = peek[WAITING]
            if state == 4:
                break
            if state == 5:
                sys.exit(f"The disc stopped. Screen:\n{screen(bbc)}")
            bus[WAITING] = 0
            bbc.debugger.ensure_running()
            if state == 1:
                answer = ANSWERS[peek[PROMPT_ID]]
                print(f"question {peek[PROMPT_ID]} -> {answer}", flush=True)
                bbc.keyboard.type(answer)
                continue
            breaks += 1
            print(f"Break test {breaks}: SHIFT+BREAK", flush=True)
            bbc.keyboard.shift_break()
            bbc.run_for_emulated_seconds(4)
            if peek[TUBE_PRESENT]:
                print(f"  hung: &027A={peek[TUBE_PRESENT]:#04x} PC={bbc.cpu.registers.pc:#06x};"
                      " switching off and on", flush=True)
                bbc.debugger.reset()
                bbc.debugger.ensure_running()
                bbc.run_for_emulated_seconds(3)
            else:
                print("  came through", flush=True)
            bbc.run_for_emulated_seconds(3)
            bus[WAITING] = 0
            bbc.debugger.ensure_running()
            bbc.keyboard.type(RESTART)

        print(screen(bbc))
        bbc.debugger.ensure_running()
        drive.eject()
        if not drive.wait_for_eject(timeout=60):
            sys.exit("The disc did not eject.")
    print(f"Results are on {disc_filepath}")


if __name__ == "__main__":
    main()
