# The BBC Master 128

The BBC Master 128 as Beebium builds it: the `beebium-master-128` server, model id
`master-128`, hardware policy `Master128Hardware`
(`src/core/include/beebium/Master128Hardware.hpp`). It covers:

- the memory, the paging registers ROMSEL and ACCCON, and the rules by which an access
  reaches main RAM, LYNNE, HAZEL or ANDY;
- the SHEILA map, the 1 MHz map and the stale data bus;
- the MC146818 clock on the System VIA, its CMOS seed and the battery-backed unit;
- the keyboard and its keypad;
- the 1770 and its latch;
- the two Tubes, the 1 MHz and cartridge buses, the cartridge slots and the modem connector;
- the presets, the debugger vocabulary and the tests;
- what is simplified and what is still to be measured.

The tracking issue is #189. The research behind every decision is
`docs/discussion/master-128-research.md` (cited below as "research"), whose section 4 holds
the decisions and section 5 the measurements still to make on a real Master. The round's
plan is `docs/plans/master-128-round-1.md`.

## What is modelled and what is not

Modelled:

- The 65SC12 instruction set through the `Cmos65C02` CPU policy
  (`M6502_cmos6502_config`: the CMOS instructions without Rockwell's bit instructions).
- 128K of RAM: 32K main, LYNNE, HAZEL, ANDY and sideways RAM banks 4-7.
- The MOS 3.20 ROM as its eight 16K parts, the MOS half and banks 9-15; MOS 3.50 as a preset.
- ROMSEL and ACCCON, both readable, with X, E (the SYNC rule), Y, D, TST, IRR, ITU and IFJ.
- The stale data bus on unmapped SHEILA and empty sideways banks.
- The MC146818 on the System VIA in the datasheet's Motorola-mode protocol, kept in
  `nvram/master-128-cmos.bin`.
- The 13-column keyboard with the keypad.
- The 1770 with the Master's latch.
- Econet's INTOFF and INTON at &FE38 and &FE3C, and its station number in CMOS byte 0.
- The ADC at &FE18.
- The external and internal Tubes.
- FRED and JIM routed by IFJ.
- Two cartridge slots, filled by cartridge extensions.
- The modem connector's select.
- LK18 and LK19.

Not modelled, or simplified:

- The clock's IRQ output reaches the CPU only through link LK4, unmade as shipped, so it is
  not wired.
- One coprocessor at a time, on either Tube.
- Nothing decodes FRED or JIM on the cartridge bus yet, and nothing is fitted to the modem
  connector.
- A cartridge is fitted at launch and changed with a relaunch.
- The Master Compact, Turbo, 512 and ET are not separate models. The internal Tube with the
  65C102 plugin is a Master Turbo in all but name.

## Memory

| Address | What answers |
|---|---|
| &0000-&7FFF | 32K main RAM; LYNNE (20K) over &3000-&7FFF by X and E, below |
| &8000-&BFFF | the sideways bank ROMSEL selects; ANDY (4K) over &8000-&8FFF while ROMSEL bit 7 is set |
| &C000-&FFFF | the MOS ROM; HAZEL (8K) over &C000-&DFFF while ACCCON Y is set; I/O at &FC00-&FEFF |

The sideways banks (`Master128Hardware::slot_topology`):

| Banks | What they are |
|---|---|
| 0, 1 | the rear cartridge slot: empty unless a cartridge fills them |
| 2, 3 | the front cartridge slot: the same |
| 4-7 | sideways RAM; with LK18 East (4, 5) or LK19 East (6, 7) the halves of a 32K ROM in IC41 or IC37, filled with `--sideways` |
| 8 | the IC27 ROM socket, empty by default |
| 9-15 | the MegaROM (the 1 Mbit ROM in IC24, whose other half is the MOS), ROM only and never empty: DFS 2.24, ViewSheet B1.0, Edit 1.00, BASIC IV, ADFS 1.50, View B3.0, Terminal 1.20 (the MOS 3.20 set; `MOS_ROM_SETS` holds 3.50's too, and the banks follow the MOS, see [Presets](#presets); `DEFAULT_LANGUAGE_SLOT` 12) |

`docs/sideways-slots.md` has the topology in the terms the other models use.

### ROMSEL (&FE30-&FE33)

Bits 0-3 select the bank and bit 7 pages ANDY. The register is readable: those five bits
read back as written, and bits 4-6 are not kept and read 0 (measured on a real Master,
`tools/hardware-trials/master-bus/results/`; research section 5 item 2).

### ACCCON (&FE34-&FE37)

All eight bits are stored and read back:

| Bit | Name | Set |
|---|---|---|
| 7 | IRR | holds the IRQ line low, as a level, until cleared |
| 6 | TST | reads of &FC00-&FFFF return the MOS ROM instead of the I/O (the emulators' consensus; unmeasured, section 5 item 10); writes still reach the I/O |
| 5 | IFJ | &FC00-&FDFF is the cartridge bus at 2 MHz, not the external 1 MHz bus |
| 4 | ITU | &FEE0-&FEFF and the host Tube IRQ go to the internal Tube |
| 3 | Y | HAZEL over &C000-&DFFF |
| 2 | X | every access to &3000-&7FFF reaches LYNNE |
| 1 | E | an instruction fetched from &C000-&DFFF reaches LYNNE at &3000-&7FFF |
| 0 | D | the display shows LYNNE |

Break and power-on clear ROMSEL and ACCCON.

### The shadow rule

`Master128Hardware::lynne_selected`. With X set, every access to &3000-&7FFF reaches
LYNNE. With X clear and E set, the access reaches LYNNE when the instruction making it was
fetched from &C000-&DFFF. The I/O controller's view of SYNC is a flag latched at each
opcode fetch (`note_opcode_fetch`, reported by `CpuBinding` before the fetch is made),
which holds for the instruction's operand and data accesses and for an interrupt entry.
An opcode fetch is never redirected, since the flag it sets is true only for addresses
outside &3000-&7FFF.

X wins over E, so with X set and E clear the VDU driver's own writes land in LYNNE (the
Planet Nubium corner, research section 1.1). Y suppresses E (`Y_SUPPRESSES_E`): with Y set,
an instruction fetched from HAZEL reaches main RAM at &3000-&7FFF unless X is set, as B2,
beebjit and jsbeeb have it, though Acorn describes E without Y (measured on a real Master,
`tools/hardware-trials/master-bus/results/`; section 5 item 1).

An access made without an instruction behind it, a debugger's or a client's
(`read`, `write`, `peek`), sees LYNNE by X alone. `read_with_pc` and `write_with_pc` make
the access as code at a given PC would.

### The display

With D clear the CRTC reads main RAM. With D set it reads the second 64K bank throughout:
LYNNE at &3000-&7FFF, and below &3000 ANDY (&0000-&0FFF) and HAZEL (&1000-&2FFF), as
beebjit has it against a hardware-verified test (`peek_video`; section 5 item 9). There is
no Mode 7 alias at &3C00: teletext addresses are &7C00-&7FFF, as on every model.

## SHEILA

| Address | Device |
|---|---|
| &FE00-&FE07 | CRTC; the address register (even addresses) is write only, a read is the stale bus |
| &FE08-&FE0F | ACIA |
| &FE10-&FE17 | Serial ULA |
| &FE18-&FE1F | uPD7002 ADC (registers mirrored every four) |
| &FE20-&FE23 | Video ULA (decodes four bytes; no INTON): write only, a read is the stale bus |
| &FE24-&FE27 | 1770 drive control latch: write only, a read is the stale bus |
| &FE28-&FE2B | 1770 registers |
| &FE2C-&FE2F | undecoded: the stale bus |
| &FE30-&FE33 | ROMSEL |
| &FE34-&FE37 | ACCCON |
| &FE38-&FE3B | Econet INTOFF: any access; a read is the stale bus |
| &FE3C-&FE3F | Econet INTON: any access; a read is the stale bus |
| &FE40-&FE5F | System VIA |
| &FE60-&FE7F | User VIA |
| &FE80-&FE9F | the modem connector's select (nMODEM): nothing fitted, the stale bus, A0-A3 mirroring |
| &FEA0-&FEBF | Econet ADLC (the stale bus with no Econet fitted) |
| &FEC0-&FEDF | unmapped: the stale bus |
| &FEE0-&FEFF | the Tube ITU selects; with nothing fitted, &FF on the external Tube and the stale bus on the internal one (measured, #322) |

### The 1 MHz map

Every machine shares one rule for which accesses wait for the 1 MHz clock
(`BusStretching.hpp` `is_1mhz_access`, applied by `CpuBinding::is_1mhz_access_for`): only
pages &FC-&FE can be on the 1 MHz bus, and within them a policy states just what differs,
which SHEILA registers are 1 MHz devices and whether FRED and JIM are on the 1 MHz bus now.
The Master states those two things (`sheila_is_1mhz`, `fred_jim_on_1mhz_bus`), as
`docs/clock-architecture.md` describes.
Accesses to &FE00-&FE1F, &FE28-&FE2B and &FE40-&FE9F, and to FRED and JIM while IFJ is
clear, wait for the 1 MHz clock, at the Model B's cost in cycles. This is beebjit's and B2's
table, and a real Master agrees at every address it was timed at, the 1770's registers among
them (measured on a real Master, `tools/hardware-trials/master-bus/results/`). The
Master holds RDY with Phi2 constant where the B stretches the clock; the cost in cycles is
the same, so Beebium's stretching stands for it.

### The stale data bus

A read of an unmapped SHEILA address, the 1770 latch, the empty internal Tube socket, an
empty ADLC, or an empty sideways bank returns the byte the video system last fetched
(`stale_bus()`): &20 across a Mode 7 screen of spaces, &00 in a cleared Mode 0. The empty
external Tube is the exception: its connector's data lines are buffered and read high, so
&FEE0-&FEFF with ITU clear return &FF (`EMPTY_EXTERNAL_TUBE_READ`). Both were measured on
real Masters with the Tube probe trial disc (#322, `tools/hardware-trials/tube-probe`):
&FEC0 and the internal socket follow the screen, the external Tube reads &FF every time. `VideoBinding` reports every character
fetch to the policy (`note_video_fetch`), whether or not the picture is rendered. ANFS's
ADLC probe and read-invert-write RAM detection depend on it (research section 1.2).

### Interrupt timing

A VIA's interrupt reaches the CPU one 2 MHz cycle after the VIA raises it, on the Master as
on every other machine: `Machine::IRQ_INPUT_DELAY_CYCLES` is one for all of them, and
`Machine::delayed_irq` passes the IRQ level through one cycle of the CPU's clock before the
CPU samples it (`docs/clock-architecture.md`, "Interrupt timing"). Entry itself takes seven
cycles. A real Master measured this first (the bus trial disc's test 4,
`tools/hardware-trials/master-bus/results/`, #303); the Model B was thought to differ until
#327, when Tom Walker's real Model B measurement showed the same delay there, and the
Master-only constant was removed. The Master's reads rule out the eighth cycle of entry that
research section 1.2 reported, and a two-cycle delay. They cannot say whether the VIAs raise
IRQ later or the CPU samples it later; the delay applies to every IRQ source, the Tube's and
the ADLC's included. NMI is not delayed: nothing has measured it.

## The clock and the CMOS RAM

An MC146818 (`Mc146818Rtc`) hangs off the System VIA (`MasterSystemViaPeripheral`):

- port A is its multiplexed address and data bus;
- PB6 is chip enable and PB7 address strobe;
- addressable latch bit 1 is R/W (high to read) and bit 2 the data strobe.

The bus is the datasheet's Motorola mode:

- the address latches on AS falling with CE high;
- a read drives port A while DS is high with R/W high, the register read once as DS rises;
- a write latches port A as DS falls with R/W low.

CE gates both strobes. The New Advanced User Guide's `cmosaccess` routine (19.6) is the test
sequence. The clock runs on host time plus a saved offset; `--rtc` (the keys of
`--integra-rtc`: `clock=emulated`, `time=`, `offset=`) gives an emulated clock for tests.
The chip's RESET pin is on the system reset, so power-on and Break clear PIE, AIE, UIE,
SQWE and the flags and leave the time and the RAM.

### The seed

`master_128_cmos_seed::welcome_guide` (`Master128CmosSeed.hpp`): the configuration Acorn's
Welcome Guide tells a new owner to enter, with FLOPPY for its HARD and FILE 13 for its
FILE 15, every ROM inserted, station 0, and the customary Econet servers, FS 0.254 and
PS 0.235, which the guide does not give. MOS 3.20's `*STATUS` reads it as:

```
Baud     4      No Boot       Caps         Data     4     Delay    50
No Directory    Internal Tube FDrive   3   File     13    Floppy
Ignore   10     Lang     12   Mode     7   Tube           Loud
Print    1      Repeat   10   Scroll       TV       0,1
```

Its encodings were settled against that `*STATUS`:

- BAUD n is held as n - 1 in byte 15 bits 2-4;
- byte 16 bit 2 set is EXTUBE, so INTUBE is the bit clear;
- byte 11 bit 7 set is FLOPPY.

The servers are in the seed because ANFS has none of its own to fall back on: it takes
bytes 1 to 4 as they are when it starts, so with zeros there `*I AM` has no server to reach.
With ANFS fitted, `*STATUS` also lists them, `FS 0.254` and `PS 0.235`.

FILE 13 rather than the guide's FILE 15: bank 15 is Terminal, not a filing system, and
MOS 3.20 does not fall back from it; it starts on tape.

### The battery-backed unit

The clock and its CMOS RAM are one chip and one unit, `master-128-cmos` (hardware descriptor
"Master 128: MC146818", layout version 1), a `Mc146818BatteryUnit`:

- it serialises the 64-byte register image and an 8-byte little-endian offset from host
  time;
- a saved machine keeps it in `nvram/master-128-cmos.bin`
  (`docs/machine-directory.md`);
- `*CONFIGURE` therefore survives Ctrl-Break, a Save and a relaunch;
- `reset-battery` returns it to the seed.

R held at power-on is MOS 3.20's own CMOS reset, which Beebium leaves to the MOS: it prints
"CMOS RAM reset", zeroes bytes 1-49 and sets bytes 6 and 7 to &FF. MOS 3.20 prints the year
as 19yy whatever it is (2026 is "1926"); that is the MOS.

### Configuration

The 50 CMOS RAM bytes are the machine's non-volatile configuration store
(`NonvolatileStore`, addressed as OSBYTE &A1 does, clock register 14 + n),
and the `*CONFIGURE` words of MOS 3.20 and 3.50 are its vocabulary,
`acorn-mos-3`, one table in the server (`NvramVocabulary.hpp`) with each
option's bytes, bits and encoding, pinned by a test that decodes the seed to
the `*STATUS` text above. The bytes mean nothing to the emulation; the words
are the server's and the clients', read from `describe-preset-schema`.

- A preset's `nvram` key gives `configure` words, `bytes`, or both, laid over
  the seed (`docs/preset-schema.md`); `--configure "BOOT, FILE 13"`,
  `--nvram-byte 16=&12`, `--auto-boot` and `--screen-mode` do the same from
  the command line, over the preset.
- The configuration applies at every start of a transient machine, the first
  start of a saved one, and `capture-screenshot`; a saved machine's own
  `nvram/master-128-cmos.bin` wins afterwards, and `reset-battery` returns to
  seed plus preset plus command line (`docs/machine-directory.md`).
- `*CONFIGURE TV x,y` is two options, `tv_position` and `tv_interlace`; the
  text form sets both. A number whose every value has a name (`baud`, `data`,
  `print`, `tv_position`) lists them in the schema as `values`, for a client
  to show instead of the number.
- `NonvolatileService` reads and writes the store of a running machine by
  byte or by option (`docs/grpc-server.md`). The MOS reads BOOT, MODE and
  FILE only at Ctrl-Break, and DELAY and CAPS at any Break, so a change is
  reported as taking effect at the next Ctrl-Break.
- The design, and the Integra-B's and the Compact's stores, are in
  `docs/discussion/nonvolatile-configuration.md` (#332, #308).

### The Econet station

The station number is CMOS byte 0, which the filing system reads as it starts:

- `--station` writes that byte (`set_cmos_station`);
- a station set through `EconetService` is written there too;
- at every power-on and Break the socket takes its number from it (`adopt_station`);
- so the guest's configuration and Econet's status agree after a Break.

## The keyboard

`KeyboardMatrix::MASTER_128_LAYOUT`: 13 columns and no start-up links. The keypad's 19 keys
are in columns 10-12 at the internal numbers of research section 1.5. They are in the key
catalogue as `Keypad0`-`Keypad9`, `KeypadPlus`, `KeypadMinus`, `KeypadDivide`, `KeypadHash`,
`KeypadMultiply`, `KeypadComma`, `KeypadPeriod`, `KeypadReturn` and `KeypadDelete`, named
only, so typing a digit still presses the main keyboard's key.

`KeyboardService` lists and presses only the keys a machine's keyboard has, so the keypad is
the Master's alone. The Logical built-in mapping sends the host's numeric keypad to it, and
a machine without one passes over those entries (`docs/keyboard-mapping-files.md` 3.6).

The Master's boot options are in CMOS, so its keyboard has no links:

- `--links` and a preset's `startup` are refused with a sentence;
- the links RPCs return FAILED_PRECONDITION;
- the preset schema has no startup section (`HasStartupLinks`);
- `--auto-boot` and `--screen-mode` set the BOOT and MODE options in CMOS
  instead (see [Configuration](#configuration)).

## The disc controller

The 1770 is on the motherboard: `Acorn1770DiscController` with `LatchLayout::Master`, and two
drives. There is no 8271 and no socket, so `--fdc` does not apply. The latch at &FE24:

| Bit | Name | |
|---|---|---|
| 0 | DS0 | drive 0 select |
| 1 | DS1 | drive 1 select |
| 2 | RES | reset, active low: the 1770 resets as it falls |
| 3 | DS2 | a third drive select, with no drive (`WD1770::select_no_drive`) |
| 4 | SEL | side |
| 5 | DDEN | density, 1 = single |

`docs/disc-subsystem.md` sets this beside the Model B board's layout. The 1770's NMI is
sampled before each 1 MHz tick, as on the B+.

## The two Tubes

The external Tube (PL6) is `tube_socket` and the attachment point `tube`, unchanged for every
existing caller. The internal Tube (SK1/SK2) is `internal_tube_socket` and the attachment
point `internal-tube` ("Internal Coprocessor"). ACCCON ITU steers &FEE0-&FEFF and the host
Tube IRQ to one of them. `Machine` runs every Tube socket in host time
(`for_each_tube_socket`), so a coprocessor on the Tube the host cannot reach runs on,
unreached. `TubeService` and Tube inspection report the Tube the coprocessor is fitted to
(`fitted_tube_socket`).

A coprocessor extension attaches to one of `tube` and `internal-tube`
(`attaches_to_one_of`), named by its instance's `at`; without `at` it goes on the external
Tube, as on every other model (`docs/peripheral-extension-framework.md`,
`docs/preset-schema.md`). MOS 3.20 probes the Tube its CMOS names (the seed says INTUBE),
toggles ITU and probes the other, so a coprocessor on the external Tube is still found.
Beebium serves one coprocessor at a time: a coprocessor on each Tube is refused with a
sentence.

## The buses, the cartridge slots and the modem connector

**FRED and JIM.** While IFJ is clear, &FC00-&FDFF is the external 1 MHz bus
(`one_mhz_bus()`, the attachment point `1mhz-bus`), where the SCSI and Music 5000 extensions
attach unchanged. While IFJ is set, it is the cartridge bus at 2 MHz (`FredJimRegion`).
Nothing decodes FRED or JIM there yet, so a read is the stale bus, and the external bus is
not reached.

**The cartridge slots.** `cartridge-rear` (banks 0 and 1) and `cartridge-front` (banks 2 and
3) are attachment points. A cartridge is an extension placed at one with `at`, and it
provides the slot's sideways banks:

- it fits itself to the slot's `CartridgeSlot` port (`extension/CartridgeSlot.hpp`) as a
  `SidewaysBankProvider` (`devices/SidewaysBankProvider.hpp`);
- `ConfigurableBankedMemory::attach_provider` hands it the two banks;
- the CPU, the debugger and `SidewaysService` all ask the cartridge for them;
- ROMQA (ROMSEL bit 0) chooses between the two banks.

`SidewaysService` shows the banks with the cartridge's image names, read only. `ConfigureSlot`
on one is refused with a sentence saying how to fit a cartridge at launch.

The built-in `acorn-rom-cartridge` is the simplest cartridge: two 16K sockets, on the slot's
even and odd banks, as on Acorn's Master ROM Cartridge (`docs/master-128/README.md`). It
provides the slot's banks (its manifest's `provides_sideways`: two, each `rom` or `empty`)
and has no image parameters: the ROMs in its sockets are those banks' `sideways_bank`
entries, chosen in the Memory section like any bank's (`--sideways` on the command line).
The server reads them and gives them to the slot before the cartridge starts. Without a
cartridge at the slot the schema shows its banks with `provided_by_point` and only `empty`,
and an image for one is refused with a sentence naming the slot to fit one at. A socket
with nothing in it leaves its bank empty: the stale bus, and no image in `SidewaysService`. A
RAM cartridge, a 27513 taking its page from a write, or a cartridge with FRED/JIM I/O follows
the same shape with a writable provider or bus handlers beside. The slot carries more than the banks:
its CRTC RST pin lets a cartridge reset the 6845, which nothing in Beebium exposes yet
(`docs/master-128/README.md`, "The 6845's reset and the cartridge slots' CRTC RST line").

**The modem connector.** The attachment point `modem-connector` is declared, with nothing to
fit yet. nMODEM decodes &FE80-&FE9F at 1 MHz, and the connector carries A0-A3 only, so the
32 bytes are 16 registers mirrored once.

**LK18 and LK19.** `--motherboard-link lk18=east` and `lk19=east`
(`Master128Hardware::MotherboardLinks`) turn banks 4/5 and 6/7 from sideways RAM (West, as
shipped) into the halves of a 32K ROM in IC41 and IC37. The even bank is the low half, and
the banks are filled with `--sideways`.

## Presets

| Preset | What it is |
|---|---|
| `master-128` | MOS 3.20 and its ROM set, the Welcome Guide's CMOS (the model's default) |
| `master-128-mos-3-50` | MOS 3.50 and its ROM set: DFS 2.45, ViewSheet B1.01, Edit 1.50r, BASIC IV r32, ADFS 2.03, View B3.3, Terminal 1.20 for 3.50. The preset names only the MOS; its banks follow it |
| `master-128-65c102-copro` | MOS 3.20 with the 65C102 Co-processor on the internal Tube, a Master Turbo in all but name |
| `master-128-aes-copro` | MOS 3.20 with the Acorn ARM Evaluation System (an ARM1 with 4 MB) on the external Tube, where its own box was cabled |

Banks 9 to 15 are the MOS chip's, so they follow the MOS
(`Master128Hardware::MOS_ROM_SETS`, keyed by the MOS half's bare name). A bank
no preset or `--sideways` names holds the ROM of the MOS's set, or of the 3.20
set for a MOS that matches none (a path, or a MOS half of another origin).
`resolve-preset` marks such a bank `"source": "mos"`, and loading a preset
re-derives a marked bank from the MOS in force, so changing `mos_image_uri`
in a configurator changes the banks with it. Naming a bank with another set's
ROM (MOS 3.50 over the 3.20 Terminal, whose overflow code is 3.20's) is
refused with a sentence, since that machine never boots. See
[preset-schema.md](preset-schema.md#the-moss-banks-master-128).

`docs/deployment.md` tabulates the ROM files. `describe-preset-schema` gives the model's
attachment points, sideways topology, default ROMs and the MOS ROM sets.

## The debugger

Breakpoint and watchpoint conditions (`debug_variables`;
`docs/discussion/paging-qualified-breakpoints.md`) can name:

- `romsel` and `bank`;
- `andy` (ROMSEL bit 7);
- `acccon` and its bits `accd`, `acce`, `accx`, `accy`, `accitu`, `accifj`, `acctst` and
  `accirr`;
- in watchpoints, `shadow_access`: whether the access under test reached LYNNE, decided by
  X and E as above.

The memory regions are `main_ram`, `lynne`, `hazel`, `andy`, `mos_rom` and `bank_0` to
`bank_15`. `GetRealTimeClockState` serves the clock's registers. No inspection RPC reads
ROMSEL and ACCCON yet: both are readable at &FE30 and &FE34, and the condition names test
them.

## Testing

| Test | What it covers |
|---|---|
| `tests/test_master_128_hardware.cpp` | each paging rule: ROMSEL and ACCCON readback, ANDY, HAZEL, X, E at &BFFF, &C000, &DFFF and &E000 and across an opcode fetch, the X=1 E=0 corner, Y with E, D below &3000, TST, IRR; the stale bus; the 1 MHz map with IFJ; Break; the ADC; INTOFF/INTON and the CMOS station; the 1770's latch and registers; ITU steering; IFJ routing; the modem mirror; LK18/LK19; a cartridge provider |
| `tests/test_master_128_irq_timing.cpp` | a VIA's IRQ taken one cycle later than on the Model B, by the NOPs run before entry for two alignments |
| `tests/test_master_128_clock.cpp` | the clock through the System VIA: a CMOS byte written and read, CE gating, the DS-edge write, the clock driving port A only while a read's DS is high, RESET on Break, the seed's bytes, the unit |
| `tests/test_mc146818_battery_unit.cpp` (shared with the Integra-B) | the battery-backed unit: the 64-byte image and 8-byte offset layout, layout version 1, a negative offset, wrong sizes refused |
| `tests/test_mc146818_rtc.cpp` (shared with the Integra-B) | the chip: the six-bit address decode, register C cleared on read, register D's VRT, the RESET pin clearing PIE, AIE, UIE, SQWE and the flags and nothing else, the UIP window |
| `tests/test_master_128_boot.cpp` | MOS 3.20 from the real ROMs: Mode 7 BASIC on ADFS, every `*STATUS` line, `*TIME`, `*CONFIGURE MODE` across Ctrl-Break, R at power-on, the keypad typing |
| `tests/test_master_128_dp111_timing.cpp` | dp111's 65C12 timing suite (1 MHz build): 0 failures |
| `tests/test_keyboard_matrix_layout.cpp`, `tests/test_grpc_keyboard_master_128.cpp` | the 13-column layout, the keypad in the catalogue, `KeyboardService` on each keyboard |
| `tests/test_acorn_1770_controller.cpp` | the Master latch's bits |
| `tests/test_attachment_plan.cpp`, `tests/test_extension_registry.cpp` | placement with `at` and the Tube a context gives |
| `tests/test_condition_variables.cpp` | the debugger names and the PC-aware accesses |
| `clients/beebium-python-client/tests/test_master_128.py` | through the server: the presets booting; `*CONFIGURE` across a Save and relaunch; the links refused; the schema; ADFS and DFS on floppies; the fdc placeholder; `--station`; both Tubes and the cross-probe; two coprocessors and a Model B's internal Tube refused; cartridges and LK18 through `SidewaysService` |
| `cmake/InstallSmokeTest.cmake`, `scripts/smoke-installed-tree.sh` | the installed server boots the `master-128` preset |

## Decisions still unverified

Each is coded as the stated assumption, with a comment naming it, so a hardware measurement
can change it (research section 5):

- TST reads &FC00-&FFFF from the MOS ROM (item 10).
- D with screen addresses below &3000 shows ANDY and HAZEL (item 9).
- That the stale bus is the video system's fetch is measured for &FEC0 and the internal Tube socket (#322); which fetch, to the cycle, is not. A real Master's undriven 1 MHz reads sometimes read bit 6 as 1 where the bus held 0 (the bus trial disc); that is not modelled.
- The keypad's matrix positions are the manual's (item 8).
- The 65C12 timing passes dp111's 1 MHz suite; the 2 MHz build and a real Master's run of it
  are open (item 7). Whether the IRQ's one-cycle delay, which every machine shares, belongs
  to the VIAs or to the CPU is not known (see "Interrupt timing").

## Not yet built

- Two coprocessors at once, with two debugger targets.
- A fitting for the modem connector (the internal SCSI board is the natural first) and a
  FRED/JIM cartridge.
- Hot plugging of cartridges.
- An inspection read of the machine's paging variables, the condition names' values.
- The configurators' recording of `at` in both clients.
