# Where the test data came from

| File | Repository and commit | Path there, or the generator |
|---|---|---|
| `timing-oracle.tsv` | ns32k-probe 030e141 | `results/timing-oracle.tsv`, unchanged |
| `timing-steps.txt` | ns32k-probe 030e141 | Written by `tools/generate_timing_steps.py`, from `results/*/programN-HASH.zip` and `kernelsN-HASH.json` |
| `../../ns32k/Timings.hpp` | ns32k-probe be34654 | Written by `tools/generate_timings.py`: a table for each pair of chip revisions |
| `timing2.bin`, `timing3.bin`, `timing4.bin`, `timing7.bin`, `timing9.bin` | ns32k-probe 030e141 | The programs of `results/*/programN-HASH.zip` |
| `timing-programs.tsv`, `timing-rows.tsv` | ns32k-probe 030e141 | Written by `tools/copy_timing_programs.py`, from the manifests and `kernelsN-HASH.json` |
| `timing-oracle-10mhz.tsv` | ns32k-probe be34654 | `results/timing-oracle-10mhz.tsv`, unchanged |
| `timing-steps-10mhz.txt` | ns32k-probe be34654 | Written by `tools/generate_timing_steps.py --ten`, from `results/2027-01-01-10mhz/` |
| `timingB.bin`, `timingC.bin` | ns32k-probe be34654 | The programs of `results/2027-01-01-10mhz/programN-HASH.zip` |
| `timing-programs-10mhz.tsv`, `timing-rows-10mhz.tsv` | ns32k-probe be34654 | Written by `tools/copy_timing_programs.py --ten` |
| `encodings.tsv` | panasm 0.1.0 | Written by `tools/generate_instructions.py`, as are those below |
| `decoder-vectors.tsv` | the timing research's test vectors, revision b85f1a2; ns32000-guide e91a854 | The test-vector file, less its `erratum` rows; `data/examples.json`; and random encodings, all decoded by panasm's table |
| `semantics.tsv` | ns32000-guide e91a854 | `data/semantics.toml` |
| `examples.tsv` | ns32000-guide e91a854 | The examples with `:values:` in `docs/**/*.md`, and `data/examples.json` |
| `cases.tsv` | ours | `cases.txt`, assembled by panasm 0.1.0 with `tools/generate_cases.py` |
| `programs.tsv` | ours | `programs.txt`, as `cases.tsv` is |
| `probe.bin` | ns32k-probe 8ad252a | Built by `tools/copy_probes.py`: the program that ran as PROBE, hash 614A46EE |
| `probe.results` | ns32k-probe 74683ee | `results/2026-12-11-cruxinc/RESULTS`, unchanged |
| `probe6.bin` | ns32k-probe 74683ee | `results/2026-12-17-cruxinc/program6-8DF2FA55.zip` |
| `probe6.results` | ns32k-probe 74683ee | `results/2026-12-17-cruxinc/RESULT6`, unchanged |
| `probes.tsv` | ns32k-probe, the manifests of those two builds | Written by `tools/copy_probes.py` |

The oracle has the loops of PROBES 2, 3, 4, 7 and 9, but for the few that ns32k-probe's interpreter cannot
run (`unmodelled` in its `timing/kernels.py`). The 10 MHz oracle has PROBEB's and PROBEC's, with their reads
of the ROM and the links (`unmodelled` with `rom=True`). At be34654 the generators write the 6 MHz files
above byte for byte as they are.

The probes ran on real Acorn 32016 Co-Processors: PROBES 2 to 9 on a 6 MHz board, which Cruxinc ran, and
PROBEB and PROBEC on a 10 MHz board with an NS32016 Rev R, an NS32081 Rev E and LK3 at PW1.

ns32k-probe is copyright 2026 Robert Smallshire and MIT-licensed. Its notice is in `Timings.hpp`.
panasm and the code and data of ns32000-guide are by the same author, and MIT-licensed.

Run a generator in that project's own environment, from its directory, as its docstring says. panasm
0.1.0 decoded the programs of `timing-steps.txt`.
