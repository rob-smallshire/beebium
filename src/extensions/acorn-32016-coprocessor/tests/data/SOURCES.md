# Where the test data came from

| File | Repository and commit | Path there, or the generator |
|---|---|---|
| `timing-oracle.tsv` | ns32k-probe 74683ee | `results/timing-oracle.tsv`, unchanged |
| `timing-steps.txt` | ns32k-probe 74683ee | Written by `tools/generate_timing_steps.py`, from `results/*/programN-HASH.zip` and `kernelsN-HASH.json` |
| `../../ns32k/Timings.hpp` | ns32k-probe, the commit it names | Written by `tools/generate_timings.py` |

ns32k-probe is copyright 2026 Robert Smallshire and MIT-licensed. Its notice is in `Timings.hpp`.

Run a generator in that project's own environment, from its directory, as its docstring says. panasm
0.1.0 decoded the programs.
