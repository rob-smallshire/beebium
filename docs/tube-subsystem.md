# Tube Subsystem

This document describes the Tube subsystem as built. The normative
statement of the coprocessor contract, with the reasoning behind each
decision and the record of how it was introduced, is
`docs/tube-coprocessor-contract.md`; this document summarises it and
describes the surrounding code. The history of earlier architectures is in
`docs/tube-architecture-evolution.md`. To add a coprocessor, read
`docs/coprocessor-extension-guide.md`.

## Overview

The Tube is Acorn's coprocessor interface: a custom ULA providing
bidirectional FIFO communication between two independent processor systems.
The host (the BBC Micro) handles I/O; the coprocessor (Acorn's term is
"parasite") runs application code. The two have independent clocks and
communicate only through the ULA's registers.

Beebium models this as two clock domains meeting only at the Tube ULA,
executed by one thread. The host `Machine` owns the clock. A coprocessor is
supplied by a peripheral extension plugin and is driven in host time through
a small contract: the host tells it how far to run, it converts host cycles
to the board's crystal ticks with an exact rational ratio, and it runs. The host runs it in
batches of up to eight host cycles, and exactly to the host's own cycle
before any host access to a Tube register, so every register access on both
sides happens in host-time order. Nothing about a coprocessor's CPU family is
known to the core, the server or the clients: the 6502 second processors are
plugins like any other, and their debugger is served from a description the
coprocessor supplies.

Five coprocessors ship: `tube-65c02`, the Acorn 6502 Second Processor (65C02
at 3 MHz, 64 KB, Tube client v1.10); `tube-65c102`, the 65C102
Co-processor from the Master Turbo (65C02-family at 4 MHz, 64 KB, client
v1.20); `tube-aes`, the Acorn ARM Evaluation System (an ARM1 at
6.67 MHz with 2 or 4 MB of its own memory, running the Executive 1.00 ROM of
14 August 1986); and `tube-32016`, the Acorn 32016 Second Processor (an
NS32016 at 6 MHz with an NS32081 floating-point unit, 128 KB to 1 MB of
dynamic RAM with its refresh modelled, and the Pandora ROM, V2.00 by default;
`clock=8` or `10` for the rarer builds and upgrades); and `tube-acw-32016`, the
Cambridge Workstation's Large 32016 Second Processor (the same chips at 10 MHz
with one wait state, 512 KB to 4 MB, a different decoder; `32016-coprocessor.md`,
"The Cambridge Workstation's board").
The first two are one class constructed with different board
timing (see Board timing, below) and firmware. The third is a separate plugin,
`src/extensions/acorn-aes-coprocessor/`, contributed by James Sargent from
his AESulator project (#313); its own README describes the ARM1 core, the
board and its tests. The fourth is `src/extensions/acorn-32016-coprocessor/`,
a core written from measurements of a real board (`32016-coprocessor.md`;
the design and evidence are `discussion/ns32016-coprocessor-design.md`).

```
beebium-model-b start --tube-65c02  ...      # 6502 Second Processor, 3 MHz
beebium-model-b start --tube-65c102 ...      # 65C102 Co-processor, 4 MHz
beebium-model-b start --tube-aes    ...      # ARM Evaluation System, 4 MB
beebium-model-b start --tube-aes ram=2 abort=strict ...   # 2 MB, aborts on unmapped access
beebium-model-b-plus start --tube-32016 ...  # 32016 Second Processor, 6 MHz, 1 MB, Pandora V2.00
beebium-model-b-plus start --tube-32016 ram=512 rom=acorn-pandora_1_00.rom   # 512 KB, Pandora V1.00
beebium-model-b-plus start --tube-acw-32016 ...  # Cambridge Workstation 32016, 10 MHz, 4 MB
beebium-model-b start --tube-65c02 rom=/path/to/client.rom   # alternative client ROM
```

The Tube socket accepts one coprocessor; giving more than one of these flags
is refused.

Two system presets fit the AES: `model-b-disc-aes-copro` on a Model B with
ADFS 1.30 as the default filing system (the AES system discs are ADFS) and
the 1770 DFS beside it, and `master-128-aes-copro` on a Master 128's external Tube,
where the AES's own box was cabled (not the internal one). One fits the
32016: `model-b-plus-32016-copro`, a Model B+ 64K with its integral DFS, the
host Acorn sold the board with in the Cambridge Co-Processor.

How a user gets going with any of them, preset by preset, is
`coprocessors-getting-started.md`.

A coprocessor is not special to `start`: it is an extension, and every
subcommand that runs the machine builds it through the one shared
`assemble_machine` and drives it through the one shared `step_emulation` (see
`docs/emulation-thread-ownership.md`). So `capture-screenshot` on a Tube preset
runs the coprocessor and captures its banner, exactly as `start` would boot it
-- there is no second, extension-less machine assembly for any subcommand to
diverge into.


## Hardware Reference

### Register map

The Tube ULA exposes 8 bytes of I/O space to each processor. On the host
side these appear at `&FEE0-&FEE7` (Sheila), mirrored across `&FEE0-&FEFF`
because only A0-A2 are decoded; on the coprocessor side at `&FEF8-&FEFF`.

| Offset | Host read          | Host write         | Coprocessor read     | Coprocessor write  |
|--------|--------------------|--------------------|----------------------|--------------------|
| 0      | R1STAT + flags     | Control flags (S)  | R1STAT + flags       | --                 |
| 1      | R1DATA (24B FIFO)  | R1DATA (1B latch)  | R1DATA (1B read)     | R1DATA (24B FIFO)  |
| 2      | R2STAT             | --                 | R2STAT               | --                 |
| 3      | R2DATA (1B read)   | R2DATA (1B write)  | R2DATA (1B read)     | R2DATA (1B write)  |
| 4      | R3STAT             | --                 | R3STAT               | --                 |
| 5      | R3DATA (2B FIFO)   | R3DATA (2B FIFO)   | R3DATA (2B FIFO)     | R3DATA (2B FIFO)   |
| 6      | R4STAT             | --                 | R4STAT               | --                 |
| 7      | R4DATA (1B read)   | R4DATA (1B write)  | R4DATA (1B read)     | R4DATA (1B write)  |

Register 1 is asymmetric: the coprocessor-to-host direction is a 24-byte
FIFO sized for the longest VDU command (OSWRCH), the host-to-coprocessor
direction a single-byte latch used for events and escape.

**Register 1** carries OSWRCH one way and events/escape the other.
**Register 2** carries the OS call protocol (OSRDCH, OSCLI, OSBYTE, OSWORD,
OSBPUT, OSBGET, OSFIND, OSARGS, OSFILE, OSGBPB): the coprocessor writes a
command byte, then the two sides exchange parameters. **Register 3** is the
bulk NMI-driven transfer channel, a 2-byte FIFO each way, in one- or
two-byte mode according to the V flag. **Register 4** is the transfer control
channel: the host writes a transfer type to interrupt the coprocessor, and
error strings pass through it.

### Status registers

Bit 7 of each status register is "data available" to the reader, bit 6 is
"not full" for the writer. Bits 0-5 of the R1 status register are the
control flags P V M J I Q; bits 0-5 of the R2, R3 and R4 status registers
read as 1 (Application Note 004, note 11). On the coprocessor side the R3
status register's bit 7 is N, "register 3 action required", the same
condition that raises PNMI, rather than plain FIFO occupancy.

In two-byte mode (V=1) the R3 flags are sticky: data available is asserted
only when two bytes are present and stays asserted until both are removed;
not full is asserted only when both are gone and stays asserted until both
are entered.

Reading an empty FIFO (R1 coprocessor-to-host, R3 either way) returns the
last byte the other side drove onto its data bus, whatever the address it
wrote to. R2 and R4 are latches and return their contents.

### Control flags

Written via host offset 0. Bit 7 (S) selects set or clear: with S=1 the
other bits are ORed into the control register, with S=0 they are cleared.

| Bit | Flag | Meaning                                        |
|-----|------|------------------------------------------------|
| 0   | Q    | Enable HIRQ from Register 4                    |
| 1   | I    | Enable PIRQ from Register 1                    |
| 2   | J    | Enable PIRQ from Register 4                    |
| 3   | M    | Enable PNMI from Register 3                    |
| 4   | V    | Two-byte operation of Register 3               |
| 5   | P    | Activate PRST (coprocessor reset)              |
| 6   | T    | Clear all Tube registers                       |
| 7   | S    | Set (1) or clear (0) the indicated flags       |

### Interrupts

Three outputs, active low on the chip and active high in the model:

- **HIRQ** to the host: Q=1 and R4 has coprocessor-to-host data.
- **PIRQ** to the coprocessor: (I=1 and R1 has host-to-coprocessor data)
  or (J=1 and R4 has host-to-coprocessor data).
- **PNMI** to the coprocessor: M=1 and the R3 condition, which in one-byte
  mode is "host-to-coprocessor R3 has 1+ bytes or coprocessor-to-host R3 is
  empty", in two-byte mode "has 2 bytes or is empty", with the sticky
  behaviour above. The ULA's DRQ pin is the same condition ungated by M;
  Beebium does not model DRQ or DACK.

Interrupts clear by removing the cause.

### Reset

HRST clears all control flags, purges every register, and asserts PRST.
Register 3 coprocessor-to-host is left holding one valid byte so that PNMI
does not fire immediately. That byte is not insignificant. If the register
holds data at the reset, the oldest byte is kept and the rest dropped; if it
is empty, it takes the last byte the coprocessor put on the Tube through any
register, its data bus latch, which the reset leaves alone (#329, measured by
James Sargent on a real ARM Evaluation System with a Master 128 host: `&33`
with one byte waiting; `&44` with `&44` then `&55` waiting, and the register
empty after it; `&88` and `&0D` with the register drained, those being the
last bytes the coprocessor wrote to register 2, OSBYTE's A and the CR ending
`*CODE 0`, where the last register 3 byte was `&BB`). Only a freshly
constructed ULA reads `&00` there; the real latch's power-on contents are
indeterminate. The T flag performs the same purge but preserves P, V, M, J,
I and Q. The host's reset line propagates
through the cable: `TubeSocket::reset()` resets the ULA and the installed
coprocessor, and the coprocessor discards its time base so that the next
`run_until` establishes a fresh origin (a hard host reset zeroes the host
cycle count).

### Writes to a full register

The Tube ULA has no way to stall the host: the host connector carries no
ready, wait or clock line from the ULA, and a cycle-exact re-implementation
(hoglet's ReTuLaReMake), a real Ferranti part, and b2/B-Em/MAME all complete
every write in its own cycle. A write to a register that is already full is
either ignored or overwrites, per hoglet's measurements
(see `docs/discussion/tube-ula-full-register-writes.md`):

| Register | Depth | Write when full |
|----------|-------|-----------------|
| HP1 (host->coprocessor, R1) | 1 | overwrites |
| PH1 (coprocessor->host, R1) | 24 | ignored |
| HP2 / PH2 | 1 / 1 | overwrites / overwrites |
| HP3 (R3) | 2 | ignored |
| PH3 (R3) | 2 | ignored |
| HP4 / PH4 | 1 / 1 | overwrites / overwrites |

R3's FIFO depth is always two; the V flag changes only the status flags, not
the depth. Reads never block either: a read of an empty register returns the
opposite side's data bus latch.

Two known simplifications and differences: the empty-read value is the bus
latch, where a real Ferranti part returns fixed-looking values (0xE4 from the
coprocessor side, 0x96/0x94 from the host side, and more complex cases in the
later measurements) -- a follow-up may model these. And Beebium models the
Ferranti ULA; an AMI part (Master Turbo) shows its own deviations (one PH3 line
in the R3 test, an unexpected HP1 value, PH1's hdav staying set after the last
byte is read), recorded here as differences, not selected by any switch.

### Software protocol and transfer types

OSWRCH goes through R1 and the other OS calls through R2, both polled.
Block transfers are set up through R4 and carried through R3:

| Type | Direction | Method   | Notes                                          |
|------|-----------|----------|------------------------------------------------|
| 0    | P to H    | NMI      | Single-byte, 24 us/byte                        |
| 1    | H to P    | NMI      | Single-byte, 24 us/byte                        |
| 2    | P to H    | NMI      | Double-byte, 26 us/pair                        |
| 3    | H to P    | NMI      | Double-byte, 26 us/pair                        |
| 4    | --        | Execute  | Start execution at given address               |
| 5    | --        | Release  | Filing system releases Tube                    |
| 6    | P to H    | Polling  | 256-byte block, 10 us/byte, no NMI             |
| 7    | H to P    | Polling  | 256-byte block, 10 us/byte, no NMI             |

Types 0 to 3 are open-loop: the host touches R3 at the stated rate and
expects the coprocessor's NMI handler to have run between touches. That is
the timing the skew bound below is sized against.

The host side of the protocol, the Tube host code, lives in the filing
system ROM (DFS, DNFS, ANFS): the host needs one of those to use a
coprocessor.

### The 6502 second processor's boot mode

The 6502 second processor carries a 4 KB EPROM (a 2732, IC3) mapped at
`&F000-&FFFF` during boot mode. A flip-flop set at reset enables the ROM for
reads while writes pass through to the underlying RAM, so the boot code copies
itself to RAM by reading each byte and writing it back. The first access to any
Tube register address (`&FEF8-&FEFF`) clears the flip-flop, unmapping the ROM
for good until the next reset. The Tube registers punch through the RAM in both
modes. `CoprocessorMemoryMap` models exactly this: 64 KB RAM, a 4 KB ROM overlay
read-only during boot mode, cleared by the first Tube-window access.

The whole 4 KB device is modelled and shipped, not just the code half. Acorn's
own client firmware occupies only the upper 2 KB (`&F800-&FFFF`) and leaves the
lower half unprogrammed (`&FF`), but the lower half is genuine ROM address
space -- John Kortink's ReCo6502 client, for one, executes from it -- so a client
ROM image is the full 4096-byte device contents. There is no half-size or
padded-dump acceptance: a 2 KB file (the upper-half-only image other emulators
ship) is a fragment and is rejected.

Boot-mode decode: the model answers ROM only at `&F000-&FFFF`, as MAME's
`tube_6502` does. The service manual describes the boot latch as disabling CAS
on every read while set, which would mirror the 2732 across the whole address
space in boot mode; whether the hardware decodes that broadly is unverified
pending the schematic's chip-select logic, so the model does not assume it.

### Pinout

The ULA's 40 pins, from the period test vectors replayed in
`tests/test_tube_ula_vectors.cpp`: GND1, VCC1-3, GND2; host side HD0-7,
HA0-2, HRW, HCS, HPHI, HRST; coprocessor side PD0-7, PA0-2, PCS, PNRD,
PNWD, DACK; outputs PIRQ, PRST, DRQ, HIRQ, PNMI.


## Architecture

### Components

```
Machine<Hardware>                          (host, owns the clock)
  |
  +-- TubeSocket                            (&FEE0-&FEFF, HIRQ into the IRQ aggregator)
        |-- TubeHostBackend*   ---------->  TubeUla   (owned by the extension)
        |-- Coprocessor*       ---------->  CoprocessorRunner
        |                                     |-- CoprocessorClock   (ticks, exact)
        |                                     |-- CoprocessorCpu     (65C02, M6502 library)
        |                                     |-- CoprocessorMemoryMap (64 KB + 4 KB boot ROM @ F000-FFFF)
        |                                     `-- TubeCoprocessorBackend& -> the same TubeUla
        `-- host_time, coprocessor_time, MAX_COPROCESSOR_SKEW

ServerMain
  |-- finds the one CoprocessorExtension among the loaded extensions
  |-- DebuggerControlServiceImpl(HostDebugTarget(machine))        -> DebuggerControl
  `-- DebuggerControlServiceImpl(*ext->debug_target())             -> CoprocessorDebuggerControl
```

| Component | Header | Role |
|---|---|---|
| `TubeSocket` | `beebium/tube/TubeSocket.hpp` | The connector on the host board. Memory-mapped device at `&FEE0`, IRQ source, holder of the installed backend and coprocessor, keeper of host time and the skew bound. |
| `TubeHostBackend` | `beebium/tube/TubeHostBackend.hpp` | The host-facing bridge interface: `host_read/peek/write`, `hirq`, `inspection`, `reset`. An extension installs its bridge as this. |
| `TubeCoprocessorBackend` | `beebium/tube/TubeCoprocessorBackend.hpp` | The coprocessor-facing bridge interface: `coprocessor_read/peek/write`, `pirq`, `pnmi_level`, `reset`. |
| `TubeInspection` | `beebium/tube/TubeInspection.hpp` | Read-only diagnostics a bridge may offer: control flags, both sides' peeks, interrupt lines, transfer counters, the protocol trace. `GetTubeState` reads it. Also holds the flag constants and the counter and trace types. |
| `TubeUla` | `beebium/tube/TubeUla.hpp` | The Ferranti ULA model: implements all three interfaces above. Verified against the period test vectors. |
| `Coprocessor` | `beebium/tube/Coprocessor.hpp` | The execution contract: `run_until(host_cycle)`, `pause`, `resume`, `is_paused`, `reset`, `board_timing`. |
| `CoprocessorClock` | `beebium/tube/CoprocessorClock.hpp` | Exact conversion of host cycles to coprocessor crystal ticks for a `ClockRatio` (BoardTiming.ticks_per_host_cycle), carrying the remainder, with no origin until the first call. |
| `CoprocessorRunner` | `beebium/tube/CoprocessorRunner.hpp` | The 6502-family coprocessor: implements `Coprocessor` and `CpuDebugTarget`; owns the CPU, memory map and clock; breakpoints and watchpoints. |
| `CoprocessorCpu`, `CoprocessorMemoryMap` | `beebium/tube/` | The 65C02 core wrapper (cycle-stepped `M6502`, with page-cross dummy reads routed through `peek` so they cannot consume Tube data) and the memory map. |
| `CoprocessorExtension` | `beebium/extension/CoprocessorExtension.hpp` | The extension contract: `coprocessor()`, `tube_backend()`, `debug_target()`, and the identity it reports, `cpu_name()` and `clock_hz()`. |
| `CpuDebugTarget`, `CpuDescriptor` | `beebium/extension/` | The family-agnostic debugger contract and the description of a CPU it serves. |
| `SecondProcessor65C02Extension` | `src/extensions/acorn-65c02-coprocessor/` | The shipped coprocessor; both plugins construct it. |

### Time

The unit of time in the contract is the host cycle, the host's cumulative
2 MHz count. A 6502-family coprocessor owns a `BoardTiming` and converts host
cycles to the board's crystal ticks with `CoprocessorClock`: the ticks due at
host time `t` since the origin are exactly `floor((t - t0) * num / den)`, with
the remainder carried so nothing drifts. The origin is set by the first
`run_until`, which `TubeSocket::install_coprocessor` calls at once, so a
coprocessor starts at the host time it is installed and never runs a catch-up
burst. `reset()` discards the origin.

### Board timing

The board's clock is counted in crystal ticks, not CPU cycles, because two
board effects make a CPU cycle no longer one fixed length (issue #70; see
`docs/discussion/tube-coprocessor-board-timing.md`):

- **DRAM refresh** steals one cycle at the next opcode fetch (SYNC) every
  `refresh_period_ticks`, so the runner holds the CPU for one cycle, executing
  nothing, and reloads the timer. On the 3 MHz wedge that is one cycle in about
  44 -- about 2.2%, a little under 1/44 because the timer reloads only after the
  wait for SYNC; on the 65C102 one in 64.
- **The write-cycle stretch** (3 MHz wedge only): a write cycle holds PHI1 high
  for one extra 12 MHz period for RAM timing, so a write cycle is 5 crystal
  ticks where a read is 4. The runner charges the cycle's tick cost by its R/W
  after the fact.

`BoardTiming` (`beebium/tube/Coprocessor.hpp`) carries the numbers a plugin
declares: `ticks_per_host_cycle` (the exact rational: 6/1 on the wedge, 2/1 on
the 65C102), `read_cycle_ticks` / `write_cycle_ticks` (4/5 wedge; 1/1 65C102),
`refresh_period_ticks` (176 wedge; 64 65C102; 0 = no refresh), and
`refresh_hold_cycles` (1). Together these give the measured effective rates --
about 2.92 MHz for a load-heavy loop and 2.70 MHz for a store-heavy one on the
wedge, 3.94 MHz on the 65C102 -- rather than the exact 3.000 / 4.000 MHz a bare
ratio would give. `cycle_count()` stays "CPU cycles executed": a refresh hold
executes none. Known simplifications: the 256K Turbo board's refresh is
unmeasured, so its `refresh_period_ticks` is 0 (unmodelled); and the Tube
collision stall (host and parasite selecting the Tube in the same cycle) is not
modelled, being far below measurability for compute-bound code.

### The skew contract

Host time `H` is the current cycle; coprocessor time `C` is the host time
the coprocessor has been run to. `C <= H` always.

1. Immediately before any host read or write of a Tube register, `C == H`.
   The ULA then presents exactly the state of that bus cycle.
2. At every other host cycle, `H - C <= TubeSocket::MAX_COPROCESSOR_SKEW`,
   which is 8 host cycles, 4 us. The only observable consequence is
   interrupt latency of at most that, in either direction.
3. Reset and pause keep the bound: reset re-establishes the origin, and a
   paused coprocessor's time still advances (cycles in a paused interval are
   lost, not deferred, as a stopped processor's would be).

The value is sized against the type 0 to 3 transfers, which give the
coprocessor's NMI handler about 24 us between host touches of R3; 4 us of
latency leaves it well over half of that.

### Execution

`Machine::step()` begins every cycle, on every path, with
`tube_socket.host_cycle(cycle_count)`. That stores `H` and runs the
coprocessor to `H` only when it has fallen `MAX_COPROCESSOR_SKEW` behind, so
the coprocessor executes in batches. `TubeSocket::read()` and `write()` run
it to `H` before touching the ULA, which is what makes accesses exact.
The coprocessor's clock runs continuously whatever the host bus is doing:
during 1MHz bus stretches and on normal cycles alike. (The ULA never stalls
the host, so there is no Tube stretch path to keep in step.)

Whenever the host stops, at the end of a `run()` chunk, on a breakpoint or
watchpoint hit, or after a debugger single step (`CpuDebugTarget::finish_step`),
the coprocessor is run to `H`, so a stopped machine shows both processors
at the same time. `Machine::pause()` is called from an RPC thread, so it
syncs only when the emulation loop is not running; a running loop owns the
coprocessor and syncs on the exit that the pause causes.

Within `run_until` the 65C02 runner ticks its cycle-stepped core once per
due cycle. An instruction-level core that executes a whole batch per call
is designed but not built (`tube-coprocessor-contract.md`, Step 3b); it is
the basis for the heavier CPU families.

The host's IRQ aggregator polls the socket's `hirq()` every cycle and sees
ULA state as of `C`. The coprocessor samples PIRQ and PNMI as it runs. The
runner tracks NMI-handler entry and exit so that a second PNMI edge cannot
nest an NMI inside the handler.

### The debugger

One `DebuggerControlServiceImpl` serves any `CpuDebugTarget`. The host's
is `HostDebugTarget`, an adapter over `Machine`; the coprocessor's is the
runner itself. The server registers the first as `DebuggerControl` and the
second as `CoprocessorDebuggerControl`; the two gRPC services have identical
RPCs. A `CpuDescriptor` names the family, address width, endianness, the
registers with widths and roles (program counter, stack pointer, flags with
their bit names) and the interrupt signals; `GetCpuState` and `SetCpuState`
carry registers by name. All addresses in the debug path are 32-bit and are
bounded by the descriptor's `address_bits`. Cross-processor stops are wired
server-side: a host breakpoint with `stop_counterpart` pauses the
coprocessor through `Coprocessor::pause()`, a coprocessor breakpoint pauses
the host. Cross-processor runs are too: the host's `Run` with
`run_counterpart` runs the coprocessor, through its debugger so its event
stream reports the run, before the host can advance a cycle, so the two
start together in one operation (#228). With the host already running it
runs a stopped coprocessor alone, and fails as already running only when
both run. It is refused when no coprocessor with a debugger is attached, and
on `CoprocessorDebuggerControl`, whose processor has no counterpart to run.

The coprocessor runs on the host's emulation thread and advances only while
the host runs, so `CoprocessorDebuggerControl.Run` with the host stopped would
wait forever: it is refused, with an error saying the host is stopped and
naming `TubeSystem.run()` (#204). `TubeSystem.run()` is one host `Run` with
`run_counterpart`, so a short host run cannot stop the host between the two
resumes and leave the coprocessor's `Run` refused.
Stepping needs no running host: `StepInstruction` executes one whole
coprocessor instruction whatever breakpoints it carries, as on the host. The
clients' run-state tables have a coprocessor table to match.

Clients render from the descriptor. In Python, `bbc.connect_coprocessor()`
returns a client whose debugger calls go to the coprocessor;
`cpu.registers` is an ordered mapping with attribute access, `cpu.signals`
the interrupt lines, `cpu.descriptor` the description. TypeScript mirrors
this. The macOS app uses the host debugger only.

The Tube protocol trace, a ring of the most recent register data events read
through `GetTubeState`, records every register by default; `SetTubeTraceConfig`
mutes chosen register/direction pairs -- a muted pair still advances the
transfer counters, only the ring stops recording it -- so the busy register 1
P-to-H OSWRCH stream need not crowd the register 2-4 handshake out of the ring
(#250).

### Plugins and firmware

Each coprocessor is a plugin in `<exe-dir>/extensions/<name>/`, holding the
shared library, `manifest.json` and a `roms/` directory. The manifest's
`roms` array declares each firmware image with a key, filename, size and
description; the loader checks every declared image is present and valid
before loading the library, and `describe-extension` lists them. The
extension's `rom` parameter defaults to the shipped image, declared
`"bundled": "rom"`, and the server resolves that name to the file beside the
manifest, so the extension reads whatever path `rom` holds -- the shipped
image or a user-supplied one. The shared `roms/` directory holds host ROMs only.

The plugin links `beebium_core` and the 6502 library into its shared object
with hidden visibility, so its private copies of the ULA and runner never
interpose on the server's own. The server reaches it only through the
exported interfaces; it has no compiled-in knowledge of any coprocessor.
Because the plugin carries its own copy of the core, a change to shared core
code such as the ULA is reflected under a coprocessor only once the plugin is
rebuilt, not the server alone.

### Fidelity notes

- Page-cross dummy reads on the 65C02 are routed through `peek`, so a
  fixup-cycle read landing on `&FEF8-&FEFF` cannot consume a byte. This
  was the Chuckie Egg 2023 hang; `tests/test_tube_ce2023_trace.cpp` guards
  it.
- The ULA's status semantics, bus latch behaviour, sticky R3 flags and
  reset dummy byte are pinned by the period test vectors.
- The coprocessor never freezes while the host is stretched by a 1MHz
  device; that was a defect of the earlier per-cycle model.


## Tests

| Test | What it proves |
|---|---|
| `test_tube_ula_vectors` | The ULA against the period pin-level vectors, 116 assertions. Fixed oracle; do not edit. |
| `test_tube_ula`, `test_tube_socket`, `test_tube_inspection` | ULA register semantics; socket dispatch; identical `GetTubeState` through an installed backend and the socket's own ULA. |
| `test_coprocessor_clock`, `test_coprocessor_runner`, `test_coprocessor_cpu`, `test_coprocessor_memory_map`, `test_coprocessor_extension`, `test_coprocessor_debug_target` | Exact ratio conversion; the runner's `run_until`, pause and reset semantics; the CPU wrapper and memory map; the extension install path, cross-processor stop and `run_counterpart`; the debugger driven through the interface. |
| `test_coprocessor_skew` | The skew contract across a full boot and the CE2023 load; that batching happens; interrupt latency within the bound; pause and single-step sync; exact ratio from an arbitrary install time. |
| `test_boot_tube`, `test_coprocessor_boot` | Both coprocessors boot to their banners and the BASIC prompt; the 65C102 runs exactly twice the host's cycles. |
| `test_tube_ce2023_trace` | Chuckie Egg 2023 loads. |
| `test_stub_cpu_family` | A made-up CPU family, including a 24-bit one, is fully served by the debugger with no server code naming it. |
| `test_extension_rom`, `test_plugin_loader` | Manifest ROM declarations, resolution beside the manifest, exact-size (4 KB device) acceptance and wrong-size rejection, load-time presence/size checks. |
| `integration_tests/wfsinit`, `tube-save`, `l3fs` | Scenario suites through the Python client: ADFS and SCSI over the Tube on both coprocessors, DFS save without byte doubling, a Level 3 file server over Econet. Run in CI. |


## References

- `docs/tube-coprocessor-contract.md`: the contract, its rationale, and the
  step-by-step record of how it was built.
- `docs/coprocessor-extension-guide.md`: adding a coprocessor.
- `docs/tube-architecture-evolution.md`: the dual-process, multi-threaded
  and lockstep designs that preceded this one, and what was learned.
- `docs/discussion/cross-emulator-tube-analysis.md`: how PiTubeDirect,
  jsbeeb, B-Em and B2 do it.
- `docs/discussion/debugger-requirements.md`: debugger requirements for
  coupled host and coprocessor systems.
- Acorn Tube Application Note 004 (`docs/datasheets/Tube_Application_Note_004.pdf`).
- Acorn 6502 Tube Client v1.10 annotated disassembly:
  https://acornaeology.uk/acorn-6502-tube-client/1.10.html
