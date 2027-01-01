# Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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
"""Write tests/data/timing-steps.txt, the events behind each row of timing-oracle.tsv.

    cd ns32k-probe && uv run python .../tests/tools/generate_timing_steps.py [--ten]

Run it in the probe project's environment, from its directory. The probes' own programs are run by
ns32k_probe.timing.interpreter, in order, and one settled pass of each loop is kept. With --ten it
writes timing-steps-10mhz.txt instead, for timing-oracle-10mhz.tsv: PROBEB's and PROBEC's loops on the
10 MHz board, the reads of the ROM and the links among them, timed with the Rev R and Rev E chips.
The file has two kinds of line, of tokens separated by spaces:

    s  one distinct step, numbered from 0: see `describe`
    r  one row: probe, row, then for each of BOARDS the passes timed and the clocks at the start and
       end of them, then the numbers of its steps
"""
import argparse
import struct
from dataclasses import replace
from pathlib import Path

from panasm import isa

from ns32k_probe.timing.bus import ACORN_32016, ACORN_32016_10MHZ, IDEAL_BOARD, Board
from ns32k_probe.timing.chip import Chip
from ns32k_probe.timing.oracle import MINIMUM_CLOCKS, MINIMUM_PASSES, WARM_UP_PASSES, PROBE_NUMBERS, measured_rows
from ns32k_probe.timing.revisions import REV_R

DATA_DIRPATH = Path(__file__).resolve().parents[1] / "data"
# The last is no real board: it checks the length of a bus cycle, which the first two leave alone.
BOARDS = (ACORN_32016, IDEAL_BOARD, Board(refresh_count=64, bus_extra=1))
# The 10 MHz board, then without refresh, as the oracle's columns have it. The last is no real board
# either: it checks that the ROM's wait states scale, which the first two have at one.
BOARDS_10MHZ = (ACORN_32016_10MHZ, replace(ACORN_32016_10MHZ, refresh_count=0), replace(ACORN_32016_10MHZ, rom_wait=2))
TEN_DIRPATH = Path("results/2027-01-01-10mhz")
BOUNDS = {"low": -1, "inside": 0, "high": 1}


def bits(value: float, size: int) -> int:
    return int.from_bytes(struct.pack("<f" if size == 4 else "<d", value), "little")


def facts(step) -> dict[str, int]:
    """Our Facts, from the Python's."""
    f, name, size = step.facts, step.name, step.fsize
    if "trap" in f:
        return {"trap": {"SVC": 5, "DVZ": 6, "FLG": 7, "BPT": 8, "UND": 10}[f["trap"]]}
    if "divisor" in f:
        return {"source": f["divisor"], "dest": f["dividend"]}
    if name == "MOVif":
        return {"source": f["integer"]}
    if name in ("ADDPi", "SUBPi"):
        return {"source_bits": f["addend"], "dest_bits": f["augend"]}
    if size and "source" in f:
        return {"source_bits": bits(f["source"], size)} | ({"dest_bits": bits(f["dest"], size)} if "dest" in f else {})
    if "elements" in f:
        return {"elements": f["elements"], "limit": f["count"], "source_address": f["source"],
                "dest_address": f["dest"], "backward": int(f["backward"]), "match": int(f["match"]),
                "stopped": int(f["stopped"])}
    if "compared" in f:
        return {"elements": f["compared"]}
    if "outcome" in f:
        return {"bound": BOUNDS[f["outcome"]]}
    if "true" in f:
        return {"condition": int(f["true"])}
    if "register" in f:
        return {"processor_register": isa.PROCREGS[f["register"]]}
    if "position" in f:
        return {"start": f["start"], "position": -1 if f["position"] is None else f["position"]}
    if "multiplier" in f:
        return {}                           # no time depends on them
    return {k: v for k, v in f.items() if k != "length"}


def describe(step) -> str:
    """The name; address, basic, size, fsize, taken, next address; then counted lists of operands,
    implied sizes and implied accesses; then name=value facts. Addresses are in hexadecimal."""
    out = [step.name, f"{step.address:x}", step.basic, step.size, step.fsize, int(step.taken), f"{step.next_address:x}",
           len(step.operands)]
    for op in step.operands:
        out += [op.mode, op.access, op.size, f"{op.address:x}", op.scale, len(op.displacements), *op.displacements,
                len(op.pointers), *(f"{p:x}" for p in op.pointers)]
    out += [len(step.implied), *step.implied, len(step.accesses)]
    for is_write, address, size in step.accesses:
        out += [int(is_write), f"{address:x}", size]
    out += [f"{key}={value}" for key, value in facts(step).items()]
    return " ".join(map(str, out))


def time_passes(steps, board, timings) -> tuple[int, int, int]:
    """What oracle.pass_clocks does, but whole: passes, and the clocks at their start and end."""
    chip = Chip(board, timings, steps[0].address)
    for _ in range(WARM_UP_PASSES):
        chip.run_all(steps)
    start, passes = chip.time, 0
    while passes < MINIMUM_PASSES or chip.time - start < MINIMUM_CLOCKS:
        chip.run_all(steps)
        passes += 1
    return passes, start, chip.time


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ten", action="store_true", help="the 10 MHz board's oracle")
    ten = parser.parse_args().ten
    if ten:
        measured = measured_rows(TEN_DIRPATH, ("B", "C"), ACORN_32016_10MHZ.clock_hz, rom=True)
        boards, timings, filename = BOARDS_10MHZ, REV_R.timings(), "timing-steps-10mhz.txt"
    else:
        measured = measured_rows(Path("results"), PROBE_NUMBERS)
        boards, timings, filename = BOARDS, None, "timing-steps.txt"
    numbers, rows = {}, []
    for probe, _, row, steps, _ in measured:
        indices = [numbers.setdefault(describe(step), len(numbers)) for step in steps]
        times = [value for board in boards for value in time_passes(steps, board, timings)]
        rows.append(" ".join(map(str, ("r", probe, row["index"], *times, *indices))))
    text = "\n".join([*(f"s {step}" for step in numbers), *rows]) + "\n"
    (DATA_DIRPATH / filename).write_text(text)


if __name__ == "__main__":
    main()
