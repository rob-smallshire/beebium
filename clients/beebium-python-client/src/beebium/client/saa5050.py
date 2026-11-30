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

"""SAA5050 teletext character generator access for the beebium client."""

from __future__ import annotations

import enum
from dataclasses import dataclass

from beebium.client._proto import debugger_pb2, debugger_pb2_grpc
from beebium.client._repr import facade_repr

FLASH_CYCLE_FIELDS = 64
FLASH_HIDDEN_FIELDS = 16


class CharacterSet(enum.Enum):
    """The SAA5050's character sets."""

    ALPHA = debugger_pb2.SAA5050_CHARACTER_SET_ALPHA
    CONTIGUOUS_GRAPHICS = debugger_pb2.SAA5050_CHARACTER_SET_CONTIGUOUS_GRAPHICS
    SEPARATED_GRAPHICS = debugger_pb2.SAA5050_CHARACTER_SET_SEPARATED_GRAPHICS


@dataclass(frozen=True)
class Saa5050State:
    """A snapshot of the SAA5050, the Mode 7 character generator.

    The attributes are those in force at this point of the line; the chip
    clears them at the start of every line, so between lines they read as the
    defaults.
    """

    line: int
    """The chip's line within the character row, 0-9 (cleared by DEW, advanced by LOSE)."""
    crs: bool
    """CRS, from the 6845's RA0: which of each font line's two rounded lines is drawn."""
    glyph_line: int
    """The line of the 20-line expanded glyph: 2 x line + CRS."""
    flash_field: int
    """The flash cycle's field count, 0-63, stepped at each DEW leading edge."""
    flash_visible: bool
    """Whether flashing characters show on this field (hidden for fields 0-15)."""
    foreground: int
    """The foreground colour, 0-7."""
    background: int
    """The background colour, 0-7."""
    character_set: CharacterSet
    """Alpha, or the graphics set in use."""
    graphics_character_set: CharacterSet
    """Contiguous or separated: the set the graphics codes select."""
    text_hidden_by_flash: bool
    """Flash is set and the cycle is in its hidden phase."""
    conceal: bool
    """Conceal Display."""
    hold: bool
    """Hold Graphics."""
    held_character: int
    """The code of the mosaic Hold Graphics shows, 0 for none."""
    double_height: bool
    """Double Height is set."""
    row_has_double_height: bool
    """Double Height was set somewhere on this row."""
    double_height_bottom_half: bool
    """This row is the bottom half of a double-height row."""

    def __str__(self) -> str:
        phase = "visible" if self.flash_visible else "hidden"
        lines = [
            f"Line {self.line} (glyph line {self.glyph_line}, CRS {int(self.crs)})",
            f"Flash field {self.flash_field}/{FLASH_CYCLE_FIELDS} ({phase})",
            f"Colours fg {self.foreground} bg {self.background}, "
            f"{self.character_set.name.lower()} "
            f"(graphics {self.graphics_character_set.name.lower()})",
        ]
        flags = [
            name for name, on in (
                ("flash-hidden", self.text_hidden_by_flash),
                ("conceal", self.conceal),
                ("hold", self.hold),
                ("double-height", self.double_height),
                ("row-double-height", self.row_has_double_height),
                ("bottom-half", self.double_height_bottom_half),
            ) if on
        ]
        if self.hold:
            flags.append(f"held 0x{self.held_character:02x}")
        lines.append("Attributes: " + (", ".join(flags) if flags else "none"))
        return "\n".join(lines)


class Saa5050:
    """The SAA5050 teletext character generator (Mode 7).

    Usage:
        state = bbc.saa5050.state
        print(state.flash_field, state.flash_visible)
    """

    def __init__(self, stub: debugger_pb2_grpc.DeviceInspectionStub):
        """Create an SAA5050 interface.

        Args:
            stub: The gRPC stub for the DeviceInspection service.
        """
        self._stub = stub

    def __repr__(self) -> str:
        return facade_repr(self, "the SAA5050 teletext character generator")

    @property
    def state(self) -> Saa5050State:
        """Get the chip's current state."""
        response = self._stub.GetSaa5050State(debugger_pb2.GetSaa5050StateRequest())
        return Saa5050State(
            line=response.line,
            crs=response.crs,
            glyph_line=response.glyph_line,
            flash_field=response.flash_field,
            flash_visible=response.flash_visible,
            foreground=response.foreground,
            background=response.background,
            character_set=CharacterSet(response.character_set),
            graphics_character_set=CharacterSet(response.graphics_character_set),
            text_hidden_by_flash=response.text_hidden_by_flash,
            conceal=response.conceal,
            hold=response.hold,
            held_character=response.held_character,
            double_height=response.double_height,
            row_has_double_height=response.row_has_double_height,
            double_height_bottom_half=response.double_height_bottom_half,
        )
