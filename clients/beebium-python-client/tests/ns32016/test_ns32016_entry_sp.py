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

"""The stack pointer the NS32016 is entered with when Pandora runs a program loaded at H'1000.

The research peer (ns32k-research) settled the two values from the ROM, and the hardware recorded
the first on a 1 MB board:

- started by typing the program's name at Pandora's `*` prompt: SP1 = H'FF9B8, R1 = 1. Pandora's
  prompt sets SP1 to H'FF9BC, BSRs its command routine (four bytes pushed), and OS_CLI for a plain
  image only rewrites the caller's trap frame and returns, so the program takes over the prompt's
  stack four bytes down. This is the measured hardware record, so it is asserted here.
- started by a !BOOT during SHIFT-BREAK: the ROM reading predicts a fresh stack, SP1 = H'FF9BC,
  R1 = 0 (F002ED/F00337). This was never measured on hardware, so it is recorded, not asserted;
  and a DFS !BOOT that *RUNs the program goes through the `*` prompt (its first character is `*`),
  so this path records what our core and the ROM do together, marked emulated.

R0 holds the first character of the line Pandora read (upper-cased): "E" for a typed ENTRY, "*"
for a !BOOT that typed "*RUN ENTRY".

Slow and skipped in CI: each case boots a machine and builds a disc with panasm and oaknut-disc
(run through uvx); without those tools the test skips. Run with `pytest -m slow`.
"""

import pytest

from beebium.client.screen import screen_contains

import ns32016_host as host

BOOT_SECONDS = 30.0
ENTRY_ADDRESS = 0x1000
HARDWARE_PROMPT_SP = 0xFF9B8  # the measured record for the prompt path, 1 MB board.


def _entry_registers(bbc):
    """Breakpoints the coprocessor at the program's entry (H'1000) and returns its registers there.
    The host must be running so the launch the caller set up reaches the coprocessor."""
    copro = bbc.connect_coprocessor()
    copro.debugger.add_breakpoint(ENTRY_ADDRESS)
    before = copro.debugger.get_state()
    bbc.debugger.run()
    copro.debugger.wait_for_stop(timeout=BOOT_SECONDS, since=before.sequence)
    return copro.cpu.registers


@pytest.mark.slow
def test_entry_sp_from_the_pandora_prompt(tmp_path, record_property):
    """Typing the program's name at Pandora's `*` prompt enters it at H'1000 with SP1 = H'FF9B8,
    R1 = 1 -- the measured hardware record, asserted here now that the launch path is understood."""
    host.need_extension()
    ssd_filepath = host.build_entry_disc(tmp_path)
    if ssd_filepath is None:
        host.missing("panasm and oaknut-disc (via uvx) are needed to build the entry-SP disc")
    args = ["--fdc", "acorn-1770", "--floppy", f"0:{ssd_filepath}"] + host.tube_args()
    with host.launch(args) as bbc:
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                        emulated_seconds=BOOT_SECONDS)
        bbc.run_until_or_timeout(lambda: False, emulated_seconds=3.0)  # let the * prompt come up
        copro = bbc.connect_coprocessor()
        copro.debugger.add_breakpoint(ENTRY_ADDRESS)
        before = copro.debugger.get_state()
        bbc.debugger.run()
        bbc.keyboard.type("ENTRY\r")
        copro.debugger.wait_for_stop(timeout=BOOT_SECONDS, since=before.sequence)
        regs = copro.cpu.registers
        record_property("entry_sp", hex(regs["SP"]))
        record_property("entry_r0", hex(regs["R0"]))
        record_property("entry_r1", regs["R1"])
        print(f"[entry-SP prompt] PC={regs['PC']:#x} SP={regs['SP']:#x} "
              f"R0={regs['R0']:#x} R1={regs['R1']}")
        assert regs["PC"] == ENTRY_ADDRESS
        assert regs["R1"] == 1
        assert regs["SP"] == HARDWARE_PROMPT_SP


@pytest.mark.slow
def test_entry_sp_from_a_boot_disc(tmp_path, record_property):
    """SHIFT-BREAK of a disc whose !BOOT *RUNs the program. Recorded, not asserted against a number:
    the hardware never measured this, and a DFS !BOOT *RUN goes through the `*` prompt (R0 = "*")
    rather than the ROM's fresh-stack boot entry, so the value is evidence of what our core and
    Pandora V2.00 do together (emulated)."""
    host.need_extension()
    ssd_filepath = host.build_entry_disc(tmp_path, boot=True)
    if ssd_filepath is None:
        host.missing("panasm and oaknut-disc (via uvx) are needed to build the entry-SP disc")
    args = ["--fdc", "acorn-1770", "--floppy", f"0:{ssd_filepath}", "--auto-boot"] + host.tube_args()
    with host.launch(args, start_stopped=True) as bbc:
        regs = _entry_registers(bbc)
        record_property("entry_sp_emulated", hex(regs["SP"]))
        record_property("entry_r0", hex(regs["R0"]))
        record_property("entry_r1", regs["R1"])
        print(f"[entry-SP !BOOT, emulated] PC={regs['PC']:#x} SP={regs['SP']:#x} "
              f"R0={regs['R0']:#x} R1={regs['R1']}")
        assert regs["PC"] == ENTRY_ADDRESS  # mechanics only: control reaches the program's entry.
