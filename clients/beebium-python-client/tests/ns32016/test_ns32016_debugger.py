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

"""The coprocessor's debugger through Beebium's client: watchpoints, and the execution-state sequence
number. Every run and every stop advances the sequence, whether or not an instruction runs between them, because wait_for_stop(since=)
tells a new stop from an old one by it alone. Says what the plugin does; not evidence of what a
32016 board does.
"""
import contextlib

from beebium.client.screen import read_mode7_screen, screen_contains

import ns32016_host as host

BOOT_SECONDS = 30.0


@contextlib.contextmanager
def _at_the_prompt():
    """Pandora idling at its prompt: the host stopped, the coprocessor not stopped by itself."""
    host.need_extension()
    if not host.dfs_filepath().is_file():
        host.missing(f"no DFS ROM at {host.dfs_filepath()}: set BEEBIUM_ROM_DIR")
    with host.launch(host.host_args() + host.tube_args()) as bbc:
        booted = bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Pandora 32000 V2.00"),
                                          emulated_seconds=BOOT_SECONDS)
        assert booted, "\n".join(read_mode7_screen(bbc))
        yield bbc, bbc.connect_coprocessor()


def test_wait_for_stop_sees_a_breakpoint_at_the_current_instruction():
    """stop_at_current stops the coprocessor again before anything runs. The clock not moving shows
    that this is the case tested: only the run and the stop can have advanced the sequence."""
    with _at_the_prompt() as (bbc, copro):
        copro.debugger.stop()
        pc = copro.cpu.registers["PC"]
        copro.debugger.add_breakpoint(pc)
        before = copro.debugger.get_state()
        bbc.debugger.run(run_counterpart=True, stop_at_current=True)
        event = copro.debugger.wait_for_stop(since=before.sequence, timeout=10.0)
        assert event.state.sequence > before.sequence
        assert event.state.cycle_count == before.cycle_count
        assert event.message.startswith("breakpoint")
        assert copro.cpu.registers["PC"] == pc


def test_a_stop_advances_the_sequence_with_no_instruction_run():
    """With the host stopped the coprocessor has no time to run in. The first stop may still complete
    an instruction that was waiting for a Tube cycle, so it is the second that only a stop counts."""
    with _at_the_prompt() as (_, copro):
        first = copro.debugger.stop()
        second = copro.debugger.stop()
        assert not second.is_running
        assert second.cycle_count == first.cycle_count
        assert second.sequence > first.sequence


def test_register_and_memory_writes_advance_the_sequence():
    with _at_the_prompt() as (_, copro):
        before = copro.debugger.stop()
        copro.cpu.update(R7=0x12345678)
        after_register = copro.debugger.get_state()
        assert after_register.sequence > before.sequence
        copro.memory.region("ram").bus.write(0x2000, b"\x5A")
        assert copro.debugger.get_state().sequence > after_register.sequence


LOOP_ADDRESS, STORE_ADDRESS = 0x2000, 0x3000
STORE_LOOP = bytes([
    0x57, 0x05, 0xC0, 0x00, 0x30, 0x00,  # 2000 MOVD R0,@H'3000
    0xEA, 0x7A,                          # 2006 BR   H'2000
])


def test_a_write_watchpoint_stops_after_the_store_in_a_run_and_in_a_step():
    """The stop names the address and the value written, with PC at the next instruction. A step of
    several instructions reports the same and ends at the store."""
    with _at_the_prompt() as (bbc, copro):
        copro.debugger.stop()
        copro.memory.region("ram").bus.write(LOOP_ADDRESS, STORE_LOOP)
        copro.cpu.update(PC=LOOP_ADDRESS, R0=0x44332211)
        copro.debugger.add_watchpoint(STORE_ADDRESS, STORE_ADDRESS + 4, "write")
        before = copro.debugger.get_state()
        bbc.debugger.run(run_counterpart=True)
        event = copro.debugger.wait_for_stop(since=before.sequence, timeout=10.0)
        assert event.message == "write watchpoint at $3000 = $11"
        assert copro.cpu.registers["PC"] == LOOP_ADDRESS + 6
        assert copro.memory.region("ram").peek.read(STORE_ADDRESS, 4) == bytes([0x11, 0x22, 0x33, 0x44])
        [watchpoint] = copro.debugger.list_watchpoints()
        assert watchpoint.hit_count == 1

        bbc.debugger.ensure_stopped()
        copro.debugger.step(5)  # the branch, then the store, where it ends
        assert copro.debugger.get_state().halt_reason == "write watchpoint at $3000 = $11"
        assert copro.cpu.registers["PC"] == LOOP_ADDRESS + 6
        [watchpoint] = copro.debugger.list_watchpoints()
        assert watchpoint.hit_count == 2


# Where Pandora V2.00 keeps the line typed at its prompt, on a 1 MB board: found by comparing RAM
# before and after typing one. The host edits the line, so nothing arrives until RETURN.
LINE_BUFFER = 0xFFF18


def test_watchpoints_follow_a_typed_line_into_and_out_of_pandoras_buffer():
    """The same byte watched for the write that stores the line and then for the read that looks at
    it: each stop gives the character, and Pandora carries on after both, to look for
    the command on a disc that is not there."""
    with _at_the_prompt() as (bbc, copro):
        stored = copro.debugger.add_watchpoint(LINE_BUFFER, LINE_BUFFER + 1, "write")
        before = copro.debugger.get_state()
        bbc.debugger.run()
        bbc.keyboard.type("HELLO\n")
        event = copro.debugger.wait_for_stop(since=before.sequence, timeout=30.0)
        assert event.message == "write watchpoint at $FFF18 = $48"

        stored.remove()
        copro.debugger.add_watchpoint(LINE_BUFFER, LINE_BUFFER + 1, "read")
        before = copro.debugger.get_state()
        copro.debugger.run()
        event = copro.debugger.wait_for_stop(since=before.sequence, timeout=30.0)
        assert event.message == "read watchpoint at $FFF18 = $48"

        copro.debugger.clear_watchpoints()
        copro.debugger.run()
        assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, "Disc fault"),
                                        emulated_seconds=10.0), "\n".join(read_mode7_screen(bbc))


def test_run_to_cycle_stops_while_the_pc_is_above_64_kb():
    """Pandora idles in its ROM at F00000, far above the 6502's 64 KB, and run_to_cycle's breakpoint
    must cover the whole of the 32016's address space to stop it there."""
    with _at_the_prompt() as (bbc, copro):
        copro.debugger.stop()
        assert copro.cpu.registers["PC"] >= 0x10000
        target = copro.debugger.cycle_count + 6000
        state = copro.debugger.run_to_cycle(
            target, clock_hz=6_000_000, wall_timeout=10.0, stop_counterpart=True,
            resume=lambda: bbc.debugger.run(run_counterpart=True))
        assert state.cycle_count >= target
        assert copro.cpu.registers["PC"] >= 0x10000
