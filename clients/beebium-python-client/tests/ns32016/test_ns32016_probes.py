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
import re

import pytest

import ns32016_probe as probe

BOARD_DIRPATH = probe.RESULTS_DIRPATH / "2026-12-11-cruxinc"
HEADER_BYTES = 256  # before the records: the run's circumstances, not a test's result
RECORD_BYTES = 128
# PROBE6's records that are not compared. Its tests 303 to 305 write to a constant, which is undefined
# and by decision not pursued: the core throws the result away. On the board 303 spoiled the SP that the
# program had saved, so that 313 (operand.jsr-register) ran on another stack, and 304 and 305 crashed it.
PROBE6_NOT_COMPARED = (304, 305, 313)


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


def _slowest_safe_paces(report):
    """The rows of a PROBE5 report that find the fastest pace at which nothing is lost, as
    {heading: microseconds a byte, or a pair}."""
    paces, heading = {}, ""
    for line in report.splitlines():
        if line and not line.startswith(" "):
            heading = line
        elif found := re.search(r"right from +\d+ host cycles \(([\d.]+) us\)", line):
            paces[heading] = float(found[1])
    return paces


@pytest.mark.slow
def test_probe5_finds_the_boards_transfer_edges(tmp_path):
    """PROBE5, build 0C062F77: how fast the host may pace each of Pandora's transfer types before
    bytes are lost. The limits are the design's (4.7). The other rows are printed and not asserted:
    some vary from run to run with the phase of the two clocks."""
    program = probe.rebuilt_program("PROBE5", "build5", tmp_path)
    results_filepath = probe.run_probe("PROBE5", program, "RESULT5", tmp_path, emulated_seconds=1200.0)
    manifest = ("--manifest", BOARD_DIRPATH / "manifest5-0C062F77.json")
    report = probe.probe_tool("report", results_filepath, *manifest)
    print(report)
    board = _slowest_safe_paces(probe.probe_tool("report", BOARD_DIRPATH / "RESULT5", *manifest))
    ours = _slowest_safe_paces(report)
    edges = {heading: (board[heading], ours[heading]) for heading in board if heading.startswith("Pandora's type ")}
    print("edges, board and ours:", edges)
    assert len(edges) == 6
    for heading, (board_us, our_us) in edges.items():
        kind = int(heading.removeprefix("Pandora's type ")[0])
        if kind == 7:  # the board kept up at the fastest pace there is, so its edge is not known
            assert our_us <= 9.0, heading
        else:
            assert abs(our_us - board_us) <= (1.0 if kind == 6 else 2.5), heading


@pytest.mark.slow
def test_probe6_gives_the_boards_results(tmp_path):
    """PROBE6, build 8DF2FA55: 377 tests of undocumented behaviour. Every record is the board's, byte
    for byte, but for those of PROBE6_NOT_COMPARED. The program finishes in one start; on the board two
    of those tests crashed it."""
    board_dirpath = probe.RESULTS_DIRPATH / "2026-12-17-cruxinc"
    program = probe.program_from_zip("PROBE6", board_dirpath / "program6-8DF2FA55.zip")
    results_filepath = probe.run_probe("PROBE6", program, "RESULT6", tmp_path,
                                       emulated_seconds=3000.0)
    print(probe.probe_tool("compare", board_dirpath / "RESULT6", results_filepath,
                           "--manifest", board_dirpath / "manifest6-8DF2FA55.json"))
    board, ours = (board_dirpath / "RESULT6").read_bytes(), results_filepath.read_bytes()
    assert len(ours) == len(board) == HEADER_BYTES + 377 * RECORD_BYTES
    differ = [index for index, at in enumerate(range(HEADER_BYTES, len(board), RECORD_BYTES))
              if ours[at:at + RECORD_BYTES] != board[at:at + RECORD_BYTES]]
    assert set(differ) <= set(PROBE6_NOT_COMPARED), differ
