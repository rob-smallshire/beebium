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

"""Debugger control interface for the beebium client."""

from __future__ import annotations

import time
from collections.abc import Callable, Iterator
from contextlib import contextmanager
from dataclasses import dataclass, field, replace

import grpc

from beebium.client._proto import debugger_pb2, debugger_pb2_grpc
from beebium.client._repr import facade_repr, read_or_unavailable
from beebium.client.exceptions import DebuggerError, InvalidConditionError

DEFAULT_TIMEOUT = 30.0  # seconds

# Wall-clock allowance for running a stretch of emulated time.
#
# A fixed deadline bounds wall time, but a run is measured in emulated time,
# and how long that takes depends on the host: an unpaced Tube machine on a
# slow CI runner emulates at roughly real time, so a 25-emulated-second chunk
# sat within seconds of a 30 s deadline (#123). The allowance therefore scales
# with the emulated length: a fixed base for start-up and RPC latency, plus
# WALL_TIMEOUT_SLOWDOWN wall seconds per emulated second, so a run survives a
# host managing one fifth of the configured speed (a 25 s chunk at 1x is
# allowed 10 + 5 * 25 = 135 s). A configured speed below 1x stretches it
# further; a faster or unlimited speed is not trusted to shorten it, since the
# host may not keep up, so those are treated as 1x. It never falls below
# DEFAULT_TIMEOUT.
WALL_TIMEOUT_BASE_SECONDS = 10.0
WALL_TIMEOUT_SLOWDOWN = 5.0
_MIN_SPEED_MULTIPLIER = 0.01


def wall_timeout_for(emulated_seconds: float, speed_multiplier: float = 0.0) -> float:
    """The wall-clock deadline in seconds for running `emulated_seconds`.

    Args:
        emulated_seconds: The emulated time the run covers.
        speed_multiplier: The machine's configured speed (0.0 = unlimited).

    Returns:
        ``max(DEFAULT_TIMEOUT, base + slowdown * emulated_seconds / speed)``,
        with speeds of 1x and above, and unlimited, counted as 1x.
    """
    pace = speed_multiplier if 0.0 < speed_multiplier < 1.0 else 1.0
    pace = max(pace, _MIN_SPEED_MULTIPLIER)
    return max(
        DEFAULT_TIMEOUT,
        WALL_TIMEOUT_BASE_SECONDS + WALL_TIMEOUT_SLOWDOWN * emulated_seconds / pace,
    )


class ExecutionWaitTimeout(DebuggerError):
    """A wait for an execution-state event reached its wall-clock deadline."""


@dataclass(frozen=True)
class ExecutionState:
    """Current execution state of the emulator."""

    is_running: bool
    cycle_count: int
    halt_reason: str
    sequence: int
    #: False only while the CPU is part-way through an instruction, which only
    #: :meth:`Debugger.step_cycles` leaves it; registers cannot be written
    #: until :meth:`Debugger.step` completes it. Every stop reached by running
    #: is at a boundary, and a halted CPU counts as one.
    at_instruction_boundary: bool = True


@dataclass(frozen=True)
class Breakpoint:
    """A breakpoint set in the emulator.

    Returned by :meth:`Debugger.add_breakpoint` and
    :meth:`Debugger.list_breakpoints`, and yielded by the ``breakpoint`` context
    manager. ``enabled`` and ``hit_count`` are a snapshot from when the object
    was obtained; the :meth:`enable`, :meth:`disable` and :meth:`remove` methods
    act on the live breakpoint. Re-query with :meth:`Debugger.list_breakpoints`
    for current state.
    """

    id: int
    address: int
    end_address: int = 0
    condition: str = ""
    stop_counterpart: bool = False
    hit_count: int = 0
    enabled: bool = True
    # The debugger this breakpoint belongs to, so it can act on itself. Excluded
    # from equality and repr so two breakpoints compare by their data alone.
    _debugger: Debugger | None = field(default=None, repr=False, compare=False)

    def remove(self) -> bool:
        """Remove this breakpoint from the emulator."""
        return self._bound().remove_breakpoint(self.id)

    def enable(self) -> None:
        """Enable this breakpoint (a no-op if already enabled)."""
        self._bound().enable_breakpoint(self.id)

    def disable(self) -> None:
        """Disable this breakpoint without removing it."""
        self._bound().disable_breakpoint(self.id)

    def _bound(self) -> Debugger:
        if self._debugger is None:
            raise DebuggerError("this Breakpoint is not bound to a debugger")
        return self._debugger


def _bp_id(breakpoint: Breakpoint | int) -> int:
    """Return the ID of a Breakpoint, or the int unchanged."""
    return breakpoint.id if isinstance(breakpoint, Breakpoint) else breakpoint


@dataclass(frozen=True)
class WatchpointWrite:
    """A write a watchpoint's action makes, at an address of the flat address space.

    Either ``data``, the bytes written, or ``expression``: one byte, the low
    eight bits of an expression evaluated at the hit as the watchpoint's
    condition is, so it can name the access (``"value | 1"`` is the byte
    written with bit 0 set). ``simulated_pc`` routes the write as code at that
    address would see it (B+ shadow RAM).
    """

    address: int
    data: bytes = b""
    expression: str | None = None
    simulated_pc: int | None = None

    def __post_init__(self) -> None:
        if (self.expression is None) == (not self.data):
            raise ValueError("a WatchpointWrite has either data or an expression")


@dataclass(frozen=True)
class WatchpointAction:
    """What a watchpoint does when it fires, in place of only stopping.

    The server's emulation thread makes the ``writes``, in order, just after
    the access that fired the watchpoint, so the program sees them at once and
    no client needs to be connected. With ``resume`` the machine then runs on
    and no stop is reported; without it, it stops as a plain watchpoint does.
    """

    writes: tuple[WatchpointWrite, ...] = ()
    resume: bool = True

    def _to_proto(self) -> debugger_pb2.WatchpointAction:
        action = debugger_pb2.WatchpointAction(resume=self.resume)
        for write in self.writes:
            pb_write = action.writes.add(address=write.address)
            if write.expression is not None:
                pb_write.expression = write.expression
            else:
                pb_write.data = bytes(write.data)
            if write.simulated_pc is not None:
                pb_write.simulated_pc = write.simulated_pc
        return action

    @staticmethod
    def _from_proto(action: debugger_pb2.WatchpointAction) -> WatchpointAction:
        return WatchpointAction(
            writes=tuple(
                WatchpointWrite(
                    address=w.address,
                    data=bytes(w.data),
                    expression=w.expression if w.WhichOneof("content") == "expression" else None,
                    simulated_pc=w.simulated_pc if w.HasField("simulated_pc") else None,
                )
                for w in action.writes
            ),
            resume=action.resume,
        )


@dataclass(frozen=True)
class Watchpoint:
    """A watchpoint set in the emulator.

    Returned by :meth:`Debugger.add_watchpoint` and
    :meth:`Debugger.list_watchpoints`, and yielded by the ``watchpoint`` context
    manager. ``enabled``, ``hit_count`` and ``fired_count`` are a snapshot from
    when the object was obtained; the :meth:`enable`, :meth:`disable` and
    :meth:`remove` methods act on the live watchpoint. ``hit_count`` counts
    every matching access; ``fired_count`` those whose condition held, each of
    which stopped the machine or ran the ``action``.
    """

    id: int
    start_address: int
    end_address: int
    type: str  # "read", "write", or "both"
    condition: str = ""
    stop_counterpart: bool = False
    hit_count: int = 0
    enabled: bool = True
    action: WatchpointAction | None = None
    fired_count: int = 0
    _debugger: Debugger | None = field(default=None, repr=False, compare=False)

    def remove(self) -> bool:
        """Remove this watchpoint from the emulator."""
        return self._bound().remove_watchpoint(self.id)

    def enable(self) -> None:
        """Enable this watchpoint (a no-op if already enabled)."""
        self._bound().enable_watchpoint(self.id)

    def disable(self) -> None:
        """Disable this watchpoint without removing it."""
        self._bound().disable_watchpoint(self.id)

    def _bound(self) -> Debugger:
        if self._debugger is None:
            raise DebuggerError("this Watchpoint is not bound to a debugger")
        return self._debugger


def _wp_id(watchpoint: Watchpoint | int) -> int:
    """Return the ID of a Watchpoint, or the int unchanged."""
    return watchpoint.id if isinstance(watchpoint, Watchpoint) else watchpoint


@dataclass(frozen=True)
class WatchpointHitInfo:
    """The access that fired a watchpoint.

    ``pc`` is the address of the instruction that made the access. That
    instruction has completed, so the CPU's own PC is at the next one.
    """

    watchpoint_id: int
    address: int
    value: int
    is_write: bool
    pc: int

    def __repr__(self) -> str:
        return (
            f"WatchpointHitInfo(watchpoint_id={self.watchpoint_id}, address=0x{self.address:04X}, "
            f"value=0x{self.value:02X}, is_write={self.is_write}, pc=0x{self.pc:04X})"
        )


@dataclass(frozen=True)
class StepResult:
    """Result of a step operation."""

    success: bool
    error: str
    instructions_executed: int
    cycles_executed: int
    state: ExecutionState


@dataclass(frozen=True)
class Measurement:
    """Cycles elapsed between two PCs, from :meth:`Debugger.measure`.

    ``samples`` holds the cycle count of each pass in order. ``cycles`` is the
    first pass; ``min``, ``max`` and ``mean`` summarise all of them and equal
    ``cycles`` when there was a single pass.
    """

    samples: tuple[int, ...]

    @property
    def cycles(self) -> int:
        """Cycles elapsed in the first pass."""
        return self.samples[0]

    @property
    def min(self) -> int:
        """Fewest cycles over all passes."""
        return min(self.samples)

    @property
    def max(self) -> int:
        """Most cycles over all passes."""
        return max(self.samples)

    @property
    def mean(self) -> float:
        """Mean cycles over all passes."""
        return sum(self.samples) / len(self.samples)


@dataclass(frozen=True)
class ConditionVariable:
    """A name a breakpoint or watchpoint condition can use on this machine,
    as the server lists it (see :meth:`Debugger.condition_variables`)."""

    name: str
    description: str
    scope: str
    """``"built_in"`` (on every target: registers, flags, cycles, hits),
    ``"machine"`` (this machine's latches, in any condition) or
    ``"watchpoint"`` (about the access a watchpoint judges, so in watchpoint
    conditions only)."""


_CONDITION_VARIABLE_SCOPES = {
    debugger_pb2.CONDITION_VARIABLE_BUILT_IN: "built_in",
    debugger_pb2.CONDITION_VARIABLE_MACHINE: "machine",
    debugger_pb2.CONDITION_VARIABLE_WATCHPOINT: "watchpoint",
}


@dataclass(frozen=True)
class ExecutionStateEvent:
    """An execution state change event from the server.

    ``watchpoint_hit`` describes the access when a watchpoint made the stop,
    and is ``None`` otherwise.
    """

    reason: int
    state: ExecutionState
    message: str
    watchpoint_hit: WatchpointHitInfo | None = None


def _to_execution_state(proto_state) -> ExecutionState:
    return ExecutionState(
        is_running=proto_state.is_running,
        cycle_count=proto_state.cycle_count,
        halt_reason=proto_state.halt_reason,
        sequence=proto_state.sequence,
        at_instruction_boundary=proto_state.at_instruction_boundary,
    )


def _to_execution_state_event(proto_event) -> ExecutionStateEvent:
    hit = None
    if proto_event.HasField("watchpoint_hit"):
        proto_hit = proto_event.watchpoint_hit
        hit = WatchpointHitInfo(
            watchpoint_id=proto_hit.watchpoint_id,
            address=proto_hit.address,
            value=proto_hit.value,
            is_write=proto_hit.is_write,
            pc=proto_hit.pc,
        )
    return ExecutionStateEvent(
        reason=proto_event.reason,
        state=_to_execution_state(proto_event.state),
        message=proto_event.message,
        watchpoint_hit=hit,
    )


class Debugger:
    """Debugger control interface.

    Provides execution control, stepping, and breakpoint management.

    Usage:
        # Stop execution
        state = bbc.debugger.stop()

        # Step through instructions
        result = bbc.debugger.step(10)

        # Run to an address (sets a temporary breakpoint)
        state = bbc.debugger.run_to(0xC000)
    """

    def __init__(self, stub: debugger_pb2_grpc.DebuggerControlStub):
        """Create a debugger interface.

        Args:
            stub: The gRPC stub for the DebuggerControl service.
        """
        self._stub = stub
        self._address_space_end: int | None = None

    @property
    def address_space_end(self) -> int:
        """One past the CPU's highest address: ``0x10000`` on the 6502, ``0x1000000`` on the 32016.

        A breakpoint from 0 to here covers the whole address space. Read once from the CPU's
        descriptor.
        """
        if self._address_space_end is None:
            descriptor = self._stub.GetCpuDescriptor(debugger_pb2.Empty())
            self._address_space_end = 1 << descriptor.address_bits
        return self._address_space_end

    def __repr__(self) -> str:
        """The execution state and how many breakpoints and watchpoints are set.

        Three cheap reads: the execution state and the two lists.
        """
        return facade_repr(self, read_or_unavailable(self._describe_state))

    def _describe_state(self) -> str:
        state = self.get_state()
        parts = ["running" if state.is_running else "stopped", f"cycles={state.cycle_count}"]
        if not state.is_running and state.halt_reason:
            parts.append(f"halt={state.halt_reason!r}")
        parts.append(f"breakpoints={len(self.list_breakpoints())}")
        parts.append(f"watchpoints={len(self.list_watchpoints())}")
        return " ".join(parts)

    # Execution control

    def get_state(self) -> ExecutionState:
        """Get current execution state."""
        response = self._stub.GetState(debugger_pb2.Empty())
        return _to_execution_state(response)

    def run(self, *, stop_at_current: bool = False, run_counterpart: bool = False) -> None:
        """Resume execution.

        Resumes as a debugger's continue does: a breakpoint at the instruction
        the machine is stopped on is stepped over -- it stays enabled, but is
        not reported again for that instruction -- so the run stops at its
        next hit, not where it already is.

        A coprocessor runs only while its host does, so its ``run()`` with the
        host stopped is refused. To run both, call :meth:`TubeSystem.run`, or
        this method on the host with ``run_counterpart``: one operation, so a
        short host run cannot stop the host before the coprocessor runs.

        Requires: a stopped machine; with run_counterpart, it or the coprocessor stopped.
        Leaves the machine: RUNNING.
        Coprocessor requires: a stopped coprocessor and a running host.
        Leaves the coprocessor: RUNNING.

        Args:
            stop_at_current: Evaluate the breakpoints at the current
                instruction instead, so one there stops the machine again at
                once without running anything.
            run_counterpart: Host only: also run the Tube coprocessor, which
                the server runs before the host can advance, so the two start
                together in one operation. Refused on the coprocessor, and on
                a host with no coprocessor attached.

        Raises:
            DebuggerError: If the operation fails.
        """
        response = self._stub.Run(
            debugger_pb2.RunRequest(
                stop_at_current=stop_at_current, run_counterpart=run_counterpart
            )
        )
        if not response.success:
            raise DebuggerError(f"Failed to start execution: {response.error}")

    def stop(self) -> ExecutionState:
        """Pause execution.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: any run state.
        Leaves the coprocessor: STOPPED.

        Returns:
            The execution state after stopping.
        """
        response = self._stub.Stop(debugger_pb2.Empty())
        if not response.success:
            raise DebuggerError("Failed to stop execution")
        return _to_execution_state(response.state)

    def reset(self) -> None:
        """Perform a hard (power-on-equivalent) reset and leave the CPU stopped.

        This is a cold reset, not a BREAK: it clears main RAM, resets the System
        VIA, and re-reads the keyboard links, then runs the reset sequence to the
        first instruction boundary and leaves the machine stopped (call
        ``ensure_running`` / ``run`` to resume). Because it re-reads the links, a
        runtime change via ``keyboard.set_startup_auto_boot`` / ``set_links``
        takes effect on the next ``reset``.

        This differs from the two keyboard-driven resets, which are warm (soft)
        resets that preserve RAM: ``keyboard.press_break`` (plain BREAK) and
        ``keyboard.ctrl_break`` (BREAK with Ctrl held, which MOS treats as a hard
        reset in software but which does not clear RAM here).

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: any run state.
        Leaves the coprocessor: STOPPED.

        Raises:
            DebuggerError: If the reset fails.
        """
        response = self._stub.Reset(debugger_pb2.Empty())
        if not response.success:
            raise DebuggerError("Failed to reset machine")

    def step(self, count: int = 1) -> StepResult:
        """Step by instruction(s).

        Machine must be stopped first: stepping a running machine raises
        rather than stopping it.

        Requires: a stopped machine.
        Leaves the machine: STOPPED.
        Coprocessor requires: a stopped coprocessor.
        Leaves the coprocessor: STOPPED.

        Args:
            count: Number of instructions to execute.

        Returns:
            The step result including state after stepping.

        Raises:
            DebuggerError: If machine is running or step fails.
        """
        request = debugger_pb2.StepRequest(count=count)
        response = self._stub.StepInstruction(request)
        if not response.success:
            raise DebuggerError(f"Step failed: {response.error}")
        return StepResult(
            success=response.success,
            error=response.error,
            instructions_executed=response.instructions_executed,
            cycles_executed=response.cycles_executed,
            state=_to_execution_state(response.state),
        )

    def step_cycles(self, count: int = 1) -> StepResult:
        """Step by CPU cycle(s).

        Machine must be stopped first: stepping a running machine raises
        rather than stopping it.

        Requires: a stopped machine.
        Leaves the machine: STOPPED.
        Coprocessor requires: a stopped coprocessor.
        Leaves the coprocessor: STOPPED.

        Args:
            count: Number of cycles to execute.

        Returns:
            The step result including state after stepping.

        Raises:
            DebuggerError: If machine is running or step fails.
        """
        request = debugger_pb2.StepRequest(count=count)
        response = self._stub.StepCycle(request)
        if not response.success:
            raise DebuggerError(f"Step cycles failed: {response.error}")
        return StepResult(
            success=response.success,
            error=response.error,
            instructions_executed=response.instructions_executed,
            cycles_executed=response.cycles_executed,
            state=_to_execution_state(response.state),
        )

    # Convenience properties

    @property
    def is_running(self) -> bool:
        """True if the machine is currently running."""
        return self.get_state().is_running

    @property
    def is_stopped(self) -> bool:
        """True if the machine is currently stopped/paused."""
        return not self.is_running

    @property
    def cycle_count(self) -> int:
        """Current CPU cycle count."""
        return self.get_state().cycle_count

    def ensure_running(self) -> None:
        """Resume execution if not already running.

        Requires: any run state.
        Leaves the machine: RUNNING.
        Coprocessor requires: a running host.
        Leaves the coprocessor: RUNNING.
        """
        if not self.is_running:
            self.run()

    def ensure_stopped(self) -> None:
        """Pause execution if not already stopped.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: any run state.
        Leaves the coprocessor: STOPPED.
        """
        if self.is_running:
            self.stop()

    @contextmanager
    def running(self) -> Iterator[None]:
        """Context manager that ensures the emulator is running on entry
        and restores the previous execution state on exit.

        Usage::

            with bbc.debugger.running():
                # emulator is executing
                ...
            # emulator restored to whatever state it was in before

        Requires: any run state.
        Leaves the machine: as it was on entry.
        Coprocessor requires: a running host.
        Leaves the coprocessor: as it was on entry.
        """
        was_running = self.is_running
        self.ensure_running()
        try:
            yield
        finally:
            if was_running:
                self.ensure_running()
            else:
                self.ensure_stopped()

    # Breakpoints

    def condition_variables(self) -> list[ConditionVariable]:
        """Every name a breakpoint or watchpoint condition can use on this
        machine, with what it means, as the server lists it: exactly what its
        condition compiler accepts. A watchpoint's conditions can also name
        the access it judges (``addr``, ``value``, ``write`` and, with shadow
        RAM, ``shadow_access``), listed with scope ``"watchpoint"``.
        """
        descriptor = self._stub.GetCpuDescriptor(debugger_pb2.Empty())
        return [
            ConditionVariable(
                name=variable.name,
                description=variable.description,
                scope=_CONDITION_VARIABLE_SCOPES[variable.scope],
            )
            for variable in descriptor.condition_variables
        ]

    def add_breakpoint(
        self,
        address: int,
        *,
        end_address: int = 0,
        condition: str = "",
        stop_counterpart: bool = False,
        enabled: bool = True,
    ) -> Breakpoint:
        """Add a breakpoint on an address range.

        The breakpoint is evaluated when the program counter reaches any address
        in ``[address, end_address)`` at an instruction boundary, and stops the
        machine when its ``condition`` (if any) is true.

        Args:
            address: Start address (inclusive).
            end_address: End address (exclusive). 0 means ``address + 1`` (a
                single address). Use :attr:`address_space_end` for a full-range breakpoint,
                evaluated at every instruction boundary -- typically paired with
                a ``cycles`` or ``hits`` condition.
            condition: An expression evaluated each time the breakpoint is
                reached; the machine only stops when it is non-zero (true). Empty
                means unconditional. The expression language is C-like:

                - Registers: ``A``, ``X``, ``Y``, ``SP``, ``PC``, ``P`` (``P`` is
                  the full status byte).
                - Status flags, each 0 or 1: ``C``, ``Z``, ``I``, ``D``, ``V``,
                  ``N``.
                - ``cycles`` -- the total CPU cycle count.
                - ``hits`` -- how many times this breakpoint has been reached,
                  counting the current hit.
                - ``mem[expr]`` -- a side-effect-free byte read of memory (e.g.
                  ``mem[0x0070]``).
                - The machine's own latches, read as the hardware holds them
                  (write-only ones included): ``bank`` and ``romsel`` on every
                  model, and on some ``acccon``, ``vdusel``, ``shen`` and the
                  like. :meth:`condition_variables` lists exactly what this
                  machine accepts; any other name is refused, naming it.
                - Literals: decimal, ``0x`` hex, ``0b`` binary, ``true``,
                  ``false``.
                - Operators: arithmetic ``+ - * / %``, bitwise ``& | ^``,
                  comparison ``== != < > <= >=``, logical ``&& || !``, and
                  parentheses for grouping.

                Examples: ``"A == 0x42"``, ``"hits == 5"``, ``"hits % 10 == 0"``,
                ``"cycles >= 100000"``, ``"X > 0 && mem[0x0070] == 0xFF"``,
                ``"N && !Z"``.

                A ``cycles`` condition is evaluated at instruction boundaries, so
                on a running CPU it stops at the first boundary at or after the
                target (never mid-instruction; it may be up to one instruction
                late). While the CPU is halted -- Break/reset held, or jammed on
                a KIL opcode -- there are no boundaries, so a *whole-address-space*
                (``address=0``, ``end_address=``:attr:`address_space_end`) conditional breakpoint
                is evaluated every cycle and stops at exactly the target cycle.
                Unconditional or partial-range breakpoints do not fire while the
                CPU is halted. This is what makes :meth:`Beebium.run_until_or_timeout`
                complete on a halted machine.
            stop_counterpart: Also signal the counterpart processor (host or
                coprocessor) to stop -- used to coordinate breakpoints across the
                Tube.
            enabled: Whether the breakpoint is active immediately. Pass ``False``
                to add it disabled; toggle later with :meth:`enable_breakpoint`
                and :meth:`disable_breakpoint`.

        Returns:
            The new :class:`Breakpoint` (bound to this debugger, so you can call
            ``.remove()`` / ``.disable()`` / ``.enable()`` on it).

        Raises:
            InvalidConditionError: If ``condition`` is not a valid expression.
            DebuggerError: If the breakpoint cannot be added.
        """
        request = debugger_pb2.AddBreakpointRequest(
            start_address=address,
            end_address=end_address,
            condition=condition,
            stop_counterpart=stop_counterpart,
        )
        if not enabled:
            request.enabled = False
        try:
            response = self._stub.AddBreakpoint(request)
        except grpc.RpcError as e:
            if e.code() == grpc.StatusCode.INVALID_ARGUMENT:
                raise InvalidConditionError(e.details()) from e
            raise
        if not response.success:
            raise DebuggerError(f"Failed to add breakpoint at ${address:04X}")
        return Breakpoint(
            id=response.id,
            address=address,
            end_address=end_address or (address + 1),
            condition=condition,
            stop_counterpart=stop_counterpart,
            hit_count=0,
            enabled=enabled,
            _debugger=self,
        )

    @contextmanager
    def breakpoint(
        self,
        address: int,
        *,
        end_address: int = 0,
        condition: str = "",
        stop_counterpart: bool = False,
        enabled: bool = True,
    ) -> Iterator[Breakpoint]:
        """Add a breakpoint for the duration of a ``with`` block.

        Adds the breakpoint on entry and removes it on exit (also on an
        exception). The parameters -- ``address``, ``end_address``, ``condition``
        (including its expression grammar), ``stop_counterpart`` and ``enabled``
        -- are exactly those of :meth:`add_breakpoint`. Yields the new
        :class:`Breakpoint`.

        Usage::

            with bbc.debugger.breakpoint(0xC000, condition="A == 0x42") as bp:
                bbc.debugger.run()
                event = bbc.debugger.wait_for_stop()
                print(bp.id)
        """
        bp = self.add_breakpoint(
            address,
            end_address=end_address,
            condition=condition,
            stop_counterpart=stop_counterpart,
            enabled=enabled,
        )
        try:
            yield bp
        finally:
            bp.remove()

    def remove_breakpoint(self, breakpoint: Breakpoint | int) -> bool:
        """Remove a breakpoint.

        Args:
            breakpoint: A :class:`Breakpoint` (as returned by add_breakpoint) or
                its ID.

        Returns:
            True if removed, False if not found.
        """
        request = debugger_pb2.RemoveBreakpointRequest(id=_bp_id(breakpoint))
        response = self._stub.RemoveBreakpoint(request)
        return response.success

    def list_breakpoints(self) -> list[Breakpoint]:
        """List all active breakpoints.

        Returns:
            List of active breakpoints.
        """
        response = self._stub.ListBreakpoints(debugger_pb2.Empty())
        return [
            Breakpoint(
                id=bp.id,
                address=bp.start_address,
                end_address=bp.end_address,
                condition=bp.condition,
                stop_counterpart=bp.stop_counterpart,
                hit_count=bp.hit_count,
                enabled=bp.enabled,
                _debugger=self,
            )
            for bp in response.breakpoints
        ]

    def enable_breakpoint(self, breakpoint: Breakpoint | int) -> None:
        """Enable a breakpoint (a Breakpoint or its ID)."""
        bp_id = _bp_id(breakpoint)
        request = debugger_pb2.EnableBreakpointRequest(id=bp_id, enabled=True)
        response = self._stub.EnableBreakpoint(request)
        if not response.success:
            raise DebuggerError(f"Breakpoint {bp_id} not found")

    def disable_breakpoint(self, breakpoint: Breakpoint | int) -> None:
        """Disable a breakpoint. Hit count and configuration are preserved."""
        bp_id = _bp_id(breakpoint)
        request = debugger_pb2.EnableBreakpointRequest(id=bp_id, enabled=False)
        response = self._stub.EnableBreakpoint(request)
        if not response.success:
            raise DebuggerError(f"Breakpoint {bp_id} not found")

    @contextmanager
    def suppressed_breakpoint(self, breakpoint: Breakpoint | int) -> Iterator[int]:
        """Temporarily disable a breakpoint, re-enabling on exit."""
        bp_id = _bp_id(breakpoint)
        self.disable_breakpoint(bp_id)
        try:
            yield bp_id
        finally:
            self.enable_breakpoint(bp_id)

    def clear_breakpoints(self) -> int:
        """Remove all breakpoints.

        Returns:
            The number of breakpoints removed.
        """
        response = self._stub.ClearBreakpoints(debugger_pb2.Empty())
        return response.count_removed

    # Watchpoints

    def add_watchpoint(
        self,
        start_address: int,
        end_address: int,
        type: str = "both",
        *,
        condition: str = "",
        stop_counterpart: bool = False,
        enabled: bool = True,
        action: WatchpointAction | None = None,
    ) -> Watchpoint:
        """Add a watchpoint on an address range.

        The watchpoint fires when the CPU reads and/or writes (per ``type``) an
        address in ``[start_address, end_address)`` and its ``condition`` is true.

        Args:
            start_address: Start of range (inclusive).
            end_address: End of range (exclusive).
            type: ``"read"``, ``"write"`` or ``"both"``.
            condition: An expression evaluated on each hit; the machine only stops
                when it is non-zero. Empty means unconditional. See
                :meth:`add_breakpoint` for the full expression grammar. A
                watchpoint's condition can also name the access it judges:
                ``addr``, ``value``, ``write`` (1 for a write) and, on a machine
                with shadow RAM, ``shadow_access`` (1 if it went there), e.g.
                ``"write && value == 0"``. Use ``"false"`` for a recording-only
                watchpoint that never stops.
            stop_counterpart: Also signal the counterpart processor to stop.
            enabled: Whether the watchpoint is active immediately; pass ``False``
                to add it disabled.
            action: Memory writes the server makes when the watchpoint fires,
                and whether the machine then runs on (see
                :class:`WatchpointAction`). ``None``: it stops the machine.

        Returns:
            The new :class:`Watchpoint` (bound to this debugger, so you can call
            ``.remove()`` / ``.disable()`` / ``.enable()`` on it).

        Raises:
            InvalidConditionError: If ``condition`` is not a valid expression.
            DebuggerError: If the watchpoint cannot be added.
        """
        type_map = {
            "read": debugger_pb2.WATCHPOINT_READ,
            "write": debugger_pb2.WATCHPOINT_WRITE,
            "both": debugger_pb2.WATCHPOINT_BOTH,
        }
        request = debugger_pb2.AddWatchpointRequest(
            start_address=start_address,
            end_address=end_address,
            type=type_map.get(type, debugger_pb2.WATCHPOINT_BOTH),
            condition=condition,
            stop_counterpart=stop_counterpart,
        )
        if not enabled:
            request.enabled = False
        if action is not None:
            request.action.CopyFrom(action._to_proto())
        try:
            response = self._stub.AddWatchpoint(request)
        except grpc.RpcError as e:
            if e.code() == grpc.StatusCode.INVALID_ARGUMENT:
                raise InvalidConditionError(e.details()) from e
            if e.code() == grpc.StatusCode.OUT_OF_RANGE:
                raise DebuggerError(e.details()) from e
            raise
        if not response.success:
            raise DebuggerError(
                f"Failed to add watchpoint at ${start_address:04X}-${end_address:04X}"
            )
        return Watchpoint(
            id=response.id,
            start_address=start_address,
            end_address=end_address,
            type=type,
            condition=condition,
            stop_counterpart=stop_counterpart,
            hit_count=0,
            enabled=enabled,
            action=action,
            _debugger=self,
        )

    @contextmanager
    def watchpoint(
        self,
        start_address: int,
        end_address: int,
        type: str = "both",
        *,
        condition: str = "",
        stop_counterpart: bool = False,
        enabled: bool = True,
        action: WatchpointAction | None = None,
    ) -> Iterator[Watchpoint]:
        """Add a watchpoint for the duration of a ``with`` block.

        Adds it on entry and removes it on exit (also on an exception). The
        parameters are those of :meth:`add_watchpoint`. Yields the new
        :class:`Watchpoint`.

        Usage::

            with bbc.debugger.watchpoint(0xFE00, 0xFF00, "write") as wp:
                bbc.debugger.run()
                event = bbc.debugger.wait_for_stop()
        """
        wp = self.add_watchpoint(
            start_address,
            end_address,
            type,
            condition=condition,
            stop_counterpart=stop_counterpart,
            enabled=enabled,
            action=action,
        )
        try:
            yield wp
        finally:
            wp.remove()

    def remove_watchpoint(self, watchpoint: Watchpoint | int) -> bool:
        """Remove a watchpoint (a Watchpoint or its ID)."""
        request = debugger_pb2.RemoveWatchpointRequest(id=_wp_id(watchpoint))
        response = self._stub.RemoveWatchpoint(request)
        return response.success

    def list_watchpoints(self) -> list[Watchpoint]:
        """List all active watchpoints."""
        response = self._stub.ListWatchpoints(debugger_pb2.Empty())
        type_map = {
            debugger_pb2.WATCHPOINT_READ: "read",
            debugger_pb2.WATCHPOINT_WRITE: "write",
            debugger_pb2.WATCHPOINT_BOTH: "both",
        }
        return [
            Watchpoint(
                id=wp.id,
                start_address=wp.start_address,
                end_address=wp.end_address,
                type=type_map.get(wp.type, "both"),
                condition=wp.condition,
                stop_counterpart=wp.stop_counterpart,
                hit_count=wp.hit_count,
                enabled=wp.enabled,
                action=WatchpointAction._from_proto(wp.action) if wp.HasField("action") else None,
                fired_count=wp.fired_count,
                _debugger=self,
            )
            for wp in response.watchpoints
        ]

    def enable_watchpoint(self, watchpoint: Watchpoint | int) -> None:
        """Enable a watchpoint (a Watchpoint or its ID)."""
        wp_id = _wp_id(watchpoint)
        request = debugger_pb2.EnableWatchpointRequest(id=wp_id, enabled=True)
        response = self._stub.EnableWatchpoint(request)
        if not response.success:
            raise DebuggerError(f"Watchpoint {wp_id} not found")

    def disable_watchpoint(self, watchpoint: Watchpoint | int) -> None:
        """Disable a watchpoint. Hit count and configuration are preserved."""
        wp_id = _wp_id(watchpoint)
        request = debugger_pb2.EnableWatchpointRequest(id=wp_id, enabled=False)
        response = self._stub.EnableWatchpoint(request)
        if not response.success:
            raise DebuggerError(f"Watchpoint {wp_id} not found")

    @contextmanager
    def suppressed_watchpoint(self, watchpoint: Watchpoint | int) -> Iterator[int]:
        """Temporarily disable a watchpoint, re-enabling on exit."""
        wp_id = _wp_id(watchpoint)
        self.disable_watchpoint(wp_id)
        try:
            yield wp_id
        finally:
            self.enable_watchpoint(wp_id)

    def clear_watchpoints(self) -> int:
        """Remove all watchpoints. Returns the count removed."""
        response = self._stub.ClearWatchpoints(debugger_pb2.Empty())
        return response.count_removed

    # Event streaming

    def watch_execution_state(self, *, timeout: float = DEFAULT_TIMEOUT) -> Iterator[ExecutionStateEvent]:
        """Stream execution state change events from the server.

        The server sends the current state immediately, then pushes events
        whenever the execution state changes (breakpoint hit, manual stop,
        run resumed, etc.).

        Args:
            timeout: Wall-clock deadline in seconds. When expired, the gRPC
                stream raises ``DEADLINE_EXCEEDED`` which is converted to
                :class:`DebuggerError`.

        Yields:
            ExecutionStateEvent for each state change.

        Raises:
            DebuggerError: If the timeout expires before the stream ends
                naturally.
        """
        request = debugger_pb2.WatchExecutionStateRequest()
        try:
            for response in self._stub.WatchExecutionState(request, timeout=timeout):
                yield _to_execution_state_event(response)
        except grpc.RpcError as e:
            if e.code() == grpc.StatusCode.DEADLINE_EXCEEDED:
                raise ExecutionWaitTimeout(
                    f"Timed out waiting for execution state event after {timeout}s"
                ) from None
            raise

    def wait_for_stop(
        self, *, timeout: float = DEFAULT_TIMEOUT, since: int | None = None
    ) -> ExecutionStateEvent:
        """Wait for the machine to stop executing.

        Subscribes to the execution state stream and waits for a stopped
        event with a higher sequence number than the stream's initial
        snapshot. This handles the case where the server coalesces
        running+stopped events when a breakpoint fires immediately.

        With ``since``, the wait counts stops from that execution-state
        sequence number instead (``ExecutionState.sequence``, as
        :meth:`get_state` and :meth:`stop` return it): a machine already
        stopped with a newer sequence returns at once, from the stream's
        initial snapshot, whose message is the state's halt reason (its
        ``reason`` stays ``STOP_REASON_UNKNOWN``: a snapshot does not say
        which kind of stop it was). That is the form for a REPL, where by the time a
        person has typed the wait the machine may long since have stopped::

            before = bbc.debugger.get_state()
            bbc.debugger.run()
            bbc.basic.type_and_enter('PRINT "Hello"')
            bbc.debugger.wait_for_stop(since=before.sequence)

        Read ``before`` while the machine is stopped, before ``run()``: every
        run and every stop after it has a higher sequence number, so the
        wait cannot miss the stop it is for, however late it starts.

        In a script, to *resume and then* wait for the next stop, use
        :meth:`run_and_wait_for_stop`: pairing ``ensure_running()`` with this
        method without ``since`` races a breakpoint that fires before this
        call subscribes.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: a running host.
        Leaves the coprocessor: STOPPED.

        Args:
            timeout: Wall-clock deadline in seconds for the entire wait.
            since: The execution-state sequence number to count stops from.
                None (the default) counts from the stream's initial snapshot,
                so only a stop after this call subscribes is returned.

        Returns:
            The event that caused the machine to stop.

        Raises:
            DebuggerError: If the timeout expires or the stream ends without
                a stop event.
        """
        stream = self.watch_execution_state(timeout=timeout)
        initial = next(stream, None)
        if initial is None:
            raise DebuggerError("Execution state stream ended without a stop event")
        if since is None:
            since = initial.state.sequence
        elif not initial.state.is_running and initial.state.sequence > since:
            # The stream's initial snapshot carries no message, and no
            # StopReason (it says STOP_REASON_UNKNOWN); give it the state's
            # halt reason as its message, as a stop event's is.
            return replace(initial, message=initial.message or initial.state.halt_reason)
        for event in stream:
            if not event.state.is_running and event.state.sequence > since:
                return event
        raise DebuggerError("Execution state stream ended without a stop event")

    def run_and_wait_for_stop(
        self, *, timeout: float = DEFAULT_TIMEOUT
    ) -> ExecutionStateEvent:
        """Resume execution and wait for the next stop; return the stop event.

        A machine stopped on a breakpoint steps over it (see :meth:`run`), so
        the wait ends at the next stop, not at once where it already is.

        Race-free: it subscribes to the execution-state stream *before* resuming,
        so a breakpoint or watchpoint that fires immediately is never missed.
        Prefer this over ``ensure_running()`` followed by :meth:`wait_for_stop`,
        which can miss a stop that happens before ``wait_for_stop`` subscribes.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: a running host.
        Leaves the coprocessor: STOPPED.

        Args:
            timeout: Wall-clock deadline in seconds for the wait.

        Returns:
            The event that stopped the machine.

        Raises:
            DebuggerError: If the timeout expires or the stream ends without a
                stop event.
        """
        return self._resume_and_wait_for_stop(self.ensure_running, timeout)

    def _resume_and_wait_for_stop(
        self, resume: Callable[[], None], timeout: float
    ) -> ExecutionStateEvent:
        """Subscribe, call `resume`, and return the next stop event."""
        stream = self.watch_execution_state(timeout=timeout)
        initial_sequence = next(stream).state.sequence
        resume()
        for event in stream:
            if not event.state.is_running and event.state.sequence > initial_sequence:
                return event
        raise DebuggerError("Execution state stream ended without a stop event")

    def run_to_cycle(
        self,
        target_cycles: int,
        *,
        clock_hz: int,
        wall_timeout: float,
        stop_counterpart: bool = False,
        resume: Callable[[], None] | None = None,
    ) -> ExecutionState:
        """Run until the cycle count reaches `target_cycles`, then return the stopped state.

        Installs a whole-address-space ``cycles >= N`` breakpoint (removed again
        on return), so the machine stops at the first instruction boundary at
        or after the target. The wait is bounded by `wall_timeout`; see
        :func:`wall_timeout_for` for a deadline scaled to the emulated length.

        The deadline is kept on the monotonic clock. gRPC keeps a call's deadline
        on the wall clock, so it can expire early (the system clock stepping
        forward, say); if the stream reports its deadline before this one has
        passed, the wait subscribes again for the time that remains -- without
        resuming anything, and returning at once if the machine has already
        stopped.

        On expiry the wait never retries: it reads the cycle count and raises a
        :class:`DebuggerError` saying which of two things happened -- the host
        is slow ("slow host: ran X of Y emulated seconds in Z s wall
        (throughput W x)") or the machine made no progress at all ("no emulated
        progress in Z s: machine stuck"). The machine is left as it was at the
        deadline; callers stop it in their own cleanup.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: a running host.
        Leaves the coprocessor: STOPPED.

        Args:
            target_cycles: The cycle count to run to.
            clock_hz: The CPU clock, for reporting progress in emulated seconds.
            wall_timeout: Wall-clock deadline in seconds for the wait.
            stop_counterpart: Also stop the counterpart processor at the target.
            resume: Starts execution once the wait is subscribed; defaults to
                resuming this processor.

        Raises:
            DebuggerError: If the target is not reached within `wall_timeout`.
        """
        start_cycles = self.cycle_count

        def timed_out(elapsed: float) -> DebuggerError:
            ran_seconds = (self.cycle_count - start_cycles) / clock_hz
            wanted_seconds = (target_cycles - start_cycles) / clock_hz
            if ran_seconds > 0:
                return DebuggerError(
                    f"slow host: ran {ran_seconds:.1f} of {wanted_seconds:.1f} emulated "
                    f"seconds in {elapsed:.0f} s wall "
                    f"(throughput {ran_seconds / elapsed:.2f}x)"
                )
            return DebuggerError(f"no emulated progress in {elapsed:.0f} s: machine stuck")

        return self._run_to_condition(
            f"cycles >= {target_cycles}",
            wall_timeout=wall_timeout,
            timed_out=timed_out,
            stop_counterpart=stop_counterpart,
            resume=resume,
        )

    def _run_to_condition(
        self,
        condition: str,
        *,
        wall_timeout: float,
        timed_out: Callable[[float], DebuggerError],
        stop_counterpart: bool = False,
        resume: Callable[[], None] | None = None,
    ) -> ExecutionState:
        """Run until a whole-address-space breakpoint on `condition` stops the machine.

        The machinery of :meth:`run_to_cycle`, for any condition: the
        breakpoint is installed for the duration of the call, the wait is
        subscribed before execution resumes, and it stops at the first
        instruction boundary where the condition holds. On the wall-clock
        deadline, ``timed_out(elapsed_seconds)`` makes the error raised, so the
        caller can say what progress was made. Leaves the machine stopped, as
        :meth:`run_to_cycle` does.

        Args:
            condition: A breakpoint condition (see ``describe-conditions``).
            wall_timeout: Wall-clock deadline in seconds for the wait.
            timed_out: Makes the error for an expired deadline, given the
                seconds elapsed.
            stop_counterpart: Also stop the counterpart processor.
            resume: Starts execution once the wait is subscribed; defaults to
                resuming this processor.

        Raises:
            DebuggerError: If the condition does not stop the machine within
                `wall_timeout`.
        """
        started = time.monotonic()
        deadline = started + wall_timeout
        resume = resume or self.ensure_running
        resumed = False
        with self.breakpoint(
            0,
            end_address=self.address_space_end,
            condition=condition,
            stop_counterpart=stop_counterpart,
        ):
            while True:
                try:
                    stream = self.watch_execution_state(
                        timeout=max(deadline - time.monotonic(), 0.001)
                    )
                    initial = next(stream).state
                    if not resumed:
                        resume()
                        resumed = True
                    elif not initial.is_running:
                        # Stopped while this wait was re-subscribing.
                        return initial
                    for event in stream:
                        if not event.state.is_running and event.state.sequence > initial.sequence:
                            return event.state
                    raise DebuggerError("Execution state stream ended without a stop event")
                except ExecutionWaitTimeout:
                    if time.monotonic() < deadline:
                        continue  # gRPC's wall-clock deadline expired early
                raise timed_out(time.monotonic() - started) from None

    # Run-to helper

    def run_to(
        self,
        address: int,
        *,
        end_address: int = 0,
        condition: str = "",
        stop_counterpart: bool = False,
        skip_current: bool = False,
        timeout: float = DEFAULT_TIMEOUT,
    ) -> ExecutionState:
        """Run to a temporary breakpoint, then return the stopped state.

        Sets a breakpoint (removed again on return, even on error), subscribes to
        the execution-state stream *before* starting -- so it never misses a
        breakpoint that fires immediately -- runs, and waits for the stop. The
        machine is left stopped at the breakpoint.

        By default, if the PC is already at ``address`` (or within the range up
        to ``end_address``) the breakpoint fires at once and no cycles run. Pass
        ``skip_current=True`` to run to the *next* arrival instead: the server
        steps over the instruction the machine is stopped on (see :meth:`run`).
        This steps a loop one iteration at a time::

            while ...:
                bbc.debugger.run_to(labels["tick_done"], skip_current=True)

        This is debugger control -- it stops at a *PC address* in real time.
        Contrast :meth:`Beebium.run_until_or_timeout`, which fast-forwards
        emulated time until an arbitrary *predicate* (checked via peek) holds.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: a running host.
        Leaves the coprocessor: STOPPED.

        Args:
            address: Start address to break at.
            end_address: End of the range (exclusive); 0 means a single address.
            condition: An expression that must be true to stop; see
                :meth:`add_breakpoint` for the grammar. Empty is unconditional.
            stop_counterpart: Also signal the counterpart processor to stop.
            skip_current: If the machine is stopped with the PC already at the
                breakpoint, run to the next arrival rather than stopping at
                once. :meth:`measure` relies on the default to count an
                arrival it is already at.
            timeout: Wall-clock deadline in seconds. If the breakpoint is not hit
                within this time, a :class:`DebuggerError` is raised.

        Returns:
            The execution state after hitting the breakpoint.

        Raises:
            DebuggerError: If the breakpoint cannot be set, or if the timeout
                expires before the breakpoint is hit.
        """
        def resume() -> None:
            if not self.is_running:
                self.run(stop_at_current=not skip_current)

        with self.breakpoint(
            address,
            end_address=end_address,
            condition=condition,
            stop_counterpart=stop_counterpart,
        ):
            return self._resume_and_wait_for_stop(resume, timeout).state

    def measure(
        self,
        start_pc: int,
        end_pc: int,
        *,
        repeat: int = 1,
        timeout: float = DEFAULT_TIMEOUT,
    ) -> Measurement:
        """Measure the CPU cycles taken to get from ``start_pc`` to ``end_pc``.

        Each pass runs to ``start_pc`` (starting at once if the machine is
        already stopped there), notes the cycle count, then runs to the next
        arrival at ``end_pc`` (see ``run_to``'s ``skip_current``). Both stops
        are at instruction boundaries, so a pass counts the cycles of every
        instruction from the one at ``start_pc`` up to, but not including, the
        one at ``end_pc``. With ``start_pc == end_pc`` a pass is one trip round
        a loop, and repeated passes are consecutive trips. The machine is left
        stopped at ``end_pc``.

        Requires: any run state.
        Leaves the machine: STOPPED.
        Coprocessor requires: a running host.
        Leaves the coprocessor: STOPPED.

        Args:
            start_pc: Address of the first instruction measured.
            end_pc: Address of the instruction that ends the measurement.
            repeat: Number of passes, each starting at the first arrival at
                ``start_pc`` from where the previous pass ended.
            timeout: Wall-clock deadline in seconds for each run to a PC.

        Returns:
            The cycles elapsed in each pass.

        Raises:
            ValueError: If ``repeat`` is less than 1.
            DebuggerError: If a PC is not reached within the timeout.
        """
        if repeat < 1:
            raise ValueError(f"repeat must be at least 1, not {repeat}")
        samples = []
        for _ in range(repeat):
            start = self.run_to(start_pc, timeout=timeout)
            end = self.run_to(end_pc, skip_current=True, timeout=timeout)
            samples.append(end.cycle_count - start.cycle_count)
        return Measurement(samples=tuple(samples))
