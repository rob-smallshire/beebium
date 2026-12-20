# Where the test data came from

| File | Repository and commit | Path there, or the generator |
|---|---|---|
| `timing-oracle.tsv` | ns32k-probe 74683ee, with the bit clocks below | `results/timing-oracle.tsv`, written again by its `timing/oracle.py` |
| `timing-steps.txt` | ns32k-probe 74683ee, with the bit clocks below | Written by `tools/generate_timing_steps.py`, from `results/*/programN-HASH.zip` and `kernelsN-HASH.json` |
| `../../ns32k/Timings.hpp` | ns32k-probe, the commits it names | Written by `tools/generate_timings.py` |
| `timing2.bin`, `timing3.bin`, `timing4.bin`, `timing7.bin` | ns32k-probe 74683ee | The programs of `results/*/programN-HASH.zip` |
| `timing-programs.tsv`, `timing-rows.tsv` | ns32k-probe 74683ee | Written by `tools/copy_timing_programs.py`, from the manifests and `kernelsN-HASH.json` |
| `encodings.tsv` | panasm 0.1.0 | Written by `tools/generate_instructions.py`, as are those below |
| `decoder-vectors.tsv` | ns32k-research b85f1a2; ns32000-guide e91a854 | `docs/spec/test-vectors.tsv`, less its `erratum` rows; `data/examples.json`; and random encodings, all decoded by panasm's table |
| `semantics.tsv` | ns32000-guide e91a854 | `data/semantics.toml` |
| `examples.tsv` | ns32000-guide e91a854 | The examples with `:values:` in `docs/**/*.md`, and `data/examples.json` |
| `cases.tsv` | ours | `cases.txt`, assembled by panasm 0.1.0 with `tools/generate_cases.py` |
| `programs.tsv` | ours | `programs.txt`, as `cases.tsv` is |
| `probe.bin` | ns32k-probe 8ad252a | Built by `tools/copy_probes.py`: the program that ran as PROBE, hash 614A46EE |
| `probe.results` | ns32k-probe 74683ee | `results/2026-12-11-cruxinc/RESULTS`, unchanged |
| `probe6.bin` | ns32k-probe 74683ee | `results/2026-12-17-cruxinc/program6-8DF2FA55.zip` |
| `probe6.results` | ns32k-probe 74683ee | `results/2026-12-17-cruxinc/RESULT6`, unchanged |
| `probes.tsv` | ns32k-probe, the manifests of those two builds | Written by `tools/copy_probes.py` |

The bit clocks are `bit.memory.invert` = 3 and `bit.memory.set` = 0, and the line of `timing/chip.py` that
uses them, from ns32k-probe 030e141. Only the two loops of `IBITi` in memory differ from 74683ee's. The rest
of what 030e141 changed, such as the times of traps and `CHECKi`, is not here.

The probes ran on a real Acorn 32016 Co-Processor. Cruxinc ran them.

ns32k-probe is copyright 2026 Robert Smallshire and MIT-licensed. Its notice is in `Timings.hpp`.
panasm and the code and data of ns32000-guide are by the same author, and MIT-licensed.

Run a generator in that project's own environment, from its directory, as its docstring says. panasm
0.1.0 decoded the programs of `timing-steps.txt`.
