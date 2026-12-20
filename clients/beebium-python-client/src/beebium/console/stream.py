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

"""Plain text from the bytes the machine sends to its screen driver."""

from __future__ import annotations

# How many bytes follow each VDU control code, for those that take any
# (BBC User Guide, chapter 34).
_PARAMETER_COUNTS = {1: 1, 17: 1, 18: 2, 19: 5, 22: 1, 23: 9, 24: 8, 25: 5, 28: 4, 29: 4, 31: 2}

_LINE_FEED = 10
_CLEAR_SCREEN = 12
_RETURN = 13
_MODE = 22
_HOME = 30
_MOVE_CURSOR = 31
_DELETE = 127


class VduText:
    """Turns a stream of VDU codes into text, however the stream is divided.

    Control codes and their parameters are left out. DELETE takes back the
    character before it. What starts at a new place on the screen, after a
    change of mode or a cursor movement, starts a new line. The MOS ends a line
    with line feed and return, and a co-processor's system often with return
    and line feed; both are one new line.
    """

    def __init__(self) -> None:
        self._lines: list[str] = [""]
        self._parameters_to_skip = 0
        self._at_line_start = False  # by a return, or a move, on a line with text

    def feed(self, data: bytes) -> None:
        for code in data:
            if self._parameters_to_skip:
                self._parameters_to_skip -= 1
            elif code == _LINE_FEED:
                self._lines.append("")
                self._at_line_start = False
            elif code == _DELETE:
                self._lines[-1] = self._lines[-1][:-1]
            elif code >= 32:
                if self._at_line_start and self._lines[-1]:
                    self._lines.append("")
                self._at_line_start = False
                self._lines[-1] += chr(code)
            else:
                if code in (_RETURN, _CLEAR_SCREEN, _MODE, _HOME, _MOVE_CURSOR):
                    self._at_line_start = True
                self._parameters_to_skip = _PARAMETER_COUNTS.get(code, 0)

    @property
    def text(self) -> str:
        return "\n".join(self._lines)

    @property
    def line_count(self) -> int:
        """Lines so far, the unfinished last one included."""
        return len(self._lines)

    @property
    def last_line(self) -> str:
        """The unfinished line: a prompt, once the machine waits at one."""
        return "" if self._at_line_start else self._lines[-1].rstrip(" ")
