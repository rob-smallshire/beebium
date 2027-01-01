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
"""Copy the timing probes' programs, and what is needed to run each loop by itself, to tests/data.

    cd ns32k-probe && uv run python .../tests/tools/copy_timing_programs.py [--ten]

With --ten, PROBEB's and PROBEC's, from the 10 MHz board, with the loops that read the ROM and the
links, to timingB.bin, timingC.bin, timing-programs-10mhz.tsv and timing-rows-10mhz.tsv.

    timing2.bin, timing3.bin ...    the programs that ran on the hardware
    timing-programs.tsv             for each, its origin, its stack, and the addresses of the counter of
                                    passes, of the end of a loop, and of the buffers
    timing-rows.tsv                 every loop in the order they run, since they share two buffers; whether
                                    it uses the FPU; its addresses; the registers and PSR that it starts with; and what
                                    the interpreter has after its four passes: R0 to R7, F0 to F7, SP, and
                                    the FNV-1a hash of the buffers
"""
import argparse
from pathlib import Path

from ns32k_probe.timing.interpreter import Machine
from ns32k_probe.timing.kernels import Kernels, unmodelled
from ns32k_probe.timing.oracle import PROBE_NUMBERS

DATA_DIRPATH = Path(__file__).resolve().parents[1] / "data"


BUFFER_BYTES = 512          # buf1 and buf2


def fnv1a(data: bytes) -> int:
    value = 0x811C9DC5
    for byte in data:
        value = (value ^ byte) * 0x01000193 & 0xFFFFFFFF
    return value


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ten", action="store_true", help="the 10 MHz board's probes")
    ten = parser.parse_args().ten
    results_dirpath, numbers = ((Path("results/2027-01-01-10mhz"), ("B", "C")) if ten
                                else (Path("results"), PROBE_NUMBERS))
    suffix = "-10mhz" if ten else ""
    programs = ["probe\torigin\tstack\tcounter\tend\tbuffers"]
    rows = ["\t".join(("probe", "row", "fpu", "start", "loop", *(f"r{n}" for n in range(7)),
                       *(f"f{n}" for n in range(8)), "psr",
                       *(f"r{n}_after" for n in range(8)), *(f"f{n}_after" for n in range(8)),
                       "sp_after", "buffers_after"))]
    for number in numbers:
        kernels = Kernels.load(results_dirpath, number)
        addresses, cases = kernels.addresses, kernels.manifest["cases"]
        (DATA_DIRPATH / f"timing{number}.bin").write_bytes(kernels.image)
        machine = Machine(kernels.image, addresses["origin"])
        programs.append(f"{number}\t{addresses['origin']:X}\t{machine.stack:X}\t{addresses['cur_l']:X}"
                        f"\t{addresses['kernel_done']:X}\t{addresses['buf1']:X}")
        assert addresses["buf2"] == addresses["buf1"] + BUFFER_BYTES // 2
        for row in kernels.manifest["rows"]:
            if row["kind"] != 0 or unmodelled(row, rom=ten):
                continue
            psr = machine.psr
            kernels._run(machine, row)
            buffers = bytes(machine.memory[addresses["buf1"]:addresses["buf1"] + BUFFER_BYTES])
            after = (*machine.r, *machine.f, machine.procregs["SP"], fnv1a(buffers))
            place = addresses["cases"][row["case"]]
            rows.append("\t".join((
                str(number), str(row["index"]), str(int(bool(cases[row["case"]]["fpu"]))),
                f"{place['start']:X}", f"{place['loop']:X}", *(f"{kernels.register(v):X}" for v in row["registers"]),
                *(f"{v & 0xFFFFFFFF:X}" for v in row["f_words"]), f"{psr:X}",
                *(f"{v & 0xFFFFFFFF:X}" for v in after))))
    (DATA_DIRPATH / f"timing-programs{suffix}.tsv").write_text("\n".join(programs) + "\n")
    (DATA_DIRPATH / f"timing-rows{suffix}.tsv").write_text("\n".join(rows) + "\n")
    print(f"{len(rows) - 1} loops")


if __name__ == "__main__":
    main()
