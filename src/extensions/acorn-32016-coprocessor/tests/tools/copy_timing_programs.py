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
"""Copy the timing probes' programs, and what is needed to run each loop by itself, to tests/data.

    cd ns32k-probe && uv run python .../tests/tools/copy_timing_programs.py

    timing2.bin, timing3.bin ...    the programs that ran on the hardware
    timing-programs.tsv             for each, its origin, its stack, and the addresses of the counter of
                                    passes and of the end of a loop
    timing-rows.tsv                 every loop in the order they run, since they share two buffers; whether
                                    it uses the FPU; its addresses; and the registers that it starts with
"""
from pathlib import Path

from ns32k_probe.timing.interpreter import Machine
from ns32k_probe.timing.kernels import Kernels
from ns32k_probe.timing.oracle import PROBE_NUMBERS

DATA_DIRPATH = Path(__file__).resolve().parents[1] / "data"


def main() -> None:
    programs = ["probe\torigin\tstack\tcounter\tend"]
    rows = ["\t".join(("probe", "row", "fpu", "start", "loop", *(f"r{n}" for n in range(7)),
                       *(f"f{n}" for n in range(8))))]
    for number in PROBE_NUMBERS:
        kernels = Kernels.load(Path("results"), number)
        addresses, cases = kernels.addresses, kernels.manifest["cases"]
        (DATA_DIRPATH / f"timing{number}.bin").write_bytes(kernels.image)
        stack = Machine(kernels.image, addresses["origin"]).stack
        programs.append(f"{number}\t{addresses['origin']:X}\t{stack:X}\t{addresses['cur_l']:X}"
                        f"\t{addresses['kernel_done']:X}")
        for row in kernels.manifest["rows"]:
            if row["kind"] != 0:
                continue
            place = addresses["cases"][row["case"]]
            rows.append("\t".join((
                str(number), str(row["index"]), str(int(bool(cases[row["case"]]["fpu"]))),
                f"{place['start']:X}", f"{place['loop']:X}", *(f"{kernels.register(v):X}" for v in row["registers"]),
                *(f"{v & 0xFFFFFFFF:X}" for v in row["f_words"]))))
    (DATA_DIRPATH / "timing-programs.tsv").write_text("\n".join(programs) + "\n")
    (DATA_DIRPATH / "timing-rows.tsv").write_text("\n".join(rows) + "\n")
    print(f"{len(rows) - 1} loops")


if __name__ == "__main__":
    main()
