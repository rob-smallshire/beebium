# Where the test data came from

| File | Repository and commit | Path there, or the generator |
|---|---|---|
| `timing-oracle.tsv` | ns32k-probe 74683ee | `results/timing-oracle.tsv`, unchanged |
| `timing-steps.txt` | ns32k-probe 74683ee | Written by `tools/generate_timing_steps.py`, from `results/*/programN-HASH.zip` and `kernelsN-HASH.json` |
| `../../ns32k/Timings.hpp` | ns32k-probe, the commit it names | Written by `tools/generate_timings.py` |
| `encodings.tsv` | panasm 0.1.0 | Written by `tools/generate_instructions.py`, as are those below |
| `decoder-vectors.tsv` | ns32k-research b85f1a2; ns32000-guide e91a854 | `docs/spec/test-vectors.tsv`, less its `erratum` rows; `data/examples.json`; and random encodings, all decoded by panasm's table |
| `semantics.tsv` | ns32000-guide e91a854 | `data/semantics.toml` |
| `examples.tsv` | ns32000-guide e91a854 | The examples with `:values:` in `docs/**/*.md`, and `data/examples.json` |

ns32k-probe is copyright 2026 Robert Smallshire and MIT-licensed. Its notice is in `Timings.hpp`.
panasm and the code and data of ns32000-guide are his too, and MIT-licensed.

Run a generator in that project's own environment, from its directory, as its docstring says. panasm
0.1.0 decoded the programs of `timing-steps.txt`.
