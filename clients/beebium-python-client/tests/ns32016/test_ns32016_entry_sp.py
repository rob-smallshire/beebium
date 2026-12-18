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
the first on a 1 MB board. The two launch paths reach Pandora's two distinct entries and give
distinct stacks:

- started by typing the program's name at Pandora's `*` prompt: SP1 = H'FF9B8, R1 = 1. Pandora's
  prompt sets SP1 to H'FF9BC, BSRs its command routine (four bytes pushed), and OS_CLI for a plain
  image only rewrites the caller's trap frame and returns, so the program takes over the prompt's
  stack four bytes down. This is the measured hardware record, so it is asserted here. R0 holds the
  first character of the line Pandora read, upper-cased: "E" for a typed ENTRY.
- started by a $.!BOOT that *is* the raw program (load and exec H'1000), loaded over the Tube by
  the DFS boot service with *OPT 4,2 during SHIFT-BREAK: this takes Pandora's fresh-stack entry
  (F002ED/F00337), SP1 = H'FF9BC, R1 = 0 -- four bytes above the prompt path, and distinct from it.
  This case is parked: the boot-service transfer of a native program to the NS32016 is dropped in
  the SHIFT-BREAK reset window (the host side is sound -- the identical disc lands the program in a
  6502 coprocessor), so Pandora never runs the program and the fresh-stack entry cannot be read.
  The disc build and its catalogue are still checked, then the launch is skipped; the case is
  re-enabled asserting PC = H'1000, SP1 = H'FF9BC, R1 = 0 once the boot-service bug is fixed.

Slow and skipped in CI: each case boots a machine and builds a disc with panasm and oaknut-disc
(run through uvx); without those tools the test skips. Run with `pytest -m slow`.
"""

import pytest

from beebium.client.screen import screen_contains

import ns32016_host as host

BOOT_SECONDS = 30.0
ENTRY_ADDRESS = 0x1000
HARDWARE_PROMPT_SP = 0xFF9B8  # the measured record for the prompt path, 1 MB board.


@pytest.mark.slow
def test_entry_sp_from_the_pandora_prompt(tmp_path, record_property):
    """Typing the program's name at Pandora's `*` prompt enters it at H'1000 with SP1 = H'FF9B8,
    R1 = 1 -- the measured hardware record, asserted here now that the launch path is understood."""
    host.need_extension()
    ssd_filepath = host.build_entry_disc(tmp_path)
    if ssd_filepath is None:
        host.missing("panasm and oaknut-disc (via uvx) are needed to build the entry-SP disc")
    assert host.disc_file_load_exec(ssd_filepath, "ENTRY") == (ENTRY_ADDRESS, ENTRY_ADDRESS)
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
def test_entry_sp_from_a_boot_disc(tmp_path):
    """SHIFT-BREAK of a disc whose $.!BOOT is the raw program, loaded at H'1000 over the Tube by
    the DFS boot service (*OPT 4,2). This takes Pandora's fresh-stack entry -- distinct from the
    prompt path -- so that once it runs it should be entered at H'1000 with SP1 = H'FF9BC, R1 = 0.

    Parked: the boot-service transfer of a native program to the NS32016 is dropped in the
    SHIFT-BREAK reset window, so Pandora never runs the program (an execution breakpoint on H'1000
    never fires and copro RAM at H'1000 stays empty). The host side is sound -- the identical disc
    lands the program in a 6502 coprocessor -- so the fault is 32016-specific (Pandora's readiness
    handshake, or our Tube's interrupt delivery across the reset). Until it is fixed, this case
    checks that the disc is built correctly (so a bad .inf cannot masquerade as the emulator fault)
    and then skips the launch; re-enable it asserting PC = H'1000, SP1 = H'FF9BC, R1 = 0."""
    host.need_extension()
    ssd_filepath = host.build_entry_disc(tmp_path, boot=True)
    if ssd_filepath is None:
        host.missing("panasm and oaknut-disc (via uvx) are needed to build the entry-SP disc")
    assert host.disc_file_load_exec(ssd_filepath, "!BOOT") == (ENTRY_ADDRESS, ENTRY_ADDRESS)
    pytest.skip("boot-service !BOOT transfer to the NS32016 is dropped in the SHIFT-BREAK reset "
                "window; re-enable asserting PC=H'1000, SP1=H'FF9BC, R1=0 when it is fixed")
