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

"""Debugger conditions name the machine's latches and the CPU's own registers; the server
lists them (#186, #336)."""

from __future__ import annotations

from pathlib import Path

import pytest

from beebium.client.debugger import ExecutionWaitTimeout
from beebium.client.exceptions import InvalidConditionError, MemoryAccessError
from beebium.client.screen import read_mode7_cells

# On every model: the beam (#196).
BEAM = {"crtc_row", "crtc_column", "raster", "cycles_since_vsync", "display_enabled",
        "in_vsync", "odd_field", "field"}


@pytest.mark.parametrize(
    ("variant", "machine_names", "watchpoint_names"),
    [
        ("model-b", {"bank", "romsel"}, {"addr", "value", "write"}),
        ("model-b-plus", {"bank", "romsel", "acccon", "andy", "vdusel", "vdu"},
         {"addr", "value", "write", "shadow_access"}),
        ("model-b-integra-b",
         {"bank", "romsel", "ramsel", "shen", "prven", "memsel", "prvs1", "prvs4", "prvs8"},
         {"addr", "value", "write", "shadow_access"}),
    ],
)
def test_the_server_lists_each_models_names(launch_bbc, variant, machine_names,
                                            watchpoint_names) -> None:
    bbc = launch_bbc(variant=variant)
    variables = bbc.debugger.condition_variables()
    by_scope: dict[str, set[str]] = {}
    for variable in variables:
        assert variable.description
        by_scope.setdefault(variable.scope, set()).add(variable.name)
    assert by_scope["machine"] == machine_names | BEAM
    assert by_scope["watchpoint"] == watchpoint_names
    assert {"A", "X", "Y", "PC", "cycles", "hits"} <= by_scope["built_in"]


def test_a_listed_name_works_and_an_unknown_one_is_refused_by_name(launch_bbc) -> None:
    bbc = launch_bbc(variant="model-b-plus")
    with bbc.debugger.breakpoint(0x0400, condition="vdusel && bank == 15"):
        pass
    with pytest.raises(InvalidConditionError, match="no variable 'shen' on model-b-plus"):
        bbc.debugger.add_breakpoint(0x0400, condition="shen")
    with pytest.raises(InvalidConditionError, match="'value' in a breakpoint condition"):
        bbc.debugger.add_breakpoint(0x0400, condition="value == 0")
    watchpoint = bbc.debugger.add_watchpoint(0x3000, 0x8000, "write",
                                             condition="vdusel && !shadow_access")
    watchpoint.remove()


# --- The AES: conditions name the ARM's registers (#336) ---

_AES_ROM_FILEPATH = (Path(__file__).resolve().parents[3] / "src" / "extensions" / "acorn-aes-coprocessor"
                     / "roms" / "acorn-aes-executive_1_00.rom")


@pytest.fixture
def aes_at_prompt(launch_bbc, beebium_roms_dirpath: Path):
    """A Model B with DFS 2.26 (the host's Tube code) and the AES, at the Executive's A* prompt,
    the ARM stopped in its idle loop. Skips without the AES ROM or DFS 2.26."""
    dfs = beebium_roms_dirpath / "acorn-dfs_2_26.rom"
    if not _AES_ROM_FILEPATH.is_file() or not dfs.is_file():
        pytest.skip("needs the AES Executive ROM and DFS 2.26")
    bbc = launch_bbc(extra_args=["--fdc", "acorn-1770", "--sideways", f"slot=14:type=rom:image={dfs}",
                                 "--tube-aes", f"rom={_AES_ROM_FILEPATH}"],
                     startup_timeout=20.0)

    def at_prompt() -> bool:
        rows = [row.rstrip(b" ") for row in read_mode7_cells(bbc)]
        rows = [row for row in rows if row]
        return bool(rows) and b"A*" in rows[-1]

    assert bbc.run_until_or_timeout(at_prompt, emulated_seconds=20)
    bbc.debugger.run()
    with bbc.coprocessor() as aes:
        aes.debugger.stop()
        yield bbc, aes


def test_aes_conditions_name_the_arms_registers_and_flags(aes_at_prompt) -> None:
    _, aes = aes_at_prompt
    names = {v.name for v in aes.debugger.condition_variables() if v.scope == "built_in"}
    assert {f"R{n}" for n in range(16)} | {"PSR", "N", "Z", "C", "V", "I", "F", "cycles", "hits"} <= names
    assert not {"A", "X", "Y", "PC", "P"} & names


def test_aes_breakpoint_on_r15_stops_at_the_loop(aes_at_prompt) -> None:
    _, aes = aes_at_prompt
    loop = aes.cpu.registers["R15"]
    with aes.debugger.breakpoint(loop, condition=f"R15 == {loop:#x} && hits >= 1"):
        event = aes.debugger.run_and_wait_for_stop(timeout=5)
    assert event.state.halt_reason == f"breakpoint at ${loop:04X}"
    assert aes.cpu.registers["R15"] == loop


def test_aes_breakpoint_on_a_condition_that_never_holds_does_not_stop(aes_at_prompt) -> None:
    _, aes = aes_at_prompt
    loop = aes.cpu.registers["R15"]
    with aes.debugger.breakpoint(loop, condition=f"R15 != {loop:#x}"):
        with pytest.raises(ExecutionWaitTimeout):
            aes.debugger.run_and_wait_for_stop(timeout=1)
    aes.debugger.stop()


def test_aes_refuses_a_6502_name_listing_the_arms(aes_at_prompt) -> None:
    _, aes = aes_at_prompt
    with pytest.raises(InvalidConditionError, match=r"no variable 'PC' on AES; available: R0, R1, "):
        aes.debugger.add_breakpoint(0x1000, condition="PC == 0")


def test_aes_mem_reaches_the_rom_at_26_bits(aes_at_prompt) -> None:
    _, aes = aes_at_prompt
    loop = aes.cpu.registers["R15"]
    rom_byte = aes.memory.region("rom").peek[0x3000000]
    with aes.debugger.breakpoint(loop, condition=f"mem[0x3000000] == {rom_byte:#x}"):
        aes.debugger.run_and_wait_for_stop(timeout=5)


def test_aes_plain_write_to_rom_is_refused(aes_at_prompt) -> None:
    _, aes = aes_at_prompt
    before = aes.memory.region("rom").peek.read(0x3000000, 4)
    with pytest.raises(MemoryAccessError, match=r"Memory at \$3000000 cannot be written by the debugger on AES"):
        aes.memory.address.bus[0x3000000] = before[0] ^ 0xFF
    assert aes.memory.region("rom").peek.read(0x3000000, 4) == before
    aes.memory.address.bus[0x8000] = 0x42  # RAM takes it
    assert aes.memory.address.peek[0x8000] == 0x42
