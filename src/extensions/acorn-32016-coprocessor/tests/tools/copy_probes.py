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
"""Copy the behaviour probes that ran on the hardware, and what they found, to tests/data.

    cd ns32k-probe && uv run python .../tests/tools/copy_probes.py PROBE1_SRC_DIRPATH

PROBE1_SRC_DIRPATH is `src` of ns32k-probe at commit 8ad252a, whose catalogue is the one that ran as
PROBE (git archive 8ad252a src | tar -x). PROBE6's image is kept with its results.

    probe.bin, probe6.bin            the programs, loaded and entered at H'1000
    probe.results, probe6.results    the files that they saved on the real machine
    probes.tsv                       each test's name, whether it needs the FPU, and its instructions
"""
import json
import subprocess
import sys
import zipfile
from pathlib import Path

from panasm.assembler import Assembler

DATA_DIRPATH = Path(__file__).resolve().parents[1] / "data"
GENERATE = """
import json, sys
sys.path.insert(0, sys.argv[1])
from ns32k_probe.generate import generate
from ns32k_probe.suite import GROUPS
made = generate(GROUPS)
print(json.dumps([made.source, made.suite_hash]))
"""


def main() -> None:
    src_dirpath = Path(sys.argv[1])
    source, suite_hash = json.loads(subprocess.check_output(
        [sys.executable, "-c", GENERATE, str(src_dirpath)], text=True))
    assembler = Assembler("32016", include_dirpaths=[src_dirpath / "ns32k_probe/data"])
    image = bytes(assembler.assemble_text(source).image)
    first = Path("results/2026-12-11-cruxinc/RESULTS").read_bytes()
    with zipfile.ZipFile("results/2026-12-17-cruxinc/program6-8DF2FA55.zip") as archive:
        image6 = archive.read("PROBE6")
    sixth = Path("results/2026-12-17-cruxinc/RESULT6").read_bytes()
    rows = ["probe\tindex\tid\tfpu\tcode"]
    for name, program, results, manifest in (("probe", image, first, "manifest-614A46EE.json"),
                                             ("probe6", image6, sixth, "manifest6-8DF2FA55.json")):
        assert program.count(results[4:16]) == 1, f"{name} is not the program that made these results"
        (DATA_DIRPATH / f"{name}.bin").write_bytes(program)
        (DATA_DIRPATH / f"{name}.results").write_bytes(results)
        for test in json.loads(Path("build", manifest).read_text())["tests"]:
            code = "; ".join(line.strip() for line in test["code"].splitlines())
            rows.append(f"{name}\t{test['index']}\t{test['id']}\t{int(test['fpu'])}\t{code}")
    (DATA_DIRPATH / "probes.tsv").write_text("\n".join(rows) + "\n")
    print(f"PROBE {suite_hash:08X}: {len(image)} bytes; PROBE6: {len(image6)} bytes; {len(rows) - 1} tests")


if __name__ == "__main__":
    main()
