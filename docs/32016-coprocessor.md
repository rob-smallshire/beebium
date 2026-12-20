# The Acorn 32016 Co-Processor

The Acorn 32016 Second Processor (sold first as the 16032 Second Processor,
and the board inside the Acorn Cambridge Co-Processor and the Cambridge
Workstation) as built in Beebium: a National Semiconductor NS32016 at 6 MHz
with an NS32081 floating-point unit, up to 1 MB of dynamic RAM, and the
Pandora ROM, connected to a BBC Micro through the Tube. This document is the
user's and maintainer's view of what was built. The design, with the evidence
behind every decision, is `discussion/ns32016-coprocessor-design.md`; the
Tube itself, the coprocessor contract and the debugger are
`tube-subsystem.md`; the first steps at the keyboard are in
`coprocessors-getting-started.md`.

## What it is

| | |
|---|---|
| Plugin | `acorn-32016-coprocessor`, in `src/extensions/acorn-32016-coprocessor/` |
| Command-line flag | `--tube-32016` on any model with a Tube (Model B, B+, Master 128) |
| Preset | `model-b-plus-32016-copro`: "Model B+, 32016 Copro (6 MHz)", a Model B+ 64K with ADFS 1.40 in slot 11 above its 1770 DFS 2.26 in slot 9 (so the hard disc is current after any Break), 1 MB and Pandora V2.00, and a 30 MB hard disc with Panos 1.40 installed |
| Processor | NS32016 at 6 MHz (the board's 12 MHz crystal halved), no memory management unit |
| Floating point | NS32081, on the coprocessor bus, with the Rev. D faults the real chip has |
| Memory | 128 KB, 256 KB, 512 KB or 1 MB (`ram`), 1 MB by default |
| Firmware | Pandora V2.00 by default; V1.00 and V0.61 also ship (`rom`) |
| Debugger name | `32016`, through `CoprocessorDebuggerControl` and the Python client's `connect_coprocessor()` |

Pandora is the ROM-based kernel. It owns the Tube protocol, loads and runs
programs the host sends, and gives the `*` prompt; it is what the board does
before Panos, the disc-based operating system, is loaded. Panos 1.40 and
the languages Acorn supplied with it (BASIC 32, C, Pascal, FORTRAN 77, Lisp)
are installed on the preset's hard disc, and their seven floppies are in the
disc library; `coprocessors-getting-started.md` shows how to start Panos.

## Fidelity

The core was built from measurements of a real board, not from another
emulator. The research project behind it timed about 2,800 instruction forms
on a working Acorn 32016 Second Processor, and the emulated core reproduces
those timings exactly in replay and to the same mean error as the research
model (0.55 % mean, 0.16 % median) when run freely. Every record of the
research's PROBE and PROBE6 test programs, floating point included, matches
the hardware byte for byte; the two tests that hang the real machine are the
only ones skipped.

What is modelled:

- **The bus and prefetch queue.** Every bus cycle takes its four clocks plus
  any wait the board adds; the 8-byte instruction queue is filled and
  flushed as the chip does it, so a branch costs what it costs.
- **Dynamic RAM refresh.** The board's refresh counter takes the bus for
  3 clocks in every 71 busy clocks, as the circuit does; that is the
  largest single difference between a datasheet model and the real board,
  and it is why plain loops run a few per cent slower than the datasheet
  says.
- **The address decoding.** Only A23, A19 and A18 are decoded, as on the
  board, so RAM, ROM, the configuration links and the Tube registers repeat
  through the 16 MB map exactly as they do in hardware, and the boot latch
  (ROM at address 0 until the first write) behaves as Pandora expects.
- **Interrupts.** The Tube's PIRQ is the chip's INT in non-vectored mode and
  PNMI is its NMI, sampled a clock late as the chip samples them; the
  interrupt-acknowledge read goes to the address the chip uses, not to the
  Tube.
- **The NS32081.** All instructions, both precisions, IEEE rounding modes
  and traps, on Berkeley SoftFloat; the Rev. D faults are on by default
  because the real chip has them: `MOVLF` checks only the exponent, so a
  NaN or infinity traps as overflow and a denormal or -0 gives a signed
  zero with underflow flagged (#358); some exact conversions report
  inexact; and a negative value ending in exactly .75 with an even result
  is not reported inexact, by an inferred rule (#359).
- **The Tube.** The same `TubeUla` as every other coprocessor, with the
  measured penalty of a Tube read over a RAM read.

What is known not to be measured and is modelled from the datasheet with a
stated fallback is listed by the core itself (`Cpu::all_unmeasured_paths()`,
twenty paths), and the in-process machine test reports which of them a
Pandora boot touches (SETCFG and the INT entry). The design document's
section 4.3 gives each fallback and its reasoning.

### Deviations, deliberate

- **Self-modifying code within the prefetch queue** is executed as the
  emulated queue holds it, which for the Tube-ordering rule can differ from
  the chip by a byte or two of queue state; no Acorn software does this.
- **The clock pause** when host and coprocessor select the Tube together is
  not yet built (the board's LK13 turns it off); the research found no
  software that depends on it.
- **NMI nesting** follows the datasheet (an NMI arriving during a handler is
  taken at once), and the board agrees: three NMIs 40 us apart nested three
  deep there as here (PROBEA, 2026-12-20), with entry clocks within 3 of
  ours (NMI with RETT 189.9 against 187.3; INT 194.0 against 194.1).
- **Measured departures from the manual** are followed where the board
  decides them: `CHECKB`/`CHECKW` keep ones in the upper bits of the
  destination when the lower bound is negative, in or out of bounds, 57
  cases measured (#356); `MOVSUB` and `MOVUSB` run in user mode without an
  MMU while the word and double forms trap ILL (#357); and `LMR`, `SMR`,
  `RDVAL` and `WRVAL` in user mode without an MMU trap UND, not the ILL the
  manual's note suggests (#362); and the bit instructions in memory take
  the board's clocks (IBIT three more, TBIT two fewer; #360), a constant bit
  number staying 1 to 2.4 clocks slow as a known limit.
- **A write to a constant destination** (`MOVD R0, 5`) is undefined, not
  pursued (the design discussion, 4.2a): National does not define it, no
  assembler produces it, and on the board it can stop the machine. Beebium
  does not trap, discards the result, leaves the constant unchanged and
  continues.
- **ADFS 1.30 corrupts hard-disc transfers**, as the research predicted from
  its loop speeds against the board's limits, and under Beebium it does too:
  short loads come back with bytes wrong and saves hang. ADFS 1.40 is the
  cure, verified here with no byte wrong; there is no forgiving-Tube option
  to hide the fault.

## Using it

```
beebium-model-b-plus start --preset model-b-plus-32016-copro
beebium-model-b start --tube-32016 --fdc acorn-1770 ...
beebium-master-128 start --tube-32016
```

The coprocessor boots with the host and prints its banner above the host's
filing system line, then Pandora's `*` prompt. The banner names the firmware
and the memory fitted:

```
Pandora 32000 V2.00     1024 KB
```

At the `*` prompt, star commands go to the host, and a bare name is a file
on the current disc to load and run in the 32016 (`*RUN NAME` and `NAME`
do the same). A raw program is loaded at the address in its catalogue entry
and entered there in user mode, with the stacks Pandora sets; a program with
a 32016 language header becomes the current language. Break resets both
processors and Pandora returns to its banner and prompt.

Programs for Pandora are written with the panasm assembler
(`uv tool install panasm`; `panasm asm hello.s --disc hello.ssd --boot`
writes a DFS disc whose `!BOOT` runs the program on Shift-Break; the 0.1.0
release writes ADFS images only, so `.ssd` needs a newer panasm). Pandora's
system calls are `SVC` with a call number, listed in panasm's
`pandora.inc`; `OS_EXIT` returns to the prompt.

### Settings

| Key | Values | Default | Meaning |
|---|---|---|---|
| `rom` | a path, or a shipped ROM's filename | `acorn-pandora_2_00.rom` | The Pandora image, 32 KB (two 27128 EPROMs). V1.00 and V0.61 are `acorn-pandora_1_00.rom` and `acorn-pandora_0_61.rom` |
| `ram` | `128`, `256`, `512`, `1024` | `1024` | Kilobytes of dynamic RAM, as the board's link and bank count allow |

On the command line: `--tube-32016 ram=512`, `--tube-32016 rom=/path/to/pandora.rom`.
In the macOS and Linux apps the same two settings are in New Machine's Tube step.

#### Why four memory sizes

Acorn sold the external co-processor with 1 MB, and before that with 512 KB
and a sixteen-chip upgrade (the 32016 service manual, page 24). The four
values of `ram` are nevertheless the board's, not a product list: its RAM is
two banks of sixteen dynamic RAM chips, and link LK1 selects the address line
that chooses between the banks, which fixes the chip type as well.

| LK1 | Chips | Bank chosen by | One bank fitted | Two banks fitted |
|---|---|---|---|---|
| 64K, as the circuit diagram is drawn | 4164 | A17 | 128 KB | 256 KB |
| 256K, as Acorn's boards were sold | 41256 | A19 | 512 KB | 1 MB |

Pandora sizes memory at reset by writing patterns in 128 KB steps from
address 20000 upwards until a step reads back wrong, and the decoding (RAM
repeats through the bottom 8 MB) must make that probe stop at the right place
for every configuration the link allows; `tests/board/` checks each of the
four. Whether a 128 KB or 256 KB board was ever sold is not established: the
circuit diagram is drawn with 4164s, and a photograph of a quarter-megabyte
board is known of, nothing more. The Cambridge Workstation's 4 MB board decodes
A20 to A22 and is a different board, outside this setting (see the design
discussion, section 4.8).

The remaining switches (NMI nesting, the Tube read penalty, the undriven
byte, the clock pause, the forgiving Tube, the three Rev. D faults) are
compile-time defaults in the plugin's `Options.hpp`, each with its evidence
label, and are changed by editing and rebuilding.

## Debugging

The family-agnostic coprocessor debugger sees the 32016 by its own names:
`R0`-`R7`, `PC`, `SP` (the stack the PSR selects), `SP0`, `SP1`, `FP`, `SB`,
`MOD`, `INTBASE`, `PSR`, `CFG`, and the FPU's `FSR` and `F0`-`F7`. The
Python client's `connect_coprocessor()` stops, steps, reads and writes it,
sets execution breakpoints and data watchpoints, and
`disassembler_for("ns32016")` shows its code in National's syntax, which
panasm reassembles to the same bytes (`python-debugger-repl.md` has a
session at Pandora's prompt loop). A single step is one instruction; a step
across a string instruction is the whole string. Memory is read and written
through the board, so the debugger sees RAM, ROM, the links and the Tube
registers exactly as the chip does, with the boot latch honoured.

## Firmware

Three Pandora images ship with the plugin, in its `roms/` directory, declared
in `manifest.json` with their sizes and SHA-256 digests:

| Image | Notes |
|---|---|
| V2.00 | The ROM of the measured board; 4 KB of code in a 32 KB image. Byte-identical to the pair of EPROMs (0201-763-02 and 0201-764-02) in the [Panos 1.4 Upgrade Kit](https://archive.org/details/panos-14-upgrade-kit), interleaved. The default |
| V1.00 | Two copies of similar code; starts with a jump. Not analysed |
| V0.61 | Nearly full, with Panos-like names; starts with a jump. Not analysed |

The host needs no special ROM: the Tube host code in the DFS (or the Master's
MOS) drives the board as it drives any coprocessor.

## Tests

| Where | What |
|---|---|
| `src/extensions/acorn-32016-coprocessor/tests/` (`test_ns32016_core`) | The core alone: decoding and every instruction family's results, the clocks table against the research's fitted model, the 2,837-loop timing oracle in replay and run freely with the registers checked against the research's own interpreter, interrupts, cycle-level deferral at the Tube, the NS32081 against the hardware's PROBE records |
| `tests/board/` (`test_ns32016_board`) | The board: decoding, the boot latch, the links, RAM sizes and Pandora's size probe, the Tube window |
| `tests/machine/` (`ns32016_machine`) | An in-process Model B+ with the plugin: Pandora boots to its banner, the unmeasured paths a boot touches, the debugger's sequence contract |
| `clients/beebium-python-client/tests/ns32016/` | Through a real server: the plugin loads, Pandora boots on all three hosts, the Tube status row, the clock ratio, the entry stack pointer by both launch paths (slow, needs panasm and oaknut), the debugger and the disassembler |

The PROBE, PROBE6 and PROBE5 comparisons against the hardware's result files
are slow Python tests, skipped in CI lanes and when the research checkout is
absent.

## References

- `discussion/ns32016-coprocessor-design.md`: the design and the research
  peer's answers.
- The NS32000 Guide (https://rob-smallshire.github.io/ns32000-guide/) for the
  processors; panasm (https://rob-smallshire.github.io/panasm/) for the
  assembler and running programs under Pandora.
- ns32k-probe (https://github.com/rob-smallshire/ns32k-probe): the
  measurement programs and the hardware results the core is held to.
