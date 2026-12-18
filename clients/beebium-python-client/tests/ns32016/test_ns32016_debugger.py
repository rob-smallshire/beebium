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

"""The coprocessor's execution-state sequence number, through Beebium's client. Every run and every
stop advances it, whether or not an instruction runs between them, because wait_for_stop(since=)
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
