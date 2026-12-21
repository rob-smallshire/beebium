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

"""Integration tests for the debugger over gRPC from Python.

Exercises breakpoints, watchpoints, conditional expressions, hit counts,
event streaming, and execution control against a live beebium server.
Each test gets a fresh BBC Micro instance via the ``bbc`` fixture.
"""

from __future__ import annotations

import time

import grpc
import pytest

from beebium.client import Beebium
from beebium.client._proto import debugger_pb2
from beebium.client.cpu import Registers, StatusRegister
from beebium.client.debugger import (
    Breakpoint,
    ExecutionState,
    ExecutionStateEvent,
    ExecutionWaitTimeout,
    Watchpoint,
    WatchpointAction,
    WatchpointHitInfo,
    WatchpointWrite,
)
from beebium.client.exceptions import DebuggerError, InvalidConditionError


def run_and_wait_for_stop(bbc: Beebium) -> ExecutionStateEvent:
    """Resume and wait for the next stop, race-free (delegates to the client)."""
    return bbc.debugger.run_and_wait_for_stop()


def plant_and_run_from(bbc: Beebium, code: bytes, org: int = 0x0400) -> None:
    """Plant machine code at ``org`` and prepare the CPU to execute it.

    Resets the machine (which leaves it paused at an instruction boundary),
    writes the code, and sets PC to the code origin. The machine is left
    stopped, ready for breakpoint setup and ``run()``.
    """
    bbc.debugger.reset()
    # reset() leaves machine paused at a clean instruction boundary (cycle 7)
    for i, byte in enumerate(code):
        bbc.memory.address.bus[org + i] = byte
    bbc.cpu.pc = org


# ============================================================================
# Execution control
# ============================================================================


class TestExecutionControl:
    def test_stop_and_resume(self, bbc):
        state = bbc.debugger.stop()
        assert not state.is_running
        bbc.debugger.run()
        assert bbc.debugger.is_running

    def test_step_instruction(self, stopped_bbc):
        result = stopped_bbc.debugger.step(1)
        assert result.success
        assert result.instructions_executed == 1
        assert result.cycles_executed > 0

    def test_step_onto_a_watchpoint_ends_there_and_reports_it(self, stopped_bbc):
        bbc = stopped_bbc
        plant_and_run_from(bbc, bytes([0xA9, 0x42, 0x8D, 0x00, 0x30, 0xEA]), 0x2000)  # LDA #&42 : STA &3000 : NOP
        before = bbc.debugger.get_state()
        with bbc.debugger.watchpoint(0x3000, 0x3001, "write") as watchpoint:
            result = bbc.debugger.step(3)
            assert result.instructions_executed == 2
            assert result.state.halt_reason == "write watchpoint at $3000 = $42"
            assert bbc.cpu.pc == 0x2005
            # The stop is there for a client that waits for one, and later calls answer.
            assert bbc.debugger.wait_for_stop(since=before.sequence).message == result.state.halt_reason
            assert bbc.debugger.list_watchpoints()[0].hit_count == 1
            assert watchpoint.id == bbc.debugger.list_watchpoints()[0].id
            assert bbc.debugger.step(1).instructions_executed == 1

    def test_step_cycles(self, stopped_bbc):
        result = stopped_bbc.debugger.step_cycles(10)
        assert result.success
        assert result.cycles_executed == 10

    def test_reset(self, bbc):
        bbc.debugger.reset()
        state = bbc.debugger.get_state()
        assert not state.is_running  # reset leaves machine paused


# ============================================================================
# Breakpoints -- unconditional
# ============================================================================


class TestBreakpoints:
    def test_add_and_list(self, bbc):
        bp_id = bbc.debugger.add_breakpoint(0x1000)
        assert bp_id.id > 0
        bps = bbc.debugger.list_breakpoints()
        assert len(bps) == 1
        assert bps[0].address == 0x1000

    def test_add_returns_bound_breakpoint(self, bbc):
        """add_breakpoint returns a Breakpoint carrying its config."""
        bp = bbc.debugger.add_breakpoint(0x1000, condition="A == 0x42")
        assert isinstance(bp, Breakpoint)
        assert bp.address == 0x1000
        assert bp.condition == "A == 0x42"
        assert bp.enabled is True

    def test_breakpoint_remove_method(self, bbc):
        """Breakpoint.remove() removes it from the emulator."""
        bp = bbc.debugger.add_breakpoint(0x2000)
        assert bp.remove() is True
        assert len(bbc.debugger.list_breakpoints()) == 0

    def test_breakpoint_disable_enable_methods(self, bbc):
        """Breakpoint.disable()/enable() toggle the live breakpoint."""
        bp = bbc.debugger.add_breakpoint(0x3000)
        bp.disable()
        assert bbc.debugger.list_breakpoints()[0].enabled is False
        bp.enable()
        assert bbc.debugger.list_breakpoints()[0].enabled is True

    def test_context_manager_yields_breakpoint(self, bbc):
        """The breakpoint context manager yields a Breakpoint and cleans up."""
        with bbc.debugger.breakpoint(0x4000, condition="X == 1") as bp:
            assert isinstance(bp, Breakpoint)
            assert bp.address == 0x4000
        assert len(bbc.debugger.list_breakpoints()) == 0

    def test_remove(self, bbc):
        bp_id = bbc.debugger.add_breakpoint(0x2000)
        assert bbc.debugger.remove_breakpoint(bp_id)
        assert len(bbc.debugger.list_breakpoints()) == 0

    def test_list_includes_condition_and_hit_count(self, bbc):
        """List returns condition, stop_counterpart, and live hit count."""
        # LDX #0; .loop: INX; JMP loop
        code = bytes([0xA2, 0x00, 0xE8, 0x4C, 0x02, 0x04])
        plant_and_run_from(bbc, code)
        bp_id = bbc.debugger.add_breakpoint(
            0x0402,
            condition="hits == 3",
            stop_counterpart=True,
        )

        # Run until the breakpoint fires (3rd hit)
        run_and_wait_for_stop(bbc)

        bps = bbc.debugger.list_breakpoints()
        assert len(bps) == 1
        bp = bps[0]
        assert bp.id == bp_id.id
        assert bp.address == 0x0402
        assert bp.condition == "hits == 3"
        assert bp.stop_counterpart is True
        assert bp.hit_count == 3

        bbc.debugger.clear_breakpoints()

    def test_clear(self, bbc):
        for addr in [0x1000, 0x2000, 0x3000]:
            bbc.debugger.add_breakpoint(addr)
        removed = bbc.debugger.clear_breakpoints()
        assert removed == 3
        assert len(bbc.debugger.list_breakpoints()) == 0

    def test_breakpoint_stops_at_address(self, bbc):
        """Plant 6502 code and verify breakpoint stops at the right PC."""
        # LDA #$42; STA $0500; NOP
        code = bytes([0xA9, 0x42, 0x8D, 0x00, 0x05, 0xEA])
        plant_and_run_from(bbc, code)
        bp_id = bbc.debugger.add_breakpoint(0x0405)
        event = run_and_wait_for_stop(bbc)
        assert not event.state.is_running
        regs = bbc.cpu.registers
        assert regs.a == 0x42
        bbc.debugger.remove_breakpoint(bp_id)

    def test_run_to_with_condition(self, bbc):
        """run_to accepts a breakpoint condition and removes it afterward."""
        # LDX #0; .loop: INX; JMP loop
        code = bytes([0xA2, 0x00, 0xE8, 0x4C, 0x02, 0x04])
        plant_and_run_from(bbc, code)
        state = bbc.debugger.run_to(0x0402, condition="X == 5")
        assert not state.is_running
        assert bbc.cpu.registers.x == 5
        assert len(bbc.debugger.list_breakpoints()) == 0


# ============================================================================
# Conditional breakpoints
# ============================================================================


class TestConditionalBreakpoints:
    def test_condition_on_register(self, bbc):
        """Breakpoint fires only when A == 0x42."""
        # LDX #0; .loop: LDA $040B,X; INX; CPX #4; BNE loop; NOP; .table: $10,$42,$99,$FF
        code = bytes(
            [
                0xA2,
                0x00,  # LDX #0
                0xBD,
                0x0B,
                0x04,  # LDA $040B,X
                0xE8,  # INX
                0xE0,
                0x04,  # CPX #4
                0xD0,
                0xF8,  # BNE loop (-8 -> $0402)
                0xEA,  # NOP
                0x10,
                0x42,
                0x99,
                0xFF,  # table data
            ]
        )
        plant_and_run_from(bbc, code)
        bp_id = bbc.debugger.add_breakpoint(0x0402, condition="A == 0x42")
        run_and_wait_for_stop(bbc)
        assert bbc.cpu.registers.a == 0x42
        bbc.debugger.remove_breakpoint(bp_id)

    def test_condition_with_hits(self, bbc):
        """Breakpoint fires on the 3rd hit using ``hits == 3``."""
        # LDX #0; .loop: INX; JMP loop
        code = bytes([0xA2, 0x00, 0xE8, 0x4C, 0x02, 0x04])
        plant_and_run_from(bbc, code)
        bp_id = bbc.debugger.add_breakpoint(0x0402, condition="hits == 3")
        run_and_wait_for_stop(bbc)
        # Breakpoint fires before the 3rd INX executes; X == 2
        assert bbc.cpu.registers.x == 2
        bbc.debugger.remove_breakpoint(bp_id)

    def test_condition_hits_modulo(self, bbc):
        """Breakpoint fires every 5th hit using ``hits % 5 == 0``."""
        # LDX #0; .loop: INX; JMP loop
        code = bytes([0xA2, 0x00, 0xE8, 0x4C, 0x02, 0x04])
        plant_and_run_from(bbc, code)
        bp_id = bbc.debugger.add_breakpoint(0x0402, condition="hits % 5 == 0")
        run_and_wait_for_stop(bbc)
        # First fire at hits==5, before 5th INX executes; X == 4
        assert bbc.cpu.registers.x == 4
        bbc.debugger.remove_breakpoint(bp_id)

    def test_invalid_condition_raises(self, bbc):
        """Invalid condition string raises InvalidConditionError."""
        with pytest.raises(InvalidConditionError):
            bbc.debugger.add_breakpoint(0x1000, condition="invalid !@#")


# ============================================================================
# Watchpoints -- unconditional
# ============================================================================


class TestWatchpoints:
    def test_add_and_list(self, bbc):
        wp_id = bbc.debugger.add_watchpoint(0x1000, 0x1010, type="write")
        assert wp_id.id > 0
        wps = bbc.debugger.list_watchpoints()
        assert len(wps) == 1
        assert wps[0].start_address == 0x1000
        assert wps[0].end_address == 0x1010
        assert wps[0].type == "write"

    def test_add_returns_bound_watchpoint(self, bbc):
        """add_watchpoint returns a Watchpoint carrying its config."""
        wp = bbc.debugger.add_watchpoint(0x1000, 0x1010, type="write")
        assert isinstance(wp, Watchpoint)
        assert wp.start_address == 0x1000
        assert wp.type == "write"
        assert wp.enabled is True

    def test_stop_event_names_the_access_and_its_instruction(self, bbc):
        plant_and_run_from(bbc, bytes([0xA9, 0x42, 0x8D, 0x00, 0x30, 0xEA]), 0x2000)  # LDA #&42 : STA &3000 : NOP
        wp = bbc.debugger.add_watchpoint(0x3000, 0x3001, type="write")
        event = run_and_wait_for_stop(bbc)
        assert event.watchpoint_hit == WatchpointHitInfo(
            watchpoint_id=wp.id, address=0x3000, value=0x42, is_write=True, pc=0x2002)
        assert bbc.cpu.pc == 0x2005

    def test_watchpoint_remove_method(self, bbc):
        """Watchpoint.remove() removes it from the emulator."""
        wp = bbc.debugger.add_watchpoint(0x2000, 0x2001)
        assert wp.remove() is True
        assert len(bbc.debugger.list_watchpoints()) == 0

    def test_watchpoint_disable_enable_methods(self, bbc):
        """Watchpoint.disable()/enable() toggle the live watchpoint."""
        wp = bbc.debugger.add_watchpoint(0x3000, 0x3001)
        wp.disable()
        assert bbc.debugger.list_watchpoints()[0].enabled is False
        wp.enable()
        assert bbc.debugger.list_watchpoints()[0].enabled is True

    def test_context_manager_yields_watchpoint(self, bbc):
        """The watchpoint context manager yields a Watchpoint and cleans up."""
        with bbc.debugger.watchpoint(0x4000, 0x4001, "write") as wp:
            assert isinstance(wp, Watchpoint)
            assert wp.start_address == 0x4000
        assert len(bbc.debugger.list_watchpoints()) == 0

    def test_remove(self, bbc):
        wp_id = bbc.debugger.add_watchpoint(0x2000, 0x2001)
        assert bbc.debugger.remove_watchpoint(wp_id)
        assert len(bbc.debugger.list_watchpoints()) == 0

    def test_clear(self, bbc):
        bbc.debugger.add_watchpoint(0x1000, 0x1001)
        bbc.debugger.add_watchpoint(0x2000, 0x2001)
        removed = bbc.debugger.clear_watchpoints()
        assert removed == 2

    def test_write_watchpoint_fires(self, bbc):
        """Write watchpoint stops when code writes to monitored address."""
        # LDA #$42; STA $0500; NOP
        code = bytes([0xA9, 0x42, 0x8D, 0x00, 0x05, 0xEA])
        plant_and_run_from(bbc, code)
        wp_id = bbc.debugger.add_watchpoint(0x0500, 0x0501, type="write")
        run_and_wait_for_stop(bbc)
        assert bbc.memory.address.peek[0x0500] == 0x42
        bbc.debugger.remove_watchpoint(wp_id)

    def test_write_watchpoint_does_not_fire_on_read(self, bbc):
        """Write-only watchpoint ignores reads."""
        # LDA $0500; NOP; NOP
        code = bytes([0xAD, 0x00, 0x05, 0xEA, 0xEA])
        plant_and_run_from(bbc, code)
        bbc.memory.address.bus[0x0500] = 0xAB
        bbc.debugger.add_watchpoint(0x0500, 0x0501, type="write")
        # Use a cycle-budget breakpoint to run a deterministic number of
        # cycles. The write watchpoint should not fire (only a read occurs).
        cycle_count = bbc.debugger.get_state().cycle_count
        bp_id = bbc.debugger.add_breakpoint(
            0x0000,
            end_address=0x10000,
            condition=f"cycles >= {cycle_count + 1000}",
        )
        run_and_wait_for_stop(bbc)
        bbc.debugger.remove_breakpoint(bp_id)
        # If the write watchpoint didn't fire, we hit the cycle-budget breakpoint
        assert bbc.debugger.is_stopped


class TestWatchpointActions:
    """A watchpoint's action: writes the server makes when it fires, then runs on."""

    # LDA #&1A : STA &0500 : LDA &0500 : STA &0501 : JMP &0400
    LOOP = bytes([0xA9, 0x1A, 0x8D, 0x00, 0x05, 0xAD, 0x00, 0x05, 0x8D, 0x01, 0x05, 0x4C, 0x00, 0x04])
    REARM = WatchpointAction(writes=(WatchpointWrite(0x0500, b"\x1b"),), resume=True)

    def test_the_action_writes_and_the_machine_runs_on(self, bbc):
        plant_and_run_from(bbc, self.LOOP)
        bbc.debugger.add_watchpoint(0x0500, 0x0501, "write", condition="(value & 1) == 0", action=self.REARM)
        cycles_before = bbc.debugger.cycle_count
        bbc.debugger.run()
        time.sleep(0.5)
        assert bbc.debugger.is_running
        assert bbc.debugger.cycle_count > cycles_before + 100_000
        bbc.debugger.stop()
        assert bbc.memory.address.peek[0x0500] == 0x1B
        assert bbc.memory.address.peek[0x0501] == 0x1B  # the program read the action's byte
        (wp,) = bbc.debugger.list_watchpoints()
        assert wp.action == self.REARM
        assert wp.fired_count > 100
        assert wp.fired_count == wp.hit_count

    def test_an_action_that_does_not_resume_stops_after_its_writes(self, bbc):
        plant_and_run_from(bbc, self.LOOP)
        action = WatchpointAction(writes=(WatchpointWrite(0x0500, b"\x1b"),), resume=False)
        wp = bbc.debugger.add_watchpoint(0x0500, 0x0501, "write", action=action)
        event = run_and_wait_for_stop(bbc)
        assert event.watchpoint_hit.watchpoint_id == wp.id
        assert bbc.memory.address.peek[0x0500] == 0x1B
        assert bbc.debugger.list_watchpoints()[0].fired_count == 1

    def test_an_expression_writes_the_access_with_a_bit_set(self, bbc):
        # LDA #&1A : STA &0500 : LDA &0500 : STA &0501 : LDA #&02 : STA &0500 : LDA &0500 : STA &0502 : JMP &0400
        plant_and_run_from(bbc, bytes([
            0xA9, 0x1A, 0x8D, 0x00, 0x05, 0xAD, 0x00, 0x05, 0x8D, 0x01, 0x05,
            0xA9, 0x02, 0x8D, 0x00, 0x05, 0xAD, 0x00, 0x05, 0x8D, 0x02, 0x05, 0x4C, 0x00, 0x04,
        ]))
        action = WatchpointAction(writes=(WatchpointWrite(0x0500, expression="value | 1"),))
        bbc.debugger.add_watchpoint(0x0500, 0x0501, "write", condition="(value & 1) == 0", action=action)
        bbc.debugger.run()
        time.sleep(0.2)
        bbc.debugger.stop()
        assert (bbc.memory.address.peek[0x0501], bbc.memory.address.peek[0x0502]) == (0x1B, 0x03)
        assert bbc.debugger.list_watchpoints()[0].action == action

    def test_an_expression_that_does_not_compile_is_refused(self, bbc):
        action = WatchpointAction(writes=(WatchpointWrite(0x0500, expression="value | nonsense"),))
        with pytest.raises(InvalidConditionError):
            bbc.debugger.add_watchpoint(0x0500, 0x0501, "write", action=action)

    def test_a_write_has_data_or_an_expression(self):
        with pytest.raises(ValueError):
            WatchpointWrite(0x0500)
        with pytest.raises(ValueError):
            WatchpointWrite(0x0500, b"\x01", expression="1")

    def test_a_write_past_the_address_space_is_refused(self, bbc):
        action = WatchpointAction(writes=(WatchpointWrite(0xFFFF, b"ab"),))
        with pytest.raises(DebuggerError, match="does not fit the address space"):
            bbc.debugger.add_watchpoint(0x0500, 0x0501, "write", action=action)

    def test_a_plain_watchpoint_has_no_action(self, bbc):
        bbc.debugger.add_watchpoint(0x0500, 0x0501, "write")
        (wp,) = bbc.debugger.list_watchpoints()
        assert wp.action is None
        assert wp.fired_count == 0


# ============================================================================
# Conditional watchpoints
# ============================================================================


class TestConditionalWatchpoints:
    def test_condition_on_register(self, bbc):
        """Watchpoint with condition A == 0x42 skips non-matching writes."""
        # LDA #$10; STA $0500; LDA #$42; STA $0500; LDA #$99; STA $0500; NOP
        code = bytes(
            [
                0xA9,
                0x10,
                0x8D,
                0x00,
                0x05,  # LDA #$10; STA $0500
                0xA9,
                0x42,
                0x8D,
                0x00,
                0x05,  # LDA #$42; STA $0500
                0xA9,
                0x99,
                0x8D,
                0x00,
                0x05,  # LDA #$99; STA $0500
                0xEA,  # NOP
            ]
        )
        plant_and_run_from(bbc, code)
        wp_id = bbc.debugger.add_watchpoint(0x0500, 0x0501, type="write", condition="A == 0x42")
        run_and_wait_for_stop(bbc)
        # Stopped on the second STA when A was 0x42
        assert bbc.memory.address.peek[0x0500] == 0x42
        bbc.debugger.remove_watchpoint(wp_id)

    def test_condition_false_never_stops(self, bbc):
        """Watchpoint with condition ``false`` records but never stops."""
        # LDA #$42; STA $0500; NOP; NOP
        code = bytes([0xA9, 0x42, 0x8D, 0x00, 0x05, 0xEA, 0xEA])
        plant_and_run_from(bbc, code)
        bbc.debugger.add_watchpoint(0x0500, 0x0501, type="write", condition="false")
        # Use a cycle-budget breakpoint to run a deterministic number of
        # cycles instead of relying on wall-clock sleep.
        cycle_count = bbc.debugger.get_state().cycle_count
        bp_id = bbc.debugger.add_breakpoint(
            0x0000,
            end_address=0x10000,
            condition=f"cycles >= {cycle_count + 1000}",
        )
        run_and_wait_for_stop(bbc)
        bbc.debugger.remove_breakpoint(bp_id)
        # The watchpoint with condition false should not have stopped execution
        assert bbc.memory.address.peek[0x0500] == 0x42  # write happened

    def test_invalid_condition_raises(self, bbc):
        """Invalid condition string raises InvalidConditionError."""
        with pytest.raises(InvalidConditionError):
            bbc.debugger.add_watchpoint(0x1000, 0x1001, condition="bad syntax !!!")


# ============================================================================
# Event stream
# ============================================================================


class TestEventStream:
    def test_stream_delivers_breakpoint_event(self, bbc):
        """Event stream delivers running and stopped events in order."""
        # LDA #$42; NOP
        code = bytes([0xA9, 0x42, 0xEA])
        plant_and_run_from(bbc, code)
        bbc.debugger.add_breakpoint(0x0402)

        stream = bbc.debugger.watch_execution_state()
        initial = next(stream)
        assert not initial.state.is_running

        bbc.debugger.run()

        events = []
        for event in stream:
            events.append(event)
            if not event.state.is_running:
                break

        assert len(events) >= 2
        # First event should be "running"
        assert events[0].state.is_running
        # Last event should be "stopped" with breakpoint reason
        assert not events[-1].state.is_running

        bbc.debugger.clear_breakpoints()

    def test_two_concurrent_subscribers(self, bbc):
        """Two concurrent event stream subscriptions each receive all events."""
        # LDA #$42; NOP
        code = bytes([0xA9, 0x42, 0xEA])
        plant_and_run_from(bbc, code)
        bbc.debugger.add_breakpoint(0x0402)

        # Open two streams
        stream1 = bbc.debugger.watch_execution_state()
        stream2 = bbc.debugger.watch_execution_state()

        # Consume initial state from both
        init1 = next(stream1)
        init2 = next(stream2)
        assert not init1.state.is_running
        assert not init2.state.is_running

        # Run
        bbc.debugger.run()

        # Both should receive running + stopped events
        events1 = []
        saw_running1 = False
        for event in stream1:
            events1.append(event)
            if event.state.is_running:
                saw_running1 = True
            elif saw_running1:
                break

        events2 = []
        saw_running2 = False
        for event in stream2:
            events2.append(event)
            if event.state.is_running:
                saw_running2 = True
            elif saw_running2:
                break

        # Both received at least running + stopped
        assert len(events1) >= 2
        assert len(events2) >= 2
        assert not events1[-1].state.is_running
        assert not events2[-1].state.is_running

        bbc.debugger.clear_breakpoints()

    def test_run_to_uses_stream(self, bbc):
        """run_to() uses the event stream, not polling."""
        # LDA #$42; STA $0500; NOP
        code = bytes([0xA9, 0x42, 0x8D, 0x00, 0x05, 0xEA])
        plant_and_run_from(bbc, code)
        state = bbc.debugger.run_to(0x0405)
        assert not state.is_running
        assert bbc.cpu.a == 0x42


def wait_until_stopped(bbc: Beebium, *, within: float = 10.0) -> ExecutionState:
    """Poll until the machine has stopped, as a person at a REPL would see it."""
    deadline = time.monotonic() + within
    while time.monotonic() < deadline:
        state = bbc.debugger.get_state()
        if not state.is_running:
            return state
        time.sleep(0.01)
    raise AssertionError(f"machine still running after {within}s")


class TestWaitForStopSince:
    """wait_for_stop(since=...) at the pace of someone typing at a REPL."""

    def test_returns_a_stop_that_happened_before_it_subscribed(self, bbc):
        # LDA #$42; NOP; NOP
        plant_and_run_from(bbc, bytes([0xA9, 0x42, 0xEA, 0xEA]))
        bbc.debugger.add_breakpoint(0x0402)
        before = bbc.debugger.get_state()
        bbc.debugger.run()
        stopped = wait_until_stopped(bbc)

        event = bbc.debugger.wait_for_stop(since=before.sequence, timeout=5.0)

        assert not event.state.is_running
        assert event.state.sequence == stopped.sequence
        assert event.state.sequence > before.sequence
        assert bbc.cpu.pc == 0x0402
        assert event.message == stopped.halt_reason
        assert event.message.startswith("breakpoint")

    def test_waits_for_a_stop_still_to_come(self, bbc):
        plant_and_run_from(bbc, COUNTING_LOOP)
        bbc.debugger.add_breakpoint(0x0402, condition="X == 0x80")
        before = bbc.debugger.get_state()
        bbc.debugger.run()

        event = bbc.debugger.wait_for_stop(since=before.sequence, timeout=10.0)

        assert not event.state.is_running
        assert event.state.sequence > before.sequence
        assert bbc.cpu.x == 0x80

    def test_a_stop_no_newer_than_since_is_not_counted(self, stopped_bbc):
        current = stopped_bbc.debugger.get_state()
        with pytest.raises(ExecutionWaitTimeout):
            stopped_bbc.debugger.wait_for_stop(since=current.sequence, timeout=1.0)


# ============================================================================
# run_to(skip_current=...)
# ============================================================================

# LDX #0; .loop: INX; JMP loop  (loop at &0402, INX 2 cycles + JMP 3 cycles)
COUNTING_LOOP = bytes([0xA2, 0x00, 0xE8, 0x4C, 0x02, 0x04])


class TestRunToSkipCurrent:
    def test_default_stops_at_once_when_already_at_address(self, bbc):
        plant_and_run_from(bbc, COUNTING_LOOP)
        bbc.debugger.run_to(0x0402)
        x_before = bbc.cpu.x
        cycles_before = bbc.debugger.cycle_count
        state = bbc.debugger.run_to(0x0402)
        assert state.cycle_count == cycles_before
        assert bbc.cpu.x == x_before

    def test_skip_current_runs_to_next_arrival(self, bbc):
        plant_and_run_from(bbc, COUNTING_LOOP)
        bbc.debugger.run_to(0x0402)
        x_before = bbc.cpu.x
        cycles_before = bbc.debugger.cycle_count
        state = bbc.debugger.run_to(0x0402, skip_current=True)
        assert bbc.cpu.pc == 0x0402
        assert bbc.cpu.x == (x_before + 1) & 0xFF
        assert state.cycle_count - cycles_before == 5
        assert len(bbc.debugger.list_breakpoints()) == 0

    def test_skip_current_does_not_step_when_elsewhere(self, bbc):
        plant_and_run_from(bbc, COUNTING_LOOP)
        # PC is at &0400 (LDX #0), not at the loop head.
        bbc.debugger.run_to(0x0402, skip_current=True)
        assert bbc.cpu.pc == 0x0402
        assert bbc.cpu.x == 0

    def test_skip_current_steps_each_iteration(self, bbc):
        plant_and_run_from(bbc, COUNTING_LOOP)
        bbc.debugger.run_to(0x0402)
        for expected_x in range(1, 6):
            bbc.debugger.run_to(0x0402, skip_current=True)
            assert bbc.cpu.x == expected_x


class TestResumingFromABreakpoint:
    """A resume steps over the breakpoint it is stopped on (#193)."""

    def test_run_and_wait_for_stop_goes_once_round_the_loop(self, bbc):
        plant_and_run_from(bbc, COUNTING_LOOP)
        with bbc.debugger.breakpoint(0x0402):
            bbc.debugger.run_and_wait_for_stop()
            assert bbc.cpu.x == 0
            for expected_x in range(1, 4):
                cycles_before = bbc.debugger.cycle_count
                event = bbc.debugger.run_and_wait_for_stop()
                assert bbc.cpu.pc == 0x0402
                assert bbc.cpu.x == expected_x
                assert event.state.cycle_count - cycles_before == 5
            (breakpoint,) = bbc.debugger.list_breakpoints()
            assert breakpoint.enabled
            assert breakpoint.hit_count == 4


class TestSteppingARunningMachine:
    def test_step_says_to_stop_first_and_leaves_it_running(self, bbc):
        bbc.debugger.ensure_running()
        with pytest.raises(DebuggerError, match=r"machine is running; call debugger\.stop\(\) before stepping"):
            bbc.debugger.step()
        with pytest.raises(DebuggerError, match=r"machine is running; call debugger\.stop\(\) before stepping"):
            bbc.debugger.step_cycles()
        assert bbc.debugger.is_running


# ============================================================================
# Full-range breakpoints (cycle budgets, predicates)
# ============================================================================


class TestFullRangeBreakpoints:
    def test_cycle_budget_breakpoint(self, bbc):
        """Full-range breakpoint with cycle condition stops after N cycles."""
        bbc.debugger.stop()
        start_cycles = bbc.debugger.cycle_count

        # Full-range breakpoint: stop after 1000 cycles
        target = start_cycles + 1000
        bp_id = bbc.debugger.add_breakpoint(
            0x0000,
            end_address=0x10000,
            condition=f"cycles >= {target}",
        )

        event = run_and_wait_for_stop(bbc)
        assert not event.state.is_running
        # Should have stopped at or very near the target cycle count
        final_cycles = bbc.debugger.cycle_count
        assert final_cycles >= target
        # Should not have overshot by more than one instruction (~6 cycles max)
        assert final_cycles < target + 10

        bbc.debugger.remove_breakpoint(bp_id)

    def test_memory_predicate_breakpoint(self, bbc):
        """Full-range breakpoint with memory condition."""
        # LDA #$00; .loop: CLC; ADC #$01; STA $0500; JMP loop
        code = bytes(
            [
                0xA9,
                0x00,  # LDA #$00
                0x18,  # CLC
                0x69,
                0x01,  # ADC #$01
                0x8D,
                0x00,
                0x05,  # STA $0500
                0x4C,
                0x02,
                0x04,  # JMP $0402
            ]
        )
        plant_and_run_from(bbc, code)

        # Stop when $0500 reaches $0A
        bp_id = bbc.debugger.add_breakpoint(
            0x0000,
            end_address=0x10000,
            condition="mem[0x0500] == 0x0A",
        )

        event = run_and_wait_for_stop(bbc)
        assert not event.state.is_running
        assert bbc.memory.address.peek[0x0500] == 0x0A

        bbc.debugger.remove_breakpoint(bp_id)


# ============================================================================
# Enable/disable breakpoints
# ============================================================================


class TestEnableDisableBreakpoints:
    def test_enable_disable_roundtrip(self, bbc):
        """enable/disable is reflected in list_breakpoints."""
        bp_id = bbc.debugger.add_breakpoint(0x1000)
        assert bbc.debugger.list_breakpoints()[0].enabled is True

        bbc.debugger.disable_breakpoint(bp_id)
        assert bbc.debugger.list_breakpoints()[0].enabled is False

        bbc.debugger.enable_breakpoint(bp_id)
        assert bbc.debugger.list_breakpoints()[0].enabled is True

        bbc.debugger.clear_breakpoints()

    def test_add_disabled_breakpoint(self, bbc):
        """Breakpoint created with enabled=False starts disabled."""
        bbc.debugger.add_breakpoint(0x1000, enabled=False)
        bps = bbc.debugger.list_breakpoints()
        assert len(bps) == 1
        assert bps[0].enabled is False
        bbc.debugger.clear_breakpoints()

    def test_disabled_breakpoint_does_not_fire(self, bbc):
        """Disabled breakpoint is skipped; enabled one fires."""
        # LDA #$42; STA $0500; NOP
        code = bytes([0xA9, 0x42, 0x8D, 0x00, 0x05, 0xEA])
        plant_and_run_from(bbc, code)

        # Add breakpoint at STA, disable it
        bp1_id = bbc.debugger.add_breakpoint(0x0402)
        bbc.debugger.disable_breakpoint(bp1_id)

        # Add enabled breakpoint at NOP
        bbc.debugger.add_breakpoint(0x0405)

        run_and_wait_for_stop(bbc)
        # Should have stopped at the NOP, not the STA
        assert bbc.cpu.registers.pc == 0x0405

        bbc.debugger.clear_breakpoints()

    def test_suppressed_breakpoint_reenables_on_exit(self, bbc):
        """suppressed_breakpoint context manager re-enables on exit."""
        bp_id = bbc.debugger.add_breakpoint(0x1000)
        with bbc.debugger.suppressed_breakpoint(bp_id):
            assert bbc.debugger.list_breakpoints()[0].enabled is False
        assert bbc.debugger.list_breakpoints()[0].enabled is True
        bbc.debugger.clear_breakpoints()

    def test_suppressed_breakpoint_reenables_on_exception(self, bbc):
        """suppressed_breakpoint re-enables even if body raises."""
        bp_id = bbc.debugger.add_breakpoint(0x1000)
        with pytest.raises(RuntimeError):
            with bbc.debugger.suppressed_breakpoint(bp_id):
                raise RuntimeError("test")
        assert bbc.debugger.list_breakpoints()[0].enabled is True
        bbc.debugger.clear_breakpoints()

    def test_hit_count_preserved_across_disable_enable(self, bbc):
        """Hit count survives a disable/enable cycle."""
        # LDX #0; .loop: INX; JMP loop
        code = bytes([0xA2, 0x00, 0xE8, 0x4C, 0x02, 0x04])
        plant_and_run_from(bbc, code)
        bp_id = bbc.debugger.add_breakpoint(0x0402, condition="hits == 3")

        run_and_wait_for_stop(bbc)

        bps = bbc.debugger.list_breakpoints()
        assert bps[0].hit_count == 3

        # Disable and re-enable
        bbc.debugger.disable_breakpoint(bp_id)
        bbc.debugger.enable_breakpoint(bp_id)

        bps = bbc.debugger.list_breakpoints()
        assert bps[0].hit_count == 3

        bbc.debugger.clear_breakpoints()

    def test_enable_nonexistent_raises(self, bbc):
        """Enabling a non-existent breakpoint raises DebuggerError."""
        with pytest.raises(DebuggerError):
            bbc.debugger.enable_breakpoint(9999)


# ============================================================================
# Enable/disable watchpoints
# ============================================================================


class TestEnableDisableWatchpoints:
    def test_enable_disable_roundtrip(self, bbc):
        """enable/disable is reflected in list_watchpoints."""
        wp_id = bbc.debugger.add_watchpoint(0x1000, 0x1001, type="write")
        assert bbc.debugger.list_watchpoints()[0].enabled is True

        bbc.debugger.disable_watchpoint(wp_id)
        assert bbc.debugger.list_watchpoints()[0].enabled is False

        bbc.debugger.enable_watchpoint(wp_id)
        assert bbc.debugger.list_watchpoints()[0].enabled is True

        bbc.debugger.clear_watchpoints()

    def test_add_disabled_watchpoint(self, bbc):
        """Watchpoint created with enabled=False starts disabled."""
        bbc.debugger.add_watchpoint(0x1000, 0x1001, enabled=False)
        wps = bbc.debugger.list_watchpoints()
        assert len(wps) == 1
        assert wps[0].enabled is False
        bbc.debugger.clear_watchpoints()

    def test_suppressed_watchpoint_reenables_on_exit(self, bbc):
        """suppressed_watchpoint context manager re-enables on exit."""
        wp_id = bbc.debugger.add_watchpoint(0x1000, 0x1001)
        with bbc.debugger.suppressed_watchpoint(wp_id):
            assert bbc.debugger.list_watchpoints()[0].enabled is False
        assert bbc.debugger.list_watchpoints()[0].enabled is True
        bbc.debugger.clear_watchpoints()

    def test_suppressed_watchpoint_reenables_on_exception(self, bbc):
        """suppressed_watchpoint re-enables even if body raises."""
        wp_id = bbc.debugger.add_watchpoint(0x1000, 0x1001)
        with pytest.raises(RuntimeError):
            with bbc.debugger.suppressed_watchpoint(wp_id):
                raise RuntimeError("test")
        assert bbc.debugger.list_watchpoints()[0].enabled is True
        bbc.debugger.clear_watchpoints()

    def test_enable_nonexistent_raises(self, bbc):
        """Enabling a non-existent watchpoint raises DebuggerError."""
        with pytest.raises(DebuggerError):
            bbc.debugger.enable_watchpoint(9999)


# ============================================================================
# CPU state
# ============================================================================


class TestCpuState:
    def test_get_registers(self, stopped_bbc):
        regs = stopped_bbc.cpu.registers
        assert hasattr(regs, "a")
        assert hasattr(regs, "x")
        assert hasattr(regs, "y")
        assert hasattr(regs, "sp")
        assert hasattr(regs, "pc")
        assert hasattr(regs, "p")

    def test_set_registers(self, stopped_bbc):
        stopped_bbc.cpu.a = 0xAA
        stopped_bbc.cpu.x = 0xBB
        regs = stopped_bbc.cpu.registers
        assert regs.a == 0xAA
        assert regs.x == 0xBB

    def test_update_returns_new_snapshot(self, stopped_bbc):
        # update() writes atomically and returns the resulting snapshot -- the
        # returned values reflect the write with no separate read.
        regs = stopped_bbc.cpu.update(a=0x12, x=0x34, pc=0xC000)
        assert isinstance(regs, Registers)
        assert (regs.a, regs.x, regs.pc) == (0x12, 0x34, 0xC000)

    def test_update_is_partial(self, stopped_bbc):
        stopped_bbc.cpu.update(y=0x77)
        before_y = stopped_bbc.cpu.registers.y
        regs = stopped_bbc.cpu.update(a=0x66)  # y is left untouched
        assert regs.a == 0x66
        assert regs.y == before_y

    def test_setters_route_through_update(self, stopped_bbc):
        stopped_bbc.cpu.a = 0x5A
        assert stopped_bbc.cpu.registers.a == 0x5A


class TestStatusRegister:
    """The processor status register value object (pure -- no server)."""

    def test_flag_decoding(self):
        status = StatusRegister(0b1000_0011)  # N, Z and C set
        assert status.negative and status.zero and status.carry
        assert not status.overflow and not status.decimal
        assert not status.interrupt_disable and not status.break_flag

    def test_str_is_conventional_flag_string(self):
        assert str(StatusRegister(0b1000_0011)) == "Nv-bdiZC"

    def test_int_returns_raw_byte(self):
        assert int(StatusRegister(0x42)) == 0x42

    def test_flags_read_by_name(self):
        status = StatusRegister(0b1000_0011, ["C", "Z", "I", "D", "B", "", "V", "N"])
        assert status.flag("C") and status.flag("Z") and status.flag("N")
        assert status["C"] and not status["V"]
        assert "C" in status and "V" in status

    def test_aliases_absent_when_flag_names_differ(self):
        # A CPU whose flags register uses other names has no 6502 aliases.
        status = StatusRegister(0xFF, ["HALT", "OVER", "", "SIGN"])
        assert status.flag("HALT") and status.flag("SIGN")
        with pytest.raises(AttributeError):
            _ = status.carry
        with pytest.raises(AttributeError):
            _ = status.overflow

    def test_registers_status_property(self):
        # Registers is built from a descriptor; .status finds the FLAGS register.
        descriptor = debugger_pb2.CpuDescriptor(family="6502")
        for name in ("A", "X", "Y", "SP", "PC"):
            descriptor.registers.add(name=name)
        descriptor.registers.add(
            name="P",
            role=debugger_pb2.FLAGS,
            flag_names=["C", "Z", "I", "D", "B", "", "V", "N"],
        )
        regs = Registers(
            descriptor, {"A": 0, "X": 0, "Y": 0, "SP": 0, "PC": 0, "P": 0x40}
        )  # V set
        assert isinstance(regs.status, StatusRegister)
        assert regs.status.overflow and not regs.status.carry


# ============================================================================
# measure()
# ============================================================================

# &0400 LDX #5; &0402 .loop DEX; &0403 BNE loop; &0405 NOP; &0406 JMP &0406
COUNTDOWN = bytes([0xA2, 0x05, 0xCA, 0xD0, 0xFD, 0xEA, 0x4C, 0x06, 0x04])


class TestMeasure:
    def test_measures_a_known_loop(self, bbc):
        # Five DEX (2 cycles each), four taken BNE (3 each) and one
        # not-taken BNE (2): 10 + 12 + 2 = 24 cycles.
        plant_and_run_from(bbc, COUNTDOWN)
        measurement = bbc.debugger.measure(0x0402, 0x0405)
        assert measurement.cycles == 24
        assert measurement.samples == (24,)
        assert bbc.cpu.pc == 0x0405
        assert len(bbc.debugger.list_breakpoints()) == 0

    def test_starts_at_once_when_already_at_start(self, bbc):
        # LDX #5 (2 cycles) plus the 24-cycle loop.
        plant_and_run_from(bbc, COUNTDOWN)
        assert bbc.debugger.measure(0x0400, 0x0405).cycles == 26

    def test_repeat_summarises_consecutive_loop_trips(self, bbc):
        # INX (2) + JMP (3) per trip round the counting loop.
        plant_and_run_from(bbc, COUNTING_LOOP)
        measurement = bbc.debugger.measure(0x0402, 0x0402, repeat=3)
        assert measurement.samples == (5, 5, 5)
        assert (measurement.min, measurement.max, measurement.mean) == (5, 5, 5.0)
        # LDX #0, then three consecutive trips each increment X once.
        assert bbc.cpu.x == 3

    def test_repeat_must_be_positive(self, bbc):
        with pytest.raises(ValueError):
            bbc.debugger.measure(0x0402, 0x0405, repeat=0)


# ============================================================================
# Register writes only at instruction boundaries (#106)
# ============================================================================

# &0400 .idle JMP idle; &0500 .routine LDA #$77, then JMP routine.
IDLE = bytes([0x4C, 0x00, 0x04])
ROUTINE = bytes([0xA9, 0x77, 0x4C, 0x00, 0x05])


def plant_idle_and_routine(bbc: Beebium) -> None:
    plant_and_run_from(bbc, IDLE)
    for i, byte in enumerate(ROUTINE):
        bbc.memory.address.bus[0x0500 + i] = byte


class TestInstructionBoundaryWrites:
    def test_register_write_mid_instruction_is_refused(self, bbc):
        plant_idle_and_routine(bbc)
        bbc.debugger.step_cycles(1)  # part-way through the JMP
        with pytest.raises(grpc.RpcError) as excinfo:
            bbc.cpu.pc = 0x0500
        assert excinfo.value.code() == grpc.StatusCode.FAILED_PRECONDITION
        assert "StepInstruction(1)" in excinfo.value.details()

    def test_step_completes_instruction_then_write_takes_effect(self, bbc):
        plant_idle_and_routine(bbc)
        bbc.debugger.step_cycles(1)
        bbc.debugger.step(1)  # completes the in-flight JMP only
        assert bbc.cpu.pc == 0x0400
        bbc.cpu.pc = 0x0500
        bbc.debugger.step(1)
        assert bbc.cpu.a == 0x77
        assert bbc.cpu.pc == 0x0502

    def test_execution_state_reports_the_boundary(self, bbc):
        plant_idle_and_routine(bbc)
        assert bbc.debugger.get_state().at_instruction_boundary
        stepped = bbc.debugger.step_cycles(1)  # part-way through the JMP
        assert not stepped.state.at_instruction_boundary
        assert not bbc.debugger.get_state().at_instruction_boundary
        completed = bbc.debugger.step(1)
        assert completed.state.at_instruction_boundary
        assert bbc.debugger.get_state().at_instruction_boundary

    def test_stop_reports_a_boundary(self, bbc):
        plant_idle_and_routine(bbc)
        bbc.debugger.step_cycles(1)
        assert bbc.debugger.stop().at_instruction_boundary

    def test_run_for_emulated_seconds_stops_at_a_boundary(self, bbc):
        plant_idle_and_routine(bbc)
        start = bbc.debugger.cycle_count
        # 20,000 cycles is not a whole number of 3-cycle JMPs, so a plain
        # cycle step would stop part-way through one.
        bbc.run_for_emulated_seconds(0.01)
        assert bbc.debugger.cycle_count >= start + 20_000
        bbc.cpu.pc = 0x0500
        bbc.debugger.step(1)
        assert bbc.cpu.a == 0x77
        assert bbc.cpu.pc == 0x0502
