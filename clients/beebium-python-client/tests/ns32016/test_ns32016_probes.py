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

"""The ns32k-probe programs under the plugin, against the results of a real board: an NS32016 Rev K
and an NS32081 Rev D at 6 MHz with Pandora V2.00 [M]. These are the check on the whole of it together:
the core, the board, Pandora, the Tube and Beebium's own host and disc.

Slow and skipped in CI; they also skip without the ns32k-probe checkout (ns32016_probe.py). Run with
`pytest -m slow`.
"""
import pytest

import ns32016_probe as probe

BOARD_DIRPATH = probe.RESULTS_DIRPATH / "2026-12-11-cruxinc"
HEADER_BYTES = 256  # before the records: the run's circumstances, not a test's result


@pytest.mark.slow
def test_probe_gives_the_boards_results(tmp_path):
    """PROBE, build 614A46EE: 45 tests of doubtful behaviour. Every test record is the board's, byte
    for byte, which is stricter than ns32k-probe's own comparison."""
    program = probe.rebuilt_program("PROBE", "build", tmp_path)
    results_filepath = probe.run_probe("PROBE", program, "RESULTS", tmp_path, emulated_seconds=300.0)
    comparison = probe.probe_tool("compare", BOARD_DIRPATH / "RESULTS", results_filepath,
                                  "--manifest", BOARD_DIRPATH / "manifest-614A46EE.json")
    print(comparison)
    assert "45 of 45 tests gave the same result." in comparison
    board, ours = (BOARD_DIRPATH / "RESULTS").read_bytes(), results_filepath.read_bytes()
    print("header bytes that differ:", [(hex(i), hex(b), hex(o)) for i, (b, o) in
                                        enumerate(zip(board[:HEADER_BYTES], ours)) if b != o])
    assert ours[HEADER_BYTES:] == board[HEADER_BYTES:]
