# The Acorn 32016 Co-Processor

The Acorn 32016 Second Processor (sold first as the 16032 Second Processor,
and the board inside the Acorn Cambridge Co-Processor; the Cambridge
Workstation's 4 MB board is a different one, see below) as built in Beebium:
a National Semiconductor NS32016 at 6 MHz as sold, or at 8 or 10 MHz as some
boards were built or later upgraded (`clock`), with an NS32081 floating-point
unit, up to 1 MB of dynamic RAM, and the Pandora ROM, connected to a BBC Micro
through the Tube. This document is the
user's and maintainer's view of what was built and how it is held to the
real board. It does not describe the processors or the board where the
[NS32000 Guide](https://rob-smallshire.github.io/ns32000-guide/) does; it
links there instead. The design, with the evidence behind every decision,
is `discussion/ns32016-coprocessor-design.md`; the Tube itself, the
coprocessor contract and the debugger are `tube-subsystem.md`; the first
steps at the keyboard are in `coprocessors-getting-started.md`.

## What it is

| | |
|---|---|
| Plugin | `acorn-32016-coprocessor`, in `src/extensions/acorn-32016-coprocessor/` |
| Command-line flag | `--tube-32016` on any model with a Tube (Model B, B+, Master 128) |
| Preset | `model-b-plus-32016-copro`: "Model B+, 32016 Copro (6 MHz)", a Model B+ 64K with ADFS 1.40 in slot 11 above its 1770 DFS 2.26 in slot 9 (so the hard disc is current after any Break), 1 MB and Pandora V2.00, and a 30 MB hard disc with Panos 1.40 installed |
| Processor | NS32016 Rev. K at 6 MHz (the board's 12 MHz crystal halved) by default, or 8 or 10 MHz (`clock`, a 16 or 20 MHz crystal), or with a Rev. R's timing (`chip_revision`), no memory management unit |
| Floating point | NS32081 Rev. D on the coprocessor bus, with the faults that revision has, or with a Rev. E's timing (`chip_revision`) |
| Memory | 128 KB, 256 KB, 512 KB or 1 MB (`ram`), 1 MB by default; no wait state on the ROM by default, or one or two (`rom_wait`) |
| Firmware | Pandora V2.00 by default; V1.00 and V0.61 also ship (`rom`) |
| Debugger name | `32016`, through `CoprocessorDebuggerControl` and the Python client's `connect_coprocessor()` |

Pandora is the ROM-based kernel: it owns the Tube protocol, loads and runs
programs the host sends, and gives the `*` prompt; the guide describes it and
its system calls under
[Pandora](https://rob-smallshire.github.io/ns32000-guide/systems/pandora/).
Panos 1.40, the disc operating system, and the languages Acorn supplied with
it (BASIC 32, C, Pascal, FORTRAN 77, Lisp) are installed on the preset's hard
disc, and their seven floppies are in the disc library;
`coprocessors-getting-started.md` shows how to start Panos.

## Where the knowledge lives

Three public projects stand behind the plugin, and this document leans on
them rather than repeating them:

- **The NS32000 Guide** (https://rob-smallshire.github.io/ns32000-guide/):
  the processors, the board, the Tube, the timing model and the open
  behaviour. Page paths are stable; heading anchors may move.
- **ns32k-probe** (https://github.com/rob-smallshire/ns32k-probe): the
  measurement programs run on a real board, their results by date under
  `results/`, the fitted timing model (`src/ns32k_probe/timing/`), the
  3,067-loop timing oracle (`results/timing-oracle.tsv`) and the 10 MHz
  board's 3,681-loop one (`results/timing-oracle-10mhz.tsv`), CONFORM
  (`docs/conform.md`) and `QUESTIONS.md`, which records every question
  asked of the hardware and where the line was drawn.
- **panasm** (https://rob-smallshire.github.io/panasm/): the assembler, and
  how to run a program under Pandora.

What the guide does not cover, this document keeps: the board's full
decoding, the interrupt wiring, the undriven data lines, and the Pandora
ROM versions.

## Architecture

The plugin is three layers. The chips know nothing of the board, the board
knows nothing of Beebium, and the Beebium side is small.

```
beebium/Extension      the plugin as Beebium sees it: settings and lifetime
beebium/Tube32016      the beebium::Coprocessor: host time to CPU clocks, interrupts, PRST
beebium/Debug32016     the debugger: registers, memory, steps, breakpoints, watchpoints
Board, Options         the board: decoding, boot latch, RAM, ROM, links, the Tube window
ns32k/Cpu              the interpreter: registers, instructions, traps, interrupts, deferral
ns32k/Decoder          bytes to an Instruction, before any register is read
ns32k/Step             the operation names and the record of one executed instruction
ns32k/Fpu              what the NS32081 computes, its FSR and the Rev. D faults; no time
ns32k/Bus              time only: the execution unit's clock, the prefetch queue, cycles, refresh
ns32k/Timing           the rules for internal clocks; the names of the unmeasured paths
ns32k/Timings.hpp      the generated constants (never edited by hand)
```

`ns32k/` is a port of ns32k-probe's Python timing model (`bus.py`,
`chip.py`, `events.py`) into a cycle-level core: `Bus` is `bus.py`, `Timing`
is `chip.py`'s rules, `Timings.hpp` is `timings.py`'s constants, and `Step`
records an instruction as `events.py` does, so the two can be compared
instruction by instruction. The guide describes the model under
[the full model](https://rob-smallshire.github.io/ns32000-guide/timing/full-model/)
and what an emulator needs of it under
[emulation](https://rob-smallshire.github.io/ns32000-guide/emulation/timing/).

### The board

`Board` implements the core's `Memory` interface: for every bus cycle it
decides what the address selects, what is read or written, how many extra
clocks the cycle costs, and whether the cycle is time-ordered (only the
Tube's are). The guide gives the
[memory map](https://rob-smallshire.github.io/ns32000-guide/systems/acorn-32016/#memory-map)
and the [links](https://rob-smallshire.github.io/ns32000-guide/systems/acorn-32016/#configuration);
the details it leaves out are these:

- **Decoding.** Only A23, A19 and A18 are decoded, so RAM repeats through
  the bottom 8 MB, and ROM, the configuration links and the Tube registers
  repeat through the top 8 MB exactly as on the board. The **boot latch**
  puts the ROM at address 0 from reset until the first write, as Pandora
  expects.
- **The Tube window.** The Tube chip drives AD0 to AD7 only, at even
  addresses; a word read gives the register in the low byte and an undriven
  high byte. The Tube's select ignores A0 and the high-byte enable, so an
  odd access strobes the register at the even address. An instruction fetch
  from the window reads undriven bytes and strobes nothing.
- **Undriven lines.** Whatever no device drives reads as `0xFF`: the
  links' spare bits, the Tube's high byte, and the byte the chip reads in
  its interrupt-acknowledge and end-of-interrupt cycles. The real value has
  never been measured (a guess, `undriven_byte` in `Options.hpp`); the
  multiplexed bus could leave old address bits there.
- **Interrupts.** The Tube's PIRQ is a level on the chip's INT in
  non-vectored mode and PNMI's asserting edge is its NMI. Both are sampled
  at the start of a batch, before each instruction and on each coprocessor
  Tube access, and taken at instruction boundaries and between string
  elements. The acknowledge and end-of-interrupt cycles have ST3 low, so
  they do not select the Tube though their addresses fall in its window.
- **Refresh.** The board's refresh counter asks for the bus after 64 busy
  clocks and holds it for 4, restarting after 8 idle clocks or at T2 of
  the held cycle; it is counted in `ns32k/Bus`, not on the board. The guide
  explains why this matters under
  [refresh](https://rob-smallshire.github.io/ns32000-guide/systems/acorn-32016/#refresh).
- **The FPU and MMU links** are constants in `Board.hpp` (FPU fitted, MMU
  not); Pandora V2.00 never reads them.

### Running in step with the BBC

`Tube32016` converts the host's time to CPU clocks through
`CoprocessorClock`: six ticks of the 12 MHz crystal per 2 MHz host cycle,
two ticks per CPU clock, so exactly three CPU clocks a host cycle with
nothing to carry (at the `clock` setting's 8 and 10 MHz, eight and ten
ticks of a 16 or 20 MHz crystal, so four and five clocks). Each batch runs the core until an absolute deadline in
clocks. The only state carried across batches is overshoot: an instruction
with no Tube cycle may finish past the deadline, the core's clock is never
wound back, and the next batch is shorter by that much.

The Tube-ordering rule of the coprocessor contract is kept at bus-cycle
granularity. A Tube cycle's time is the end of its strobe, the start of T4.
If that falls past the deadline the whole unit (an instruction, a string
element or an interrupt entry) is undone, registers and bus back to its
start, and the next batch runs it again; cycles already performed are
answered from a log, so no device sees one twice and the clocks come out
as if nothing had been interrupted. A batch therefore ends at the deadline,
on such a deferral, on a `WAIT` that reaches the deadline, or when a
breakpoint or watchpoint pauses the core. While PRST is active nothing
steps; on release the core and board restart, and time due while held or
paused is dropped, not owed.

### The debugger

`Debug32016` implements Beebium's `CpuDebugTarget` over the board and core:
the registers and signals, memory through the board (so the debugger sees
RAM, ROM, the links and the Tube registers exactly as the chip does, boot
latch included), steps, reset, breakpoints and data watchpoints. A step is
one instruction or one string element; a cycle step is an instruction step.
A watchpoint is matched against bus cycles at the addresses the chip drives
but reported when the instruction has finished, with PC at the next one,
since the core cannot stop between an instruction's cycles. The debugger's
names are `R0`-`R7`, `PC`, `SP` (the stack the PSR selects), `SP0`, `SP1`,
`FP`, `SB`, `MOD`, `INTBASE`, `PSR`, `CFG`, and the FPU's `FSR` and
`F0`-`F7`. The Python client's `connect_coprocessor()` drives it, and
`disassembler_for("ns32016")` shows code in National's syntax, which
panasm reassembles to the same bytes; `python-debugger-repl.md` has a
session at Pandora's prompt loop.

## Fidelity

The core was built from measurements of a real board, not from another
emulator, and it is held to three kinds of evidence.

**The timing oracle.** ns32k-probe timed 3,067 instruction loops on the
board and fitted its model to them; the model's error against the board is
0.58 % mean and 0.16 % median, with 2,581 loops within 1 % and 3,021 within
5 % (a goodness of fit, since the constants were fitted to these loops).
Beebium's core is required to equal that model exactly: the oracle test
replays the model's recorded steps through our bus and timing with the
start and end clock of every loop exact, and then runs the probes' programs
through the core itself and requires the same clock after every
instruction and the same steps and results as the model's interpreter. So
the model's figures are ours. A second oracle, 3,681 loops timed on a
10 MHz board with an NS32016 Rev. R, an NS32081 Rev. E and one wait state on
the ROM, reads of the ROM and the links among them, is held the same way:
with `chip_revision=R/E` and `rom_wait=1` the core equals the model, whose
error against that board is 0.72 % mean. The guide describes the oracle under
[testing times](https://rob-smallshire.github.io/ns32000-guide/emulation/test-data/#testing-times)
and what the model does not explain under
[its limits](https://rob-smallshire.github.io/ns32000-guide/timing/full-model/#what-it-doesn-t-explain).

**The probe records.** Every record of the research's PROBE, PROBE4 and
PROBE6 programs, floating point included, matches the hardware byte for
byte, except three PROBE6 records excluded by decision (two crashed the
real machine; one ran on a stack pointer a crash had spoiled).

**CONFORM.** ns32k-probe's conformance programs, CONF1 to CONF5, whose
expectations come from the board's own runs, are the definition of done:
an emulator that passes them is good enough. On 20 December 2026 the real
board passed all 1,168 tests of the revised CONFORM, and the same five
programs run on Beebium (183, 183, 239, 159 and 404 tests) produced logs
byte-identical to the board's, so the emulator met that definition. A
timing test logs only pass or fail, within CONFORM's tolerance of 3 % or
two hundredths of a second, so identical logs show agreement within that
tolerance, not equal times. CONFORM tests the processor and FPU, not
interrupts or the Tube; those rest on the probe records and Beebium's own
tests. CONFORM is run by hand against a built server, not in the test
suite, because it is still being revised with the research side.
[`docs/conform.md`](https://github.com/rob-smallshire/ns32k-probe/blob/master/docs/conform.md)
in ns32k-probe says what it tests and where its evidence comes from, and
[`results/2026-12-20-cruxinc/conform/`](https://github.com/rob-smallshire/ns32k-probe/tree/master/results/2026-12-20-cruxinc/conform)
holds the board's run: the README with the builds, counts and SHA-256s,
the reference logs LOG1 to LOG5, the programs that ran, and a catalogue of
what each test does and expects.

### Where fidelity stops

A question about the chips' behaviour is pursued only if a manual defines
the behaviour and the chip might differ, or working software could
plausibly depend on it, or it could hang or corrupt an emulated machine
that the real one survives. Everything else is recorded as undefined, not
pursued; nothing that can hang the real board is tested on it again. The
timing model counts as finished at an average error below 1 % with
ordinary instructions within 3 %, and the 126 loops more than 3 % out are
published as known limits, reopened only if real software shows a problem.
All of this is a 6 MHz fact: the oracle and CONFORM ran on a 6 MHz board.
At the `clock` setting's 8 and 10 MHz the instruction timings, which are in
CPU clocks, still hold, but the board's figures are inferred, not measured:
the refresh counter stays 64 CPU clocks because it runs on the board's
clock (so a refresh comes every 8 or 6.4 us instead of 10.7), the Tube
access penalty is taken as the measured 150 ns rounded up to whole clocks
(two at 8 and 10 MHz, one at 6), and no wait state is added to RAM, nor to
the ROM unless `rom_wait` asks for it.

A second board has since been timed, at 10 MHz with an NS32016 Rev. R and
an NS32081 Rev. E: its RAM has no wait state and its refresh comes every 64
clocks, as modelled, and its ROM has one wait state, from link LK3 at PW1.
`rom_wait=1` adds it to every bus cycle, fetch or data, that the board
decodes to the ROM, including the low addresses where the ROM answers while
the board boots, until the first write; with it the model meets that board's
reads of the ROM to within 0.15 clocks a read. Whether LK3's wait follows
the ROM's select while booting is read from the diagram, not traced. The two pairs of chips behave the same, and most
instructions take the same clocks on both; the string instructions, `CHECK`,
`DEI`, `MEI`, `SAVE`, `RESTORE`, `ENTER`, `EXIT` and the floating-point
instructions differ by a few clocks each. `chip_revision=R/E` takes the
Rev. R and Rev. E table, fitted to that board's measurements, which the
Rev. K and Rev. D table misses by 2.0 % on average and this one by 0.7 %.
Rev. R's `QUOi` varies by up to 1.4 clocks with no pattern found, and is
not modelled.
ns32k-probe's `QUESTIONS.md` keeps the list, and the guide's
[open behaviour](https://rob-smallshire.github.io/ns32000-guide/emulation/open-behaviour/)
page the behaviours where the chips differ from the manual.

### What is measured, inferred and guessed

Every behaviour in the source names its evidence with the research's
labels: measured on hardware, read from the ROM, traced on the circuit
diagram, documented, inferred, or a guess. The ones a maintainer should
know:

- **Departures from the manual, measured on the board and followed:**
  `CHECKB`/`CHECKW` store the 32-bit difference of the zero-extended
  number and lower bound, so a negative lower bound leaves ones in the
  upper bits (#356); `MOVSUB` and `MOVUSB` run in user mode without an MMU
  while the word and double forms trap ILL (#357); `LMR`, `SMR`, `RDVAL`
  and `WRVAL` in user mode without an MMU trap UND, not ILL (#362); the
  bit instructions in memory take the board's clocks, IBIT three more and
  TBIT two fewer than the set and clear forms (#360). The guide's
  [where the chips differ](https://rob-smallshire.github.io/ns32000-guide/emulation/open-behaviour/#where-the-chips-differ-from-the-manual)
  has the full list.
- **The NS32081 Rev. D faults**, on by default because the chip has them:
  `MOVLF` looks only at its source's exponent, so a NaN or infinity traps
  as overflow and a denormal or -0 gives a signed zero with underflow
  flagged (#358); some exact conversions report inexact, emulated for the
  values measured because the general rule is unknown; and a negative
  value ending in exactly .75 with an even result is not reported inexact,
  by an inferred rule (#359). See the guide's
  [errata](https://rob-smallshire.github.io/ns32000-guide/chips/errata/#ns32081).
- **A write to a constant destination** (`MOVD R0, 5`) is undefined, not
  pursued: National does not define it, no assembler produces it, and on
  the board it can stop the machine. Beebium does not trap, discards the
  result, leaves the constant unchanged and continues (the guide's
  [immediate mode](https://rob-smallshire.github.io/ns32000-guide/addressing-modes/immediate/)).
- **NMI nesting** follows the datasheet and the board agrees: three NMIs
  40 us apart nested three deep there as here, with entry clocks within
  3 of ours (the guide's
  [interrupt times](https://rob-smallshire.github.io/ns32000-guide/architecture/traps/#how-long-an-interrupt-takes)).
- **RETI** waits 32 clocks before its bus cycles: the measured 48 less the
  16 of the cascaded vector path the core takes because the undriven byte
  reads `0xFF`. That the board takes that path is inferred and a known
  limit; change `undriven_byte` and RETI's time changes.
- **The Tube access penalty** is one clock over a RAM access, read or
  write, which the board's measured 0.8 to 1.0 supports; the ROM and the
  links cost the same as RAM.
- **Seventeen unmeasured paths** stand in where the probes measured
  nothing, each modelled from the datasheet with a stated fallback (the
  design discussion, 4.3) and named in `Timing.hpp` so the list cannot
  drift: trace, NMI and INT entry (charged as the UND trap after the
  acknowledge cycle; the board's measured totals with a handler are within
  3 clocks but not yet used directly), the inert, `DIA` and `WAIT` paths,
  `BICPSRi` bit 4, the generic operation form and float operation costs,
  the FPU and divide traps, the trap split, and the five stopped string
  forms. `Cpu::all_unmeasured_paths()` returns them, and the in-process
  machine test reports which a Pandora V2.00 boot touches: INT only.
- **Not built:** the clock pause when host and coprocessor select the Tube
  together (`clock_pause` exists but nothing reads it; the board's LK13
  turns it off, and no software is known to depend on it), and
  self-modifying code within the prefetch queue, executed as the emulated
  queue holds it.
- **ADFS 1.30 corrupts hard-disc transfers at 6 MHz**, as the research
  predicted from its loop speeds against the board's limits, and under
  Beebium it does too. ADFS 1.40 is the cure on the co-processor, verified
  with no byte wrong; there is no forgiving-Tube option to hide the fault.
  At 8 and 10 MHz the same ROM keeps up: on the Workstation's board it is
  proven lossless on the hard disc and the floppy at both clocks
  (`clients/beebium-python-client/tests/ns32016/test_ns32016_acw_adfs_1_30.py`), which is why the large
  board's preset fits it.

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
writes a DFS disc whose `!BOOT` runs the program on Shift-Break). Pandora's
system calls are `SVC` with a call number, listed in panasm's `pandora.inc`
and in the guide's
[system calls](https://rob-smallshire.github.io/ns32000-guide/systems/pandora/#system-calls);
`OS_EXIT` returns to the prompt.

### Settings

| Key | Values | Default | Meaning |
|---|---|---|---|
| `rom` | a path, or a shipped ROM's filename | `acorn-pandora_2_00.rom` | The Pandora image, 32 KB (two 27128 EPROMs). V1.00 and V0.61 are `acorn-pandora_1_00.rom` and `acorn-pandora_0_61.rom` |
| `ram` | `128`, `256`, `512`, `1024` | `1024` | Kilobytes of dynamic RAM, as the board's link and bank count allow |
| `clock` | `6`, `8`, `10` | `6` | The CPU clock in MHz: 6 as most boards were sold and as measured, 8 as a few were sold, 10 as some owners have upgraded theirs; the board timing at 8 and 10 is inferred (see Fidelity) |
| `chip_revision` | `K/D`, `R/E` | `K/D` | The revisions printed on the NS32016 and NS32081, which choose the instructions' fitted clocks: a Rev. K with a Rev. D, or a Rev. R with a Rev. E (see Fidelity) |
| `rom_wait` | `0`, `1`, `2` | `0` | Wait states on every access to the ROM, as link LK3 gives them (PW1 one, PW2 two): none on the measured 6 MHz board, one on the 10 MHz board (see Fidelity) |

On the command line: `--tube-32016 ram=512`, `--tube-32016 rom=/path/to/pandora.rom`,
`--tube-32016 clock=10`, `--tube-32016 chip_revision=R/E`, and for the 10 MHz board as it was
timed, `--tube-32016 clock=10:chip_revision=R/E:rom_wait=1`. The macOS, Linux and Windows apps offer the same settings where
New Machine configures the Tube, from the manifest.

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
board is known of, nothing more. The Cambridge Workstation's 4 MB board is a
different board, outside this setting: a 10 MHz part with one wait state,
eight 512 KB banks chosen by A19 to A21 and nothing above 4 MB, as its service
manual's circuit diagram shows (`docs/discussion/acw-32016-board.md`, with
the sheets in `docs/discussion/acw/`).

### Compile-time switches

The remaining switches are defaults in the plugin's `Options.hpp`, each
with its evidence label, changed by editing and rebuilding; the test
`options_defaults_are_in_range` checks the edit. They are `nmi_nesting`
(on), `tube_access_ns` (150 ns, one clock at 6 MHz and two at 8 and 10),
`undriven_byte` (`0xFF`),
`clock_pause` (off, and not built), and the three Rev. D faults
`fpu_movlf_checks_exponent_only`, `fpu_false_inexact` and
`fpu_missed_inexact` (all on). The chips' own behavioural options live in
`ns32k/Cpu.hpp` (`CpuOptions`), defaulting to the measured board.

## The Cambridge Workstation's board

The Acorn Cambridge Workstation (ACW 443) carried a different 32016 board,
Acorn's "Large 32016 Second Processor", read from the ACW service manual's
circuit diagram (`docs/discussion/acw-32016-board.md`; the rejoined sheets
are in `docs/discussion/acw/`). It is a second plugin over the same core,
Tube, debugger and Pandora image, `acorn-acw-32016-coprocessor`, fitted with
`--tube-acw-32016` and shown as "Acorn Cambridge Workstation 32016":

```
beebium-model-b-plus start --tube-acw-32016 ...                 # 10 MHz, 4 MB, Pandora V2.00
beebium-model-b-plus start --tube-acw-32016 clock=8 ram=1024    # the 8 MHz build, 1 MB
```

| Setting | Values | Default | Meaning |
|---|---|---|---|
| `rom` | a path, or a shipped ROM's filename | `acorn-pandora_2_00.rom` | The same Pandora image; the board's bill of materials lists the V2.00 part numbers |
| `ram` | `512` to `4096` in steps of `512` | `4096` | One to eight 512 KB banks of 41256 chips; 4 MB as sold |
| `clock` | `8`, `10` | `10` | 10 MHz as designed, from a 20 MHz crystal; the manual's link notes show an 8 MHz build |
| `chip_revision` | `K/D`, `R/E` | `K/D` | The NS32016 and NS32081 revisions whose fitted clocks the core takes, as on the co-processor; which the Workstation's boards carried is not known |
| `refresh` | `64`, `128` | `64` | The refresh interval in CPU clocks, link S12; 64 as the drawing is linked |
| `wait` | `auto`, `on`, `off` | `auto` | One TCU wait state on every bus cycle, link MLW1A; `auto` fits it at 10 MHz and not at 8, as the manual's rule says |

The co-processor's `rom_wait` is not offered: this board's wait state is the
TCU's, on every bus cycle, ROM and RAM alike, and its diagram has no link for
the ROM alone, so the server refuses `rom_wait` here as an unknown parameter.

What differs from the co-processor, all from the diagram: RAM once at
000000-3FFFFF with nothing from 400000 to EFFFFF (a write there is lost and a
read undriven), the devices only in the top megabyte with A19 undecoded, the
ROM at every address while booting, eight configuration bits (FF, as the
photographed boards are linked; the manual's rule would give FD for a board
without an MMU), and the Tube decoded without ST3, so interrupt-acknowledge and
end-of-interrupt cycles read Tube register 1's status and the core's
cascaded-vector path is never taken. The clock pause is wired in with no link
to disable it. Pandora's banner reads `4096 KB`, as the manual shows, and
Panos 1.40 runs from the co-processor preset's 30 MB hard disc at 10 MHz with
the wait state. Nothing on this board has been measured: the instruction
timings are the core's, the board figures are the diagram's and the
co-processor's, each labelled in the plugin's `Options.hpp`. Photographs of
two real boards (cited in the analysis) confirm the parts: a loose board with
a 20 MHz crystal and the wait-state link fitted, and a complete working
machine with a 16 MHz crystal and no wait-state link, so both of the
plugin's clocks were built; all 128 DRAMs, an empty MMU socket, the refresh
link at the 64-clock position, and no link on the configuration pins on
either, which is why the byte reads FF. Pandora V2.00 never reads it.

The preset `model-b-plus-large-32016-copro`, "Model B+, Large 32016 Copro
(10 MHz)", is the co-processor preset with this board in place of the wedge:
the same Model B+ 64K host, DFS 2.26 and the 30 MB Panos disc, the board at
10 MHz with 4 MB, and ADFS 1.30 in slot 11, the release the Workstation
shipped: it has the floppy driver 1.40 lacks, and at 8 and 10 MHz it is
proven lossless on hard disc and floppy (the proof is the test named under
"Where fidelity stops"); at 6 MHz it loses data, so the co-processor preset
keeps 1.40. It is not an Acorn Cambridge Workstation: the 443
had its own OS, DFS, Terminal and DNFS ROMs, a 20 MB Winchester and a mouse
board of its own, all recorded in the design note's "The machine around the
board" for a later programme. The seven Panos library discs require a
32016-family coprocessor, so they are usable with either board.

## Firmware

Three Pandora images ship with the plugin, in its `roms/` directory, declared
in `manifest.json` with their sizes and SHA-256 digests, which the Python
firmware test checks; at run time the board checks only the size:

| Image | Notes |
|---|---|
| V2.00 | The ROM of the measured board; 4 KB of code in a 32 KB image. Byte-identical to the pair of EPROMs (0201-763-02 and 0201-764-02) in the [Panos 1.4 Upgrade Kit](https://archive.org/details/panos-14-upgrade-kit), interleaved. The default |
| V1.00 | Two copies of similar code; starts with a jump. Not analysed |
| V0.61 | Nearly full, with Panos-like names; starts with a jump. Not analysed |

The host needs no special ROM: the Tube host code in the DFS (or the Master's
MOS) drives the board as it drives any coprocessor.

## Maintaining it

- **The clocks tables are generated.** `tests/tools/generate_timings.py`
  imports ns32k-probe's `TIMINGS` and its revisions' changes, and writes
  `ns32k/Timings.hpp`: one `clocks::Table` for each pair of chip revisions
  that `chip_revision` offers (`kRevisionKD`, the fitted Rev. K and Rev. D
  clocks, and `kRevisionRE`, those with the Rev. R and Rev. E changes),
  each with a field per key and the per-form table that resolves the
  model's fallbacks. Every table has the same keys, and the generator
  refuses a revision that has others. A new pair is a new entry in the
  generator's `REVISIONS`, a new `ChipRevision` and a new value of the
  setting in both manifests. The header is stamped with the ns32k-probe
  commit it came from, so run it from a clean ns32k-probe checkout in that
  project's environment. The model's *rules* (`chip.py`) are not generated: a change
  there is ported by hand to `Timing.cpp`, `Cpu.cpp` and `tests/Replay.cpp`.
- **Regenerating the oracle data.** `results/timing-oracle.tsv` is copied
  unchanged; `generate_timing_steps.py` writes the recorded steps and
  `copy_timing_programs.py` the probe programs and row tables; then the
  loop count in the oracle test is updated. With `--ten`, the two write the
  10 MHz board's files instead (`timing-steps-10mhz.txt`,
  `timing-programs-10mhz.tsv`, `timing-rows-10mhz.tsv`, `timingB.bin` and
  `timingC.bin`), for `results/timing-oracle-10mhz.tsv`, which is copied
  unchanged too. `tests/data/SOURCES.md` records provenance. The oracle's
  interpreter has one stack pointer and is wrong for six cases the test
  lists by row, in both oracles.
- **The bus model is ported by hand too.** `ns32k/Bus.cpp` is
  `bus.py`: refresh, the prefetch queue, the ROM's wait states and the
  booting flag that `is_rom` reads. A change there is ported to it, and
  both oracles then say whether the port is exact.
- **Fitted constants move together.** Only totals are measured, so the
  split between two constants is arbitrary and some are negative; a trap
  and `RETT` were fitted apart only by PROBE9 and must change together or
  CONFORM's SVC and undefined-instruction timings break.
- **A new unmeasured path** must be added to the list in `Timing.hpp` or
  the core does not compile.
- **`Memory::fetch` and `Memory::traits` must have no side effect**: the
  core calls them speculatively.
- **A zero divisor** is found after the instruction has started; the core
  goes back and runs it again as a trap, because a trap is timed from its
  own start.
- **After any change,** run `test_ns32016_core`, `test_ns32016_board` and
  `ns32016_machine`, then the Python `tests/ns32016/` set including the
  slow tests, and CONFORM by hand against the built server.

## Tests

| Where | What |
|---|---|
| `src/extensions/acorn-32016-coprocessor/tests/` (`test_ns32016_core`, 56 cases) | The core alone: decoding and every instruction family's results, the clocks tables against the fitted model, the ROM's wait states and the booting flag, the 3,067-loop and 3,681-loop timing oracles in replay and through the core with the registers checked against the model's interpreter, the board-measured cases (memory bits within 1.5 %; traps, returns, `SETCFG`, `CHECK` above the bound and conversions of zero within 0.5 to 3.5 %), interrupts, cycle-level deferral at the Tube, the NS32081 against the hardware's PROBE records |
| `tests/board/` (`test_ns32016_board`, 32) | The board: decoding, the boot latch, the links, RAM sizes and Pandora's size probe, the Tube window, the settings and what the board's profile gives the core |
| `tests/machine/` (`ns32016_machine`, 10) | An in-process Model B+ with the plugin: Pandora boots to its banner, the unmeasured paths a boot touches, the debugger's sequence contract |
| `clients/beebium-python-client/tests/ns32016/` | Through a real server: the plugin loads, Pandora boots on all three hosts, the Tube status row, the clock ratio, the entry stack pointer by both launch paths (slow, needs panasm and oaknut), the debugger and the disassembler, the ROM digests, Panos on the preset's hard disc |

The PROBE, PROBE5 and PROBE6 comparisons against the hardware's result files
are slow Python tests, skipped in CI lanes and when the ns32k-probe checkout
is absent. CONFORM is not in the suite.

## References

- `discussion/ns32016-coprocessor-design.md`: the design, the evidence
  labels, the research peer's answers and the history of every decision.
- The NS32000 Guide (https://rob-smallshire.github.io/ns32000-guide/): the
  [Acorn 32016 board](https://rob-smallshire.github.io/ns32000-guide/systems/acorn-32016/),
  the [Tube](https://rob-smallshire.github.io/ns32000-guide/systems/tube/),
  [Pandora](https://rob-smallshire.github.io/ns32000-guide/systems/pandora/),
  the [timing model](https://rob-smallshire.github.io/ns32000-guide/timing/full-model/),
  the [errata](https://rob-smallshire.github.io/ns32000-guide/chips/errata/)
  and the [open behaviour](https://rob-smallshire.github.io/ns32000-guide/emulation/open-behaviour/).
- ns32k-probe (https://github.com/rob-smallshire/ns32k-probe): the probes
  (`docs/probes.md`), the timing model (`docs/timing-model.md`), CONFORM
  (`docs/conform.md`), the questions and the line drawn (`QUESTIONS.md`),
  and the results by date under `results/`, each with a README.
- panasm (https://rob-smallshire.github.io/panasm/): the assembler and
  running programs under Pandora.
