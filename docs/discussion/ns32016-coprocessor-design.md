# The Acorn 32016 Co-Processor: design and work programme

Status: draft, 18 December 2026, on the `ns32016` branch. The architect's
specification for the fourth Tube coprocessor; the normative contract it is
built against is `docs/tube-coprocessor-contract.md`, and the how-to is
`docs/coprocessor-extension-guide.md`. The research peer reviewed the
first draft's questions on 18 December 2026; its answers are folded in
below, each marked with its evidence as that project marks it: [M] measured
on hardware, [R] read from the ROM, [T] traced on the circuit diagram, [D]
documented, [I] inferred, [G] a guess to fill a gap.

## 1. What is being built

The Acorn 32016 Second Processor, also sold as the Acorn Cambridge
Co-Processor and announced as the 16032 Second Processor: a National
Semiconductor NS32016 at 6 MHz with an NS32081 floating-point unit, up to
1 MB of dynamic RAM, the 4 KB Pandora ROM, and the Tube as its only
peripheral and only source of interrupts. The Acorn Cambridge Workstation's
32016 board, once thought the same board with more memory, turned out a
different one when its service manual was read: 10 MHz with a wait state,
4 MB in eight banks, its own decoding. It is a second plugin over this one's
shared code (section 4.8).

Out of scope, by decision: the NS32082 MMU (its socket was empty on every
board Acorn sold; the memory-management instructions trap as undefined
exactly as on a board without one), Panos until the Pandora machine is
accepted, and any speed other than the board's own clock.

The design is new. MAME's NS32000 core has no instruction timing and no
prefetch queue (its own TODO list says so), and B-Em's 32016 gets every Tube
transfer right at every pace, which the real board does not. Both were
measured against the hardware by the ns32k-probe project and found wanting;
neither is copied. Beebium's core is written from National's and Acorn's
documents as retold in the NS32000 Guide, and from the measurements of one
real board.

## 2. Sources of truth, in order

1. **The research peer session** is the authority on the NS32016,
   NS32081 and the Acorn board. It holds the measurements. Ask it before
   deciding anything the documents below leave open.
2. **The NS32000 Guide**, `~/Code/ns32000-guide` (published at
   rob-smallshire.github.io/ns32000-guide). Its `data/` directory is
   machine-readable and MIT-licensed: `instructions.tsv` (every encoding),
   `semantics.toml` (operation, flags, traps per family), `examples.json`
   (the bytes of every example), `timings.tsv`, `national.tsv`,
   `cost-model.json`. The pages `emulation/checklist.md`,
   `emulation/open-behaviour.md`, `systems/acorn-32016.md`, `systems/tube.md`,
   `systems/pandora.md`, `timing/full-model.md` and `timing/boards.md` are
   required reading for both developers.
3. **The timing research behind ns32k-probe.** Its analysis of Acorn's board
   is the board as an emulator needs it (address decoding, boot latch,
   refresh circuit, Tube connection, Pandora's NMI trick, transfer limits);
   its test vectors hold 140 worked examples from National's manuals with
   their bytes. The third-party material it keeps is not ours to copy from;
   the Pandora ROM among it is Acorn's and enters Beebium only on Rob's
   explicit yes, per item.
4. **ns32k-probe**, `~/Code/ns32k-probe` (MIT). `src/ns32k_probe/timing/`
   is the fitted timing model (`bus.py`, `chip.py`, `timings.py`,
   `events.py`), `results/timing-oracle.tsv` its 3,067 measured loops, and
   `results/*/RESULTS`, `RESULT6` the behaviour of the real chip in 422
   cases. `build/` holds the probe discs (`probe.adl` and friends), which
   Beebium can run end to end with a real emulated host.
5. **panasm**, `~/Code/panasm` (PyPI `panasm`): the assembler for every test
   program we write. Tests never hand-assemble bytes that panasm can
   produce.

The two 1980s emulators are not sources.

## 3. Architecture

A plugin, `src/extensions/acorn-32016-coprocessor/`, after the AES pattern
(a CPU outside the 6502 family behind the unchanged `Coprocessor` and
`CpuDebugTarget` interfaces; see guide section 6, "instruction-level"):

```
acorn-32016-coprocessor/
  ns32k/            the chips: no Beebium dependency, a static library
    Decoder.*       bytes -> Instruction (format, operation, operands,
                    displacements, index bytes, lengths)
    Cpu.*           the NS32016: registers, the interpreter, traps,
                    interrupts, the module and dispatch mechanisms
    Fpu.*           the NS32081 slave: F0-F7, FSR, the operations
    Bus.*           the bus model: 4-clock cycles, the 8-byte queue,
                    DRAM refresh and wait states as board parameters
    Timing.*        the execution-unit model: the fitted clocks table
                    and the per-instruction rules, fed by a Step record
    Step.hpp        what the interpreter tells the timing model about
                    each instruction it has executed
  Board.*           Acorn's board: address decoding, the boot latch, ROM
                    and RAM repeats, configuration links, the Tube window,
                    the interrupt-acknowledge rule
  Options.*         every run-time choice, with its default and provenance
  beebium/
    Tube32016.*     Coprocessor: runs the board against the host clock,
                    the Tube-ordering rule, PIRQ/PNMI sampling, PRST
    Debug32016.*    CpuDebugTarget and the CpuDescriptor
    Extension.*     CoprocessorExtension; plugin_entry.cpp at the top
  manifest.json     cli "tube-32016", short_name "32016",
                    keywords ["NS32016", "32016", "16032", "Cambridge",
                    "Pandora", "Second Processor"]
  roms/             Pandora, when Rob provides it
  tests/            the C++ suites (section 6)
```

Rules the AES established and this plugin keeps: the chips know nothing of
Beebium; `TubeUla` is linked and called, never copied; the plugin hosts no
gRPC service; cycle costs come from one timing component, not from
constants scattered through the interpreter; every behaviour has a comment
naming its source (DOC, SRC, MEASURED, INFERRED, AGREED, UNKNOWN), and the
Guide's `{evidence}` marks map onto those labels.

### 3.1 The clock

Count time in crystal ticks, 12 MHz, so `ClockRatio {6, 1}` against the
2 MHz host; a CPU clock is two ticks. The reason to go below the CPU clock is
the Tube clock pause (section 4.5), which is sampled on the 12 MHz
oscillator. `clock_hz()` is derived from the ratio, as the guide requires.

The `clock` setting (25 December 2026, Rob: few boards were delivered at
8 MHz, and some owners have upgraded theirs to 10 MHz) offers 6, 8 and
10 MHz, crystals of 12, 16 and 20 MHz, so `{6, 1}`, `{8, 1}` and `{10, 1}`
and three, four or five CPU clocks a host cycle; the default stays 6. The
instruction timings are in CPU clocks and hold at every clock. The board's
figures in CPU clocks were measured at 6 MHz only, and are carried to 8 and
10 by inference: the refresh counter runs on the board's clock (stopping the
TCU's clock stops it, section 3.5 [T]), so it stays 64 clocks and a refresh
comes sooner in real time [I]; the Tube access penalty is taken as a time,
150 ns from the measured 0.8 to 1.0 clocks at 6 MHz, rounded up to whole
clocks because the TCU lengthens a cycle by whole wait states, so one clock
at 6 MHz and two at 8 and 10 [I]; RAM and ROM get no wait state at any clock
[G], which a 10 MHz timing loop from RAM and from ROM on an upgraded board
would settle. The oracle and CONFORM are 6 MHz facts. The Cambridge
Workstation's board is another board, at 10 MHz with a wait state on every
cycle (`docs/discussion/acw-32016-board.md`); its figures are not borrowed
for an upgraded co-processor.

### 3.2 The interpreter and the timing model

Instruction-level, as the contract's Step 3b prescribes for this family.
For each instruction:

1. decode at PC (a decode cache keyed by address is an optimisation for
   later, measured first);
2. work out every operand's effective address and, for `TOS`, its stack
   effect, before touching anything (this is also what the Tube-ordering
   rule needs, 4.6);
3. execute, collecting the facts the timing model needs (operand values a
   time depends on, shift counts, division signs and exactness, string
   element counts, FPU operand values, whether a branch was taken);
4. hand a `Step` to the timing model, which advances the bus and queue
   clock by clock as `bus.py` and `chip.py` do, and returns the tick at
   which the next instruction may start.

**The bus model runs inline, not after the fact.** The Python model times
an instruction from a `Step` built after it has executed, which says only
when the instruction ended. The emulator needs the time of each bus cycle:
a Tube access happens part-way through an instruction, and a trap or NMI
entry is about 100 clocks long. So the interpreter owns the bus model and
drives it as it goes: every instruction-byte take, operand read, operand
write and internal wait advances the clock at the moment it happens, in
the order `chip.py` performs them. Nearly every value `chip.py` takes from
`facts` is known once the operands have been read, so no lookahead is
needed. `Step.hpp` therefore records what the interpreter did (for the
oracle harness and for tests) rather than feeding the timing; the two
must agree, and a test checks that they do.

Eight host cycles are only 24 coprocessor clocks; `MULD` takes about 87,
a divide about 130, and a string is unbounded. Overrunning the batch on a
long instruction that cannot touch the Tube is harmless. String and block
instructions must be able to stop between elements, which is also where
the chip recognises interrupts.

The clocks table is a C++ re-expression of the Python model, constant for
constant, carried over verbatim as data (a generated header from
`timings.py`, with the source commit recorded; integer clocks suffice,
every constant is whole). The state carried between instructions is the
model's: the time, when the bus is next free, when the queue last gained
room, the queue as (arrival time, byte count) entries with its total and
next fetch address (not the bytes themselves), when the last cycle's T2
began, when the next refresh is due, and whether the last instruction was
a long one. It is kept exactly as accurate as the Python: the acceptance
test runs the oracle's 3,067 loops through both and requires the same
clocks to the printed 0.01, allowing about 0.1% for averaging. Where the
Python raises `UnknownInstruction`, the C++ uses the fallback rules of
section 4.3, each tagged modelled-not-measured so that a test can list
which paths a program exercised.

The refresh, wait-state and MMU-clock parameters are the board's, not the
chip's (`Board` in `bus.py`): `refresh_count` 64, `bus_extra` 0 for Acorn's
board.

### 3.3 Memory and the board

From the research analysis of the board, section 2, as equations the code should
read like:

```
RAM    = not A23 and not BOOTING
ROM    = not A19 and (A23 or BOOTING)
CONFIG = A23 and A19 and not A18 and read
TUBE   = A23 and A19 and A18 and ST3
```

- A20 to A22 are ignored: 1 MB of RAM repeats eight times through the
  bottom 8 MB; the top megabyte's devices repeat from 800000 up; the Tube
  decodes A1 to A3 only, so its 16 bytes repeat through 256 KB.
- RAM sizes: 128 KB, 256 KB, 512 KB, 1 MB (LK1 and bank count); Pandora's
  size probe (writes patterns in 128 KB steps from 20000) must find the
  right answer for each. The Workstation's 4 MB is chosen by A19 to A21
  and decoded with nothing above it, so its decoding is not this board's
  (section 4.8).
- The ROM sockets are 32 KB. Pandora V2.00's 32 KB image has our 4 KB in
  its first 4 KB and zeros above [R]; whether the real chips held zeros is
  unknown. The ROM is the 32 KB image, repeated through the ROM area; the
  4 KB is not repeated on its own.
- The boot latch: set by RSTO, cleared by any CPU write; while set, RAM is
  off and the ROM answers wherever A19 is low. Two instructions are
  fetched from the copy at 0 before the third, `MOVQB 0, @H'F90000`, ends
  the overlay [R].
- Configuration links at F90000, bits 0 (FPU) and 1 (MMU), read-only. The
  other bits, and every undriven line on the board, read as 0xFF, defined
  in one place so it can be changed [G: unknown; the bus is multiplexed so
  leftover address bits are possible]. Pandora V2.00 never reads the links:
  `OS_CONFIG` always returns 1 [R: F0029A, F0090E].
- A Tube read costs about 1 clock more than a RAM read (0.8 to 1.0), and a
  write 0.9; the ROM and the links cost the same as RAM [M, PROBE9
  2026-12-20; an earlier estimate of 2 was replaced in cfaca724].
- The Tube registers drive AD0 to AD7 only, at even addresses; a word read
  gives the register in the low byte and an undriven high byte. The Tube's
  select ignores A0 and HBE [T], so an odd access strobes the register
  below it, and a word or double-word access at an even address reaches
  successive registers; both are modelled, and logged in debug builds
  because they are inferred and untested.
- The interrupt-acknowledge cycle reads FFFF00 with bus status 0100 (ST3
  low), and RETI's end-of-interrupt read has status 0110, so neither
  reaches the Tube even though the addresses are in the Tube's area.
- Unused status bits read as 1 for registers 2 to 4; status 1 carries the
  control flags there (TubeUla does this already).

### 3.4 Interrupts

- PIRQ is INT, level-sensitive, non-vectored (CFG.I is clear: Pandora's
  `SETCFG [F]`), through dispatch entry 0. PNMI is NMI, falling edge, entry
  1. Both are sampled by IC5 on the rising edge of CTTL, so each arrives up
  to one CPU clock late; the CPU recognises them at instruction boundaries,
  and between the elements of a string instruction.
- Every interrupt and trap goes through the dispatch table at INTBASE and
  the module descriptor it names, loading SB and the program base from the
  descriptor each time. Pandora's NMI entry is a live descriptor at H'30
  whose "static base" is the transfer pointer; cached copies break it.
- Nesting. By the datasheet an NMI that arrives before `RETT` is taken at
  the boundary before it. Nesting under a too-fast host was seen only in
  MAME; there is no hardware evidence either way, and the research peer's
  model puts the PROBE5 pair edges nearer the hardware without nesting and
  the byte edges between. Implement the datasheet's behaviour, put it
  behind an option, and report to the research peer which setting fits
  once PROBE5 runs (section 7).
- Entry costs are unmeasured; only trap-plus-return is [M: about 146
  clocks]. Section 4.3 has the fallback. If one constant is ever calibrated
  against the PROBE5 edges it is NMI entry alone, said so in the code; no
  tuning of several constants to hit the edges.

### 3.5 The Tube clock pause

When host and coprocessor select the Tube together, the TCU's clock input
is held low for as long as the host's select lasts, at most about one host
cycle; everything on the board stops, refresh counter included. At worst
6% on a Tube-polling loop. Beebium knows the host cycle of every host Tube
access, so this is modelled as a stall of the coprocessor's tick clock
from the next 12 MHz edge after both selects are low until the host's
select ends [T], stopping the FPU and the refresh counter too. Low
priority and cheap: built after everything else works, behind an option,
tested by PROBE5's contention rows.

### 3.6 The Tube-ordering rule

Finer than the AES's stop-before-the-instruction rule, because one
instruction can make several Tube accesses (`MOVD` across two registers,
`ADDB` to one) and the later ones could fall past the ticks due. The core
owns the rule, at bus-cycle granularity (core developer's proposal of
18 December 2026, accepted): `Cpu::step(deadline)` asks the board, through
`Memory::traits()`, whether each data cycle is time-ordered (the board
answers from its decoding and `st3`); if a time-ordered cycle's clock
would fall after the deadline, `step()` returns `Deferred` with the
registers and the clock unmoved, and the next call resumes at that cycle.
Cycles already performed are answered from a log, never repeated (reads
and writes alike), the bus model's state is restored to the instruction's
start so the resumed instruction times identically, and no interrupt is
recognised while an instruction is deferred. Every Tube access is thus at
or before its deadline; instructions without one may overshoot, the
overshoot carried into the next batch; strings stop between elements.
Interrupt and trap entries are sequences of bus cycles like any other and
obey the same rule. The board sees bus cycles of one or two bytes, each
with its own clock (the start of T4, when the strobe ends [D], taken as
the moment a Tube register acts [I]), so a double word at FFFFF0 arrives as
two word reads, as on the real bus.

The Tube read penalty and the undriven byte are the board's, applied
through `traits().extra_clocks` and the value `read()` returns; the chips
know nothing of the Tube. The board applies the one-clock interrupt
synchroniser and, if the clock pause is built, stops converting ticks to
CPU clocks for its duration, which also stops the refresh counter.

Known deviation: the core decodes from the bytes in memory at decode time
while the bus model times prefetches without seeing bytes, so code that
modifies itself within the 8-byte queue runs the new bytes where the real
chip could run the old. Pandora and the probes do not do this. Recorded
here so a future bug report can be matched to it.

### 3.7 The FPU

The NS32081 as a slave: the CPU waits throughout; operands move over the
slave protocol at the measured `slave.*` costs. Arithmetic through a
software floating-point library (Berkeley SoftFloat 3, BSD-3, vendored
under `third_party/`), not host doubles: the FSR has four rounding modes,
and the inexact, underflow and overflow flags must be exact and
compiler-independent. The chip's rules: no infinities, NaNs or denormals
as results; overflow, divide by zero, invalid and reserved operands always
trap; underflow and inexact trap only if enabled; `MOVf` copies reserved
operands without trapping; a trap leaves the destination and PSR unchanged
but updates the FSR; TT is set after every FPU instruction, not only on
traps; L cleared by `CMPf`; the UND against FPU trap distinctions as the
open-behaviour table has them. The three Rev. D faults are options
defaulting to the real behaviour: `MOVLF` checks only the exponent, so a
NaN or infinity traps as overflow and a denormal or -0 gives a signed zero
with underflow (and a trap if enabled) [M, PROBE8 2026-12-20; #358]; the
false-inexact fault is emulated for the values the table lists, marked
incomplete, because the general rule is unknown; and the missed inexact
report for a negative value ending in exactly .75 with an even result
follows the findings' rule [I, PROBE8 2026-12-20; #359]. The
divider's SRT timing rule (`overshoots` in `chip.py`, about twenty lines in
64-bit integers) is ported; over 200 oracle rows check it. The result of a
division is the ordinary IEEE one; the rule affects only the time.

### 3.8 The debugger

`CpuDescriptor` family `ns32016`, 24 address bits, little-endian.
Registers in display order: R0-R7, PC (ProgramCounter), SP (the active
stack pointer, StackPointer), SP0, SP1, FP, SB, MOD, INTBASE, PSR (Flags,
with names C T L - - F Z N U S P I), CFG, FSR, F0-F7. Signals: INT, NMI.
`machine_type()` "Tube32016". Flat memory addresses are the CPU's 24-bit
addresses; `write` returns false for ROM and the links. The region model
names RAM, ROM, Links, Tube. Whole-instruction `step()`, so the
`mid_instruction` overrides are not needed. Client-side disassembly is
later work: the NS32000 Guide's `instructions.tsv` and n32dis exist, and a
Python disassembler for the client can be derived from the same table the
decoder is tested against.

## 4. Decisions from the research peer, 18 December 2026

### 4.1 Firmware

Three Pandora versions exist, all 32 KB images, in B-Em's source tree
(`src/NS32016/pandora/`): V0.61 (SHA-256 d16832e4...), V1.00 (20756de1...)
and V2.00 (81460fc6...). V2.00's first 4 KB are byte-identical to the 4 KB
image the ROM analysis was made from, and the other 28 KB are zeros. V0.61
is nearly full and holds Panos-like procedure names; V1.00 holds two copies
of similar code 16 KB apart; both start with a `JUMP` rather than
`SETCFG [F]`, and neither has been analysed. The Workstation's board takes
V2.00 too: its bill of materials lists the same part numbers. All are Acorn
copyright. **Rob decided on 18 December 2026 that
all three ship** as the plugin's declared ROMs, V2.00 (the measured
machine's) the default of the `rom` parameter, V0.61 and V1.00 selectable
by name.

### 4.2 Fidelity

The full model, because it can be checked exactly against the oracle and a
"3 clocks in 71" rule cannot. The transfer edges depend more on NMI entry,
which was never measured, than on refresh.

### 4.2a Where fidelity stops (20 December 2026)

Rob's decision, on the research peer's recommendation, after the
2026-12-20 board round. A question about the chips' behaviour is pursued
only if a manual defines the behaviour and the chip might differ, or
working software could plausibly depend on it, or it could hang or corrupt
an emulated machine that the real one survives. Everything else is
recorded as "undefined, not pursued", and nothing that can hang the real
board is tested on it again. The timing model counts as finished at an
average error below 1% with ordinary instructions within 3%; it stands at
0.58% over 3,067 loops, with 126 loops more than 3% out published as known
limits, reopened only if real software shows a problem. CONFORM is the
definition of done: an emulator that passes it is good enough, and a new
question needs a reason under the rule to get in. The revised CONFORM is
the last planned run on this board; other chip revisions and an MMU would
be new projects.

Under the rule, **a write to a constant destination** (`MOVD R0, 5`) is
undefined, not pursued: National does not define it, no assembler produces
it, on the board it can stop the machine (ADDD and MOVQD to a constant
upset the next file operation and one MOVD after a memory-relative read
hung it, cause unknown), the rule found for where the result goes covers
MOVD only, and following even that would mean carrying an address through
almost every instruction for the sake of broken programs. Beebium does not
trap, discards the result, leaves the constant unchanged, steps over it
and continues; the measurements stay on record in ns32k-probe
(`results/2026-12-20-cruxinc/`, findings B22). This replaces the
last-address behaviour below.

### 4.3 Fallbacks for what the probes did not measure

Already measured, not gaps: CXP, CXPD, RXP, SVC, BPT, FLAG, UND and the
divide-by-zero trap, RETT, ENTER/EXIT/SAVE/RESTORE with any register
count, strings with options. The fallbacks, all tagged modelled-not-measured:

- Trap and return: PROBE9 (2026-12-20) split the sum: `RETT.before` 28,
  the traps 30 to 46 (`UND` 30, `SVC`/`BPT` 31, `FLAG` 34, `DEIi` 40,
  `QUOi` 46) [M, #363]; the sum is unchanged, and the two move together.
- NMI and INT entry: the UND trap's cost plus one byte read for the
  acknowledge [G]; PROBEA's totals (NMI 189.9, INT 194.0 with the handler)
  were within 3 clocks before the trap refit took 26 clocks off `UND.trap`,
  and have not been re-checked since. Bus order: acknowledge read; push PSR (2), MOD (2),
  PC (4); read the dispatch entry (4); then SB from MOD+0 and the program
  base from MOD+8.
- RETI: measured at 48 before its bus cycles from a pushed frame [M,
  PROBE9; #363]. The model leaves out what RETI reads of the interrupt
  controllers; the core makes those cycles, and with an undriven FF as the
  vector takes the cascaded path (two end-of-interrupt cycles and a double
  word of the table, 16 clocks), so it waits 32, RETT's 28 plus Appendix
  B's 4 [I: that the board takes the cascaded path; the end-of-interrupt
  cycles have ST3 low, so the Tube is not selected and nothing drives the
  byte, and FF is an assumption]. Known limit, not pursued under 4.2a:
  PROBEA has RETI only 13 clocks longer than RETT after a real INT,
  against 28 in PROBE9, which the undriven byte or the two handlers'
  alignment could each explain; the board has no interrupt controller, so
  working software uses RETT, either path leaves the same state, and a
  program cannot read the byte (a normal read selects the Tube).
- MMU instructions without an MMU: the UND trap [M].
- The FPU trap (vector 3): the operation's normal time, then the UND
  trap's cost [G].
- ROUND, TRUNC, FLOOR of 0.0: the 59-clock base with no shift [G].
- REM, DIV and MOD by zero: as QUO's trap.
- Missing `.stopped` keys for MOVS and the translated strings: that
  string's `.next`.
- BICPSRD and BISPSRD: as the W form. SETCFG 15, DIA 3 and a refill,
  WAIT 6 to 7 [D]. Anything else: ISR Appendix B's TCY plus bus cycles and
  fetching.

### 4.4 Interrupts

Nothing is measured about recognition latency, interrupted strings or NMI
entry alone; the only NMI measurements are the PROBE5 edges and the 32 us
echo. Recognise at instruction boundaries and between string elements
[D]; an interrupted string returns to its own address with R0 to R2
updated and pays its base cost again. The peer's model, taking entry as a
trap, puts type 0 and 1 at 31.2 to 31.5 us against 30.0 and 29.0 needed,
and types 2 and 3 at 34.8 to 35.0 against 36.0 and 35.5: expect errors of
1 to 2.5 us. Unexplained: the second byte of a pair costs 36 to 39 clocks
on hardware and 21 in the model.

### 4.5 The Tube window

Settled in 3.3 and 3.5: the 2-clock read penalty, the clock pause later
behind an option, 0xFF for undriven lines, odd and multi-byte accesses
modelled and logged.

### 4.6 The FPU

Settled in 3.7.

### 4.7 Oracles

- Probe discs and manifests: `ns32k-probe/build/` (gitignored; the same
  files are release v0.1.1 on GitHub). For the oracle use the programs
  that really ran: `results/*/programN-HASH.zip` with `kernelsN-HASH.json`
  beside each; PROBE2 and PROBE3 in `build/` are newer and their addresses
  differ, PROBE4, 6 and 7 are identical.
- `ns32k-probe compare HARDWARE EMULATOR` serves PROBE and PROBE6 only, and
  both files must come from the same build: hardware files are
  `results/2026-12-11-cruxinc/RESULTS` (manifest-614A46EE.json) and
  `results/2026-12-17-cruxinc/RESULT6`. For the timing probes use `report`
  and compare with the saved reports.
- Build the direct timing harness first: it needs no Tube, host or
  Pandora. The recipe is at the end of `ns32k-probe/docs/timing-model.md`;
  run the rows in order, since some use buffers earlier rows filled.

Pass criteria:

| Check | Criterion |
|---|---|
| Against `model` and `model_no_refresh` | Agreement to the printed 0.01 clock, allowing about 0.1% for averaging; any other difference investigated |
| Against `measured` | Mean 0.55%, median 0.16%, worst 12.3%, as the Python; not improved by tuning |
| PROBE and PROBE6 | Identical to the hardware on every row, except documented exceptions (two PROBE6 tests, which write to a constant, crash the real machine) |
| PROBE5 | Edges within 2.5 us for types 0 to 3 and 1 us for type 6; type 7 at 9 us a byte |

### 4.8 The Cambridge Workstation

The ACW 443 service manual and its circuit diagram were read in December
2026; `acw-32016-board.md` is the analysis, with evidence and confidence for
each statement. The board is a different one: 10 MHz from a 20 MHz crystal
(the 8 MHz of Martin 1987 is a build the manual's link notes also mention),
one wait state on every bus cycle, eight 512 KB banks by A19 to A21 with
nothing above 4 MB, devices in the top megabyte only with A19 undecoded, the
ROM at every address while booting, eight configuration bits, the refresh
interval on link S12 (most likely 64 clocks), and the Tube decoded without
ST3, so the acknowledge cycles read its register 1. It is the plugin
`acorn-acw-32016-coprocessor`, sharing this one's core, Tube side, debugger
and extension through `Ns32016Board`; only its board, options and extension
are its own. Its preset, with the Workstation's 20 MB disc and 80-track
floppy, is a separate step. Nothing on it has been measured.

### 4.9 Licences and credits

ns32k-probe is MIT, copyright 2026 Robert Smallshire: a C++ port in GPLv3
Beebium keeps the MIT copyright and permission notice. The Guide's code and
data are MIT, its text CC BY 4.0. Credit the probe project, and Cruxinc
(Elliot) for the hardware runs; Kortink (scans) and fesh0r (n32dis) only if
something of theirs is used. Rob owns both projects and settles any doubt.
Manuals and ROMs are not covered: copies live in the gitignored
`docs/datasheets/`. The peer advises not reading B-Em's or MAME's CPU
source if the design is to be fresh; it consulted neither.

### 4.10 The width of the address registers

Settled by the peer the same day: PC, SB, SP0, SP1, FP and INTBASE hold
24 bits, the top eight permanently zero [D: ISR 2-2 and the NS32016
datasheet], and for SP measured [M: PROBE6 test 303's `MOVD R0, <constant>`
wrote H'12345678 into the harness's saved-SP variable, by the last-address
rule of 5b; the harness's `LPRD SP` then loaded it and `SPRD SP` in test 313
returned H'00345678, so the load masked to 24 bits]. Rules
that follow: `LPRi` discards high bits and zero-fills a short source (so
Pandora's `LPRB SP, -128` gives H'000080); every write to these registers
is masked, pushes, pops and `ADJSP` included, so a push from SP = 0 gives
H'FFFFFC [I]; `ADDR` keeps the whole 32-bit sum from a zero-extended base
plus a sign-extended displacement, masked only when an address goes to the
bus or into a dedicated register [M for general bases, I for dedicated];
PC is pushed as a double word with a zero top byte, MOD and PSR as words;
values popped or read from a module descriptor take the low 24 bits [I].
The peer will propose an `LPRD`/`SPRD` test of each register for the next
hardware probe.

### 4.11 Answers to the integer core's questions (18 December 2026)

- `CHECKi` above the upper bound reads both bounds and costs 10 internal
  clocks for "high", not one read and 18: National counts both reads for
  every outcome and the one measured loop cannot tell the two apart [I].
- "A constant as the destination writes SP" was first demoted from [M] to a
  weak [I] (the harness restores SP after each test) and then replaced on
  19 December by the last-address rule (5b): the constant's value is
  written to the last effective address of a data operand in memory, which
  in the harness is the saved-SP variable. The core's PROBE6 replay no
  longer forces anything: it crashes at 304 and 305 and restarts as the
  board did, and all 377 records match (ddebeffe). On 20 December the rule
  was retired in turn: the board's fuller measurements (findings B22) show
  the target depends on operand kind, stack use and string state, two
  forms upset the next file operation and one hung the machine, and Rob
  ruled a write to a constant undefined, not pursued (section 4.2a); the
  result is discarded (5ac962b7). The PROBE6 replay now finishes in one
  start and compares 374 of the 377 records byte for byte; 304, 305 (the
  board crashed, ours finish) and 313 (ran on the SP that 303 had spoiled)
  are excluded with a comment citing the decision.
- An MMU instruction in user mode with CFG.M clear takes UND, not ILL
  [M, PROBE8 2026-12-20; #362]: the board reads ISR note 1 before note 2,
  where the first reading here took the opposite; supervisor mode is UND
  [M]. `MOVSUi`/`MOVUSi` work in supervisor mode; in user mode the byte
  forms execute and the word and double forms give ILL [M, PROBE8
  2026-12-20, all six forms; #357].
- `CHECKB`/`CHECKW` store the 32-bit difference of the zero-extended number
  and lower bound, so a negative lower bound leaves ones in the upper bits
  (`FFFFFF7F`, `FFFF007F` for 27 against -100) [M, CONF2 tests 182 and 183;
  #356]; the signed comparison and F are as documented, `CHECKD` is right,
  and the rule holds out of bounds too [M, PROBE8 2026-12-20, 57 cases].
- `DEIW`/`DEID` with the high half at least twice the divisor follow a
  shift-and-subtract divider with one lost quotient bit at the start [I,
  nine points], not "all ones and low half plus divisor"; the remainder
  register's width is unsettled.
- A PROBE8 is being collected: large-divisor DEI, CHECKB/W above the bound,
  LPRD/SPRD of each register, a user-mode LMR, SP around a write to a
  constant.

### 4.12 Traps the peer put at the top

Pandora's NMI descriptor at H'30 is live variables (3.4); the boot overlay
ends at the third instruction (3.3); displacements and immediates are high
byte first, everything else low byte first; `CMPi` sets the flags for the
second operand being less; traps return to the trapping instruction itself,
even SVC, and Pandora steps over it; with ADFS 1.30, 1.50 or 2.03 faithful
timing should corrupt some hard-disc transfers [I, never tried on
hardware], so a forgiving-Tube option is offered and documented.

### 4.13 What the peer wants back

1. The PROBE5 edges with nesting on and off.
2. Whether the pair cost comes out near 36 clocks from the Tube's own
   behaviour, such as the clock pause.
3. Whether ADFS 1.30 hard-disc saves fail as predicted.

## 5. Work programme

Two developers, partitioned by directory so that their commits do not
collide and the review can see each stream whole:

- **beebium-core-developer**: `ns32k/` and `tests/` under the plugin
  (the chips, the timing model, the data-driven suites). Works in a git
  worktree on `wip/ns32016-core`, cherry-picked onto `ns32016` by the
  architect after review.
- **beebium-tube-developer**: everything else in the plugin (`Board`,
  `Options`, `beebium/`, `manifest.json`, CMake, the Python tests under
  `clients/beebium-python-client/tests/ns32016/`), in the main checkout on
  `ns32016`.

The interface between them is `ns32k/Cpu.hpp`'s public surface and
`Step.hpp`, fixed first (phase 1) and changed only by agreement through the
architect.

### Phase 1: the test suite from the Guide (Rob's early step)

Before the core exists, the data in section 2 becomes tests that the core
must pass. Each suite reads its data at test time from a copy committed
under the plugin's `tests/data/`, with the source repository and commit in
a `SOURCES.md` beside it (panasm's rule for the same files). The suites:

- **Decoder vectors**: every row of `test-vectors.tsv` (less `erratum`
  rows) decodes to the instruction, operands and lengths its `source`
  states, and re-encoding through panasm's table agrees; every row of
  `instructions.tsv` is decodable; all 65,536 two-byte prefixes followed by
  zeros decode or are refused, none crash. The 140 ISR examples are the
  seed; `examples.json`'s 237 adds the Guide's own.
- **Semantics**: for each family in `semantics.toml`, a generated test that
  the flags listed as changing can change and that no other flag does, and
  that the traps listed are the only ones raised; the `checklist.md` items
  become named tests (one per bullet).
- **Results**: the 123 Guide examples that carry `:values:` tables (parsed
  from `docs/instructions/*.md` as `tests/test_examples.py` does there)
  become before/after tests on the real core: load the registers and memory
  named, execute the bytes, compare.
- **Open behaviour**: every row of `emulation/open-behaviour.md` is a test
  of what the real Rev. K and Rev. D did, marked MEASURED; where PROBE or
  PROBE6 recorded the case, the expected values come from the RESULTS file
  through `ns32k_probe.results`, not from prose.
- **Timing oracle**: `timing-oracle.tsv` driven through the C++ timing model
  from `Step` records produced by a Python-side reference run (the
  interpreter in `ns32k_probe.timing.interpreter` gives the Steps), with
  identical clocks required against `model` and `model_no_refresh`; later
  the same loops run on the real core (section 7 of the Guide's
  `emulation/test-data.md`: load the probe image at H'1000, set the
  registers, time arrivals at `loop`).
- **Board**: address-decoding equations, repeats, the boot latch, Pandora's
  size probe for each RAM size, the links, the Tube window at even and odd
  addresses, the acknowledge cycle, the refresh rule's pseudo-code as a
  table of (start, due) cases.

A generator in Python may write the C++ test tables from the data files
(checked in, with the generator and its inputs recorded), or the tests may
parse the TSV and TOML at run time with a small reader; the developer
chooses and says why. Catch2 names are ASCII and do not start with `--`.

### Phase 2: the bus and the timing harness

`Bus` (cycles, queue, refresh, wait states) and the clocks table ported
from the Python, driven first by Step records replayed from the Python
interpreter's output, so that the oracle suite passes with identical
clocks before any instruction executes in C++. This is the research peer's
"build the direct harness first".

### Phase 3: decoder and integer core on the inline bus

`Decoder`, `Cpu` without the FPU: all integer, bit, string, block, control
and processor-register instructions, traps, interrupts and the dispatch
mechanism, each driving the bus as it executes. Passes the decoder,
semantics, results and open-behaviour suites, and the oracle's loops run
on the real core now agree with the Python to the same criterion. The
fallback rules of 4.3 implemented and tagged.

### Phase 4: the board, Pandora and the Tube

`Board`, `Tube32016`, `Extension`, manifest. Acceptance: in a Model B with
`--tube-32016`, Pandora prints its banner and the `*` prompt; a panasm
`hello.s` on an ADFS disc runs with `*RUN`; `OS_VERSION` and `OS_CONFIG`
answer; the coprocessor's tick count is exactly 6 per host cycle over the
boot (the skew observer); `list-extensions` and `describe-extension` show
the plugin; the packaged-firmware proof passes; `test_tube_speed.py` gains
a 32016 row.

### Phase 5: the FPU

`Fpu`; the FPU rows of the results and open-behaviour suites; the FPU rows
of the timing oracle.

### Phase 6: the Tube at speed

PROBE5 inside Beebium with a Master 128 host: the measured limits (type 0
needs 30 us, type 6 needs 11.5 us, the type 2 start-up wait between 20 and
31 us) within the criteria of 4.7, run with nesting on and off and both
reported to the research peer; the clock pause behind its option, checked
by the contention rows; ADFS 1.40 against 1.30 on hard-disc transfers as
the inferred-corruption check, and the forgiving-Tube option shown to cure
it. PROBE and PROBE6 run end to end and `ns32k-probe compare` reports no
differences from the real board's RESULTS.

### Phase 7: the debugger, presets, documentation

`Debug32016` with the descriptor; Python debugger tests through
`connect_coprocessor()`; the shipped preset, by Rob's decision of 18 December
2026: a Model B+ 64K host with the 32016 Co-Processor, 1 MB and Pandora
V2.00; the Cambridge Workstation became a plugin of its own once its
service manual was read (4.8); `docs/`
pages: a `32016-coprocessor.md` as built, an entry in
`coprocessors-getting-started.md`, and this document's open points closed.

Panos follows as its own programme once Rob supplies the discs.

## 5a. The core's cost, as a baseline (18 December 2026)

Measured by the core developer on an M1 Max (Apple Clang 16, Release -O3,
Acorn board timing, flat memory, the core alone with no Tube, plugin memory
or host machine), best of 7 runs:

| Loop | M insn/s | ns/insn | host ns per emulated clock | one core at 6 MHz |
|---|---|---|---|---|
| Array sum: `ADDD -4(R1)[R2:D], R0; ACBD` | 11.6 | 86 | 3.40 | 2.0% |
| `MOVF F2, F0; MULF F1, F0` | 11.0 | 91 | 2.38 | 1.4% |
| `MOVF; DIVF` | 7.4 | 135 | 2.62 | 1.6% |
| NOPs, the costliest per clock | 18.0 | 56 | 12.1 | 7.3% |
| All 1,865 integer oracle loops | 12.6 | 79 | 3.44 | 2.1% |
| All 972 FPU oracle loops | 9.3 | 108 | 2.33 | 1.4% |

Ceilings from removing each part in a throwaway copy (array sum / NOP /
MULF): decode without a cache 12% / 10% / 13%; copying the 288-byte Step
each instruction 4% / 7% / 5%; the deferral log 4% / 0% / 1%; copying
registers and bus state 1% / 10% / 3%; all four 25% / 33% / 25%. The bus
model is about 24% of samples, mostly `Bus::take`. Decision: nothing is
optimised until the plugin is measured on the Raspberry Pi 5 with
`tools/perf/profile_server.py`; if that asks for it, the Step copy goes
first, and a decode cache must handle writes to code.

### The plugin on the Raspberry Pi 5 (19 December 2026)

Branch at 95d20e5c, Release build as the Pi runner builds, headless, Model
B+ host, 60 s windows, real time held in every case (achieved 1.000x, no
skipped ticks):

| Configuration | Server CPU | Emulation thread | Ceiling (at 10x) |
|---|---|---|---|
| Model B+ alone, BASIC prompt | 40.8 % | 34.6 % | 3.76x |
| B+ with the 32016 idle at Pandora's prompt | 51.7 % | 46.6 % | 2.18x |
| B+ with the 32016 busy (ADDD/MULD loop) | 47.5 % | 41.7 % | 2.81x |
| B+ with the 65C102 idle at BASIC | 46.9 % | 41.3 % | 2.77x |

The 32016 at its prompt costs about twice what the 65C102 costs over the
bare host, and the busy loop is cheaper than the idle prompt: Pandora's
polling loop is short instructions fetched one after another, MULD is a long
instruction with few fetches, so the cost is fetch and decode per bus cycle,
not arithmetic. The plugin is 15 % of all samples busy and 34 % idle at
10x; `Board::fetch_byte` alone is 25 to 30 % of the plugin's samples (a
byte-at-a-time fetch path under `Bus::prefetch_until`), then decode,
`sample_interrupts`, `Bus::take`. Decision: ship as is; the Pi holds real
time with about 2x headroom. The first optimisation, if one is ever wanted,
is the fetch path (a word fetch from the board and the decode cache), not
the Step copy the core-alone profile suggested.

## 5b. Phase 6 results so far (19 December 2026)

- **PROBE** (build 614A46EE, rebuilt from ns32k-probe commit 206ce43 and
  checked by SHA-256) run whole on a Master 128 host (MOS 3.20, DFS) under
  Beebium: all 45 test records byte-identical to the hardware's RESULTS.
  Only the header's entry values of R5-R7 and FP differ (all ones on the
  board, zero here); reset-time register contents, noted to the research
  peer. The slow Python test `test_ns32016_probes.py` holds this.
- **PROBE5** (build 0C062F77), one run per setting, edges in microseconds
  (types 2 and 3 per pair), board / nesting on / nesting off / criterion:
  type 0: 30.0 / 28.5 / 32.0 / 2.5; type 1: 29.0 / 29.0 / 32.0 (miss) / 2.5;
  type 2: 36.0 / 36.0 / 35.5 / 2.5; type 3: 35.5 / 35.0 / 36.0 / 2.5;
  type 6: 11.5 / 11.5 / 11.5 / 1; type 7: <= 9.0 / 9.5 (miss) / 9.5 (miss) /
  9 us a byte. Nesting on fits better; type 7 misses either way, and the
  paced raw R3 rows show the same half microsecond: ours is 0.5 us slower
  than the board on every row that ends at the 32016. Polled streams to the
  BBC run 12 % slow, to the 32016 4 % fast; the board slows 3.2 % when the
  BBC reads the Tube every 2 us and ours does not (the clock pause is
  unbuilt). Under test in a scratch build, not in the repository: whether
  the guessed Tube write penalty (2 clocks, [G]) accounts for it. No PROBE5
  test lands until the criterion is met or the research peer revises it.
- **Outcome of the PROBE5 work.** The Tube penalty is one clock on reads
  and one on writes (the quiet "reading the Tube" row, 5.772 us on the
  board, is matched at 1 and 2 and not at 0; the research model puts 1 as the
  best single value and withdraws its "at least 1.7"), NMI nesting stays on,
  and every edge meets its criterion; the PROBE5 edge test holds them. Open:
  "R3 by NMI, answered on R1" reads 34.4 to 35.8 us (varying about 1 us run
  to run) against the board's 32.0, two raw R3 rows are 0.5 us slow, and the
  polled streams to the BBC run 13.5 against 12.3 us a byte.
- **The NMI entry cost is unmeasured.** The split of the measured trap
  entry plus RETT (the ISR's Appendix B gives 40 and 35, sum 75, against
  the fitted 68) was tried moved by the datasheet-scaled 24 clocks: the six
  PROBE7 trap rows that return by RETT leave exact replay and five of six
  get worse (SVC board 1420.96, today 1425.00, moved 1416.00; FLAG 1454.24
  / 1454.00 / 1449.50), so the fitted split stands. The research peer then
  corrected itself: the 146-clock sum was measured for traps only, NMI
  entry has never been timed, and charging it as an UND trap is a guess. A
  cheaper NMI entry alone (14 to 23 clocks less, if the whole echo error is
  there) would fix the echo row, move the paced edges in both modes, and
  might let the bytes fit without nesting. So "nesting on fits best" rests on
  that unmeasured constant; nesting stays on as the datasheet's behaviour and
  is marked provisional in `Options.hpp`. Only hardware settles it (NMI entry
  alone, and whether a second NMI is taken before RETT): both are on the
  research list for PROBE8.
- **ADFS on a hard disc** (Model B+ host, `--acorn-scsi`, one run each):
  ADFS 1.40 loads and saves whole and part-sector files with no byte wrong;
  ADFS 1.30 loses bytes on type 1 loads (25 wrong of 55 with nesting on, 50
  off), on the tail of a mixed load, and hangs on every save (type 6), with
  the 32016 still waiting for bytes the host believes taken. That agrees
  with the research prediction from 1.30's loop speeds (type 7 at 10 us is
  safe, type 1 at 26 us and type 6 at 10 us are too fast). The forgiving-Tube
  option proposed in 3.5 and 4.12 was never wired in and is removed: ADFS
  1.40 is the cure. Whether the 1.40 ROM ships with a hard-disc preset is
  Rob's decision. OSGBPB part-sector transfers are untested.
- **PROBE6** (build 8DF2FA55): first 376 of 377 identical, test 313 recording
  a stack pointer equal to test 303's constant cut to 24 bits. The research
  peer re-read its harness: 303 ran in the same start as 313 (the results
  file is saved per group, so a crash in 304/305 re-ran 301-303), and the
  last memory address computed before each test is the saved-SP variable.
  Hence the rule [I]: a constant as a written destination writes to the last
  effective address of a data operand in memory, at the operand's size,
  24-bit; not to SP as earlier inferred. That also explains the 304 and 305
  hangs (SP becomes A2A2A3, in the ROM area, then 3) and the board's fourth
  program start. Built as the core option
  `constant_destination_writes_last_address` (on; pushes, fetches and
  ADDR-type operands do not update the address, a TOS operand does, a
  constant with an index still writes nowhere) and run blind against three
  predictions: 377 of 377 byte-identical, 304/305 still hang, 4 starts
  recorded. All three held (1bdbfd03). PROBE8 then measured the target
  directly (findings B22): the rule above covers MOVD only, ADDD and MOVQD
  to a constant upset the next file operation and one MOVD hung the board,
  so on 20 December the option was removed and the result is discarded
  (section 4.2a, 5ac962b7); the replay excludes 304, 305 and 313.

## 6. Testing conventions for this plugin

- C++ suites in the plugin's `tests/`, one executable, registered with
  ctest under names starting `ns32016_`; targeted runs by executable, full
  ctest before a push (`ctest -R` matches case names, not executables).
- Python tests under `clients/beebium-python-client/tests/ns32016/` named
  `test_ns32016_*.py` (unique basenames repository-wide), run against the
  built server; the end-to-end probe runs are marked slow and skipped in
  CI lanes, as #327's are.
- Test programs are panasm sources under `tests/programs/`, assembled at
  build time where panasm is available, with the assembled bytes checked in
  beside them so that CI needs no panasm.
- A copyrighted image enters the repository only on Rob's explicit yes for
  that item. The three Pandora images have it (4.1); Panos and Acorn's
  languages do not yet. Tests that need an image not yet shipped read a
  `BEEBIUM_*_FILEPATH` variable and skip with a reason.
- Flaky, low-value tests are removed, not hardened.

## 7. Acceptance for the first release

1. Pandora 2.00 boots to `*` on the Model B and the Master 128 hosts.
2. The probe suites PROBE and PROBE6 match the real board's results exactly.
3. The timing oracle's loops match the Python model's clocks to the
   printed 0.01, and the real board's measurements to the model's own
   accuracy (mean 0.55%, median 0.16%, worst 12.3%), with no tuning.
4. The transfer limits of PROBE5 are within 2.5 us for types 0 to 3 and
   1 us for type 6, and type 7 holds 9 us a byte.
5. The debugger shows the descriptor's registers and stops on breakpoints.
6. The server's cost at real speed on the Raspberry Pi 5 is measured with
   `tools/perf/profile_server.py` and recorded before the release notes are
   written.
