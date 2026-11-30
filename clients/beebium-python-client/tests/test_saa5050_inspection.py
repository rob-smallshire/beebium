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

"""The SAA5050 through DeviceInspection: bbc.saa5050.state.

The flash cycle steps once per field, so between two reads it advances by the
fields the CRTC counted (CrtcState.field, which nothing resets). Break does not
reset the chip (#322), so the cycle runs on through it.
"""

from __future__ import annotations

from beebium.client import Beebium
from beebium.client.saa5050 import FLASH_CYCLE_FIELDS, FLASH_HIDDEN_FIELDS, CharacterSet, Saa5050State
from beebium.client.screen import screen_contains


def _boot_to_prompt(bbc: Beebium) -> None:
    bbc.debugger.stop()
    assert bbc.run_until_or_timeout(lambda: screen_contains(bbc, ">"), emulated_seconds=10.0)


def test_the_state_describes_the_chip(bbc: Beebium) -> None:
    _boot_to_prompt(bbc)
    state = bbc.saa5050.state
    assert isinstance(state, Saa5050State)
    assert 0 <= state.line < 10
    assert state.glyph_line == 2 * state.line + int(state.crs)
    assert 0 <= state.flash_field < FLASH_CYCLE_FIELDS
    assert state.flash_visible == (state.flash_field >= FLASH_HIDDEN_FIELDS)
    assert 0 <= state.foreground < 8 and 0 <= state.background < 8
    assert isinstance(state.character_set, CharacterSet)
    assert "Flash field" in str(state)
    assert "SAA5050" in repr(bbc.saa5050)


def test_the_flash_cycle_steps_once_per_field(bbc: Beebium) -> None:
    _boot_to_prompt(bbc)
    for fields in (1, 7, 30, 64, 70):
        field_before = bbc.crtc.state.field
        flash_before = bbc.saa5050.state.flash_field
        bbc.run_fields(fields)
        fields_run = bbc.crtc.state.field - field_before
        assert fields_run == fields
        assert bbc.saa5050.state.flash_field == (flash_before + fields_run) % FLASH_CYCLE_FIELDS


def test_break_does_not_reset_the_flash_cycle(bbc: Beebium) -> None:
    _boot_to_prompt(bbc)
    bbc.run_fields(20)
    field_before = bbc.crtc.state.field
    flash_before = bbc.saa5050.state.flash_field
    bbc.debugger.ensure_running()
    bbc.keyboard.press_break()
    bbc.debugger.stop()
    fields_run = bbc.crtc.state.field - field_before
    assert bbc.saa5050.state.flash_field == (flash_before + fields_run) % FLASH_CYCLE_FIELDS
