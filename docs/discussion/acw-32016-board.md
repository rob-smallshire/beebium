# The Cambridge Workstation's 32016 board

Is the 4 MB processor board of the Acorn Cambridge Workstation (ACW 443) the
Cambridge Co-Processor's board with more RAM, or a different board? **It is a
different board**: same chips, Tube wiring and Pandora ROM, but a different
clock, decoder, refresh link, wait state and configuration port. The
recommendation is at the end.

## Evidence

The source is the *ACW 443 Service Manual*, Acorn 0420,001, Issue 1, January
1987. "p99" is a page of the PDF, not the printed number; its text is in
`../manuals_text/Acorn_ACW_Service_Manual/full_text.md`. "Sheet 1" and "sheet
2" are the circuit diagram 0118,100/C, "Large 32016 Second Processor", in
`acw/`. "BOM 45" is item 45 of the bill of materials A4/0118,100/BM (p190 to
p192).

"The co-processor" below means the board Beebium already emulates. What is
said of it comes from `../32016-coprocessor.md` and `Board.cpp`; its own
circuit diagram was not consulted for this note.

Confidence is **high** where the diagram and the text agree or the diagram is
plain, **medium** where one source is clear and nothing confirms it, and
**low** for an inference. Nothing here has been measured on a board.

Two boards are known from photographs:

- **The loose board**: [one picture](https://chrisacorns.computinghistory.org.uk/8bit_Upgrades/Acorn_Large320162ndprocA_HR.jpg)
  on Chris's Acorns, taken in 2006.
- **The museum machine**: the board inside the working Workstation at the Centre
  for Computing History, photographed in 2016 and shown on
  [cpu-ns32k.net](https://www.cpu-ns32k.net/Acorn.html) (figures 10 and 11). Its
  labels read "Tested 25/9/85" and serial number "PP 042".

They show the boards as they were then: links may have been moved or lost since
they were made.

Limits of the source: BOM sheet 3 (items 81 to 120) and the CPU end of the
layout are missing. The text pages survive only as OCR output, so a figure
that appears in the text alone could be misread.

## The differences at a glance

| | Co-processor | Workstation board | Confidence |
|---|---|---|---|
| CPU clock | 6 MHz, 12 MHz crystal | 10 MHz by design, 20 MHz crystal; the same board also ran at 8 MHz, 16 MHz crystal | High for both |
| CPU clocks per 2 MHz host cycle | 3 | 5 at 10 MHz, 4 at 8 MHz | High |
| Wait states | None | At 10 MHz, one on every bus cycle, by link MLW1A; at 8 MHz, none | High at 8 MHz, medium at 10 |
| RAM | 128 KB to 1 MB | 512 KB to 4 MB in 512 KB steps; 4 MB as sold | High |
| RAM address range | 000000-7FFFFF, repeating | 000000-3FFFFF, once | High |
| 400000-7FFFFF | RAM again | Nothing | High |
| 800000-EFFFFF | Devices again | Nothing | High |
| Device decoding | A23, A19, A18 | A23 to A20 all high, then A18, A17, A16 | High |
| ROM while booting | Where A19 is low | Every address | High |
| Configuration bits driven | 2 | 8 | High |
| ST3 in the Tube's decoding | Yes | No | High |
| Refresh interval | 64 clocks | 64 clocks most likely, by link S12 | High for the loose board, medium in general |
| FPU, MMU | FPU fitted, no MMU | The same | High |
| Pandora | V2.00 | The same part numbers | High |

## a. The memory map

### After booting

| Address | Device | Decoded by |
|---|---|---|
| 000000-3FFFFF | RAM | A23 and A22 both low |
| 400000-EFFFFF | Nothing | |
| F00000-FFFFFF, A18 to A16 = 000 | Pandora ROM | IC7 output Y0 |
| The same, 001 | Configuration links | IC7 output Y1 |
| The same, 010 to 110 | Nothing | IC7 outputs Y2 to Y6, marked "NC" |
| The same, 111 | Tube | IC7 output Y7 |

**The top megabyte.** IC7, a 74LS138, is enabled only when A20, A21, A22 and
A23 are all high: A20 and A21 through two gates of IC4 to its active-low
enables, A22 and A23 through IC19 and IC24 to its active-high one. Its select
inputs are A16, A17 and A18 (sheet 1, part 2). **A19 is not decoded**, so each
device appears twice:

| Device | Addresses | Address software uses (p93) |
|---|---|---|
| ROM | F00000-F0FFFF and F80000-F8FFFF | F00000 |
| Configuration links | F10000-F1FFFF and F90000-F9FFFF | F90000 |
| Tube | F70000-F7FFFF and FF0000-FFFFFF | FFFFF0-FFFFFE |

The 32 KB ROM image repeats within its 64 KB. The Tube takes A1 to A3, so its
sixteen bytes repeat throughout its area. Confidence: high. The addresses the
text gives software all fall where this decoding puts them.

One disagreement: the text gives the ROM's range as F00000-F3FFFF (p93), but
the diagram selects it only to F0FFFF, since Y1 to Y3 cover the rest. The
diagram is preferred; Pandora is only 32 KB, so nothing should depend on it.

**RAM.** IC6 (LS27) makes a signal that is high only when A22 and A23 are
both low. It gates both CAS and the data buffers IC12 and IC13 (sheet 1; p94
says the same). A20 and A21 choose the bank. So RAM does not repeat, and
above 4 MB a write is lost and a read finds nothing driving the bus. The text
says no hardware exists from 400000 to EFFFFF, and reserves 400000-7FFFFF for
RAM expansion and 800000-EFFFFF for I/O expansion (p93). Confidence: high.

### While booting

The boot latch (IC19 and IC4) is set by the Tube's PRST and cleared by the
first write, as on the co-processor. IC5 then selects the ROM if either
IC7's Y0 or the latch is active, with no address line involved, so **the ROM
answers at every address**, repeating every 32 KB (sheet 1; p93). On the
co-processor it answers only where A19 is low. Confidence: high. Pandora
runs one instruction at 0 and then writes, so it cannot tell the difference.

Whether a first write aimed at RAM is stored is unknown. The latch gates the
data buffers but not CAS, and the same write clears the latch. Pandora's first
write goes to F90000, so nothing is known to depend on it.

### Undriven reads

- **400000-EFFFFF and the unused device areas**: AD0 to AD15 float. The value
  is unknown, as on the co-processor.
- **An empty RAM bank below 4 MB**: the buffers are on, and the memory side of
  the data bus has 3.3 kilohm resistor packs (RP1 and RP2), each with a link to
  +5V or 0V. Such a read gives all ones or all zeros in each byte. Which way
  the links were set is not stated.

## b. The RAM

- **Chips**: 128 of 256K x 1, 150 ns (BOM 42, "4256"), IC51 to IC178 (sheet 2;
  Appendix G, p148). High.
- **Banks**: eight, each sixteen chips and 512 KB, chosen by A19, A20 and A21
  through IC14 (low byte) and IC27 (high byte). High. The heading of the
  table on p94 has the three address lines in reverse order; the diagram,
  Appendix G and the addresses on p164 agree on A19 as the lowest.
- **Parity**: none. Sixteen data lines and sixteen chips a bank. High.
- **Smaller chips**: links S14 to S16 move the bank choice to A17 to A19 for
  64K chips, which would give 128 KB banks and 1 MB in all. High that the links
  exist; there is no sign that any were sold.
- **Sizes**: production machines had 4 MB (p99). The sockets fill in 512 KB
  steps without gaps, and the memory test offers eight sizes from 0.5 to 4 MB
  (p106). A drawing shows 1 MB installed at manufacture (p101), so smaller
  boards were at least intended.
- **More than 4 MB**: no provision. All sixteen CAS outputs are used, all 128
  sockets are filled, A22 and A23 must be low, and sheet 1 has no expansion
  connector. High.

Pandora's size probe will be right without help: the first test above 4 MB is
not stored, so it reads back wrong. The manual shows the banner as
`PANDORA 32000 2.00           4096 KB` (p104).

### Refresh

The method is the co-processor's: a counter of CTTL clocks (IC33) asks for a
refresh, a chain of flip-flops (IC20 and IC34) holds the next cycle off through
the TCU's CWAIT and gives RAS alone, and an eight-bit counter (IC45) supplies
the row (sheet 1; p95). A memory cycle in progress finishes first: its TSO
holds the chain clear. High.

The interval is link S12, which picks one output of IC33. **It is most likely
64 clocks**, 6.4 us at 10 MHz:

| S12 on | First goes high after | Nominal division | Evidence |
|---|---|---|---|
| 2QB | 32 clocks | 64 | None |
| 2QC | 64 clocks | 128 | The diagram is drawn with this pair, the middle one, linked |
| 2QD | 128 clocks | 256 | None |

The text says a refresh comes "every 16 us approximatly" (p95) and gives "Link
'b' = 4mS (normal) at 8 Mhtz" (p99), 256 rows of 16 us. That is 128 clocks at
8 MHz, which is 2QC's nominal division, and "b" is naturally the middle of
three. So text and drawing name the same link. But the end of each refresh
resets both halves of IC33 (its RA and RB pins, from IC34), so 2QC goes high
64 clocks later and never completes its division by 128: the text's figure is
probably the divider's, not the circuit's. Medium: high for what each link
does, medium that the middle one was fitted. Keep it an option.

The drawing has been altered by hand in places: both EPROMs are changed from
2764 to 27128, and a label at the join near the TCU is struck out. S12's link
is in the same style as the drawing's other links and shows no sign of
alteration, though at 150 dots per inch a neat one would not show.

Both photographs show S12 with its positions marked A, B and C and one shunt
fitted. On the loose board it is at B, a reading made from the
enlarged picture and confirmed by eye by a person: high. On the museum machine C is open and B fits better than A:
medium. Both agree with the text and the drawing. Whether every board was
linked this way is not known.

The 4 clocks are the co-processor's measured figure, not a measurement of this
board; the chain looks the same length, but that is low confidence.

## c. The clock, wait states and bus

**The design clock is 10 MHz.** The diagram has "X1 20 MHz" (sheet 1, part
5); BOM 136 is a 20 MHz crystal; the CPU, FPU and TCU are all 10 MHz parts (BOM 45 to 47);
the TCU halves the crystal (p92); and the text says the design runs at 10 MHz
(p89). High. The loose board has a 20 MHz crystal.

**The same board was also run at 8 MHz.** The museum machine's crystal is marked
16.000 MHz, so it runs at 8 MHz. High. A 1987 article also gives 8 MHz for the
Workstation, and two link notes in this manual mention 8 MHz and a 16 MHz crystal
(p99). This is a setting of one design, the crystal and link MLW1A, not a
different board or a limit of it. In principle the museum machine's board would
run at 10 MHz with a 20 MHz crystal and MLW1A fitted, if its CPU, FPU and TCU are
10 MHz parts; heat sinks hide their markings. How many were sold at each speed is
not known: the only complete machine seen is set to 8 MHz, while the manual of
January 1987 describes 10 MHz.

Against a 2 MHz host that is exactly 5 CPU clocks a host cycle at 10 MHz and 4
at 8 MHz, with nothing to carry.

**One wait state on every bus cycle at 10 MHz, probably; none at 8 MHz.** The
link block MLW1 joins the TCU's WAIT1 input to one of two things (sheet 1, part
5):

| Link | WAIT1 goes to | Effect | Manual's note (p99) |
|---|---|---|---|
| MLW1A | 0V | One wait state in every bus cycle, whatever the device | "Link if Xtal is > 16Mhz" |
| MLW1B | The ROM select | One wait state in ROM cycles only | "No link required" |

The manual calls MLW1A a wait on "all RAM cycles", but a pin tied low cannot
tell RAM from ROM or the Tube. With a 20 MHz crystal its rule says the link is
fitted, and p89 says 10 MHz operation needs 150 ns memory, which was fitted,
"and a single wait state". High for what the link does; medium that every
10 MHz board had it.

A bus cycle is then 5 clocks and 500 ns at 10 MHz, or 4 clocks and 500 ns at
8 MHz, against 4 clocks and 667 ns on the
co-processor. The FPU's slave cycles do not start with ADS, so they should not
be lengthened (low). The boards follow the
manual's rule: the loose board, with its 20 MHz crystal, has a shunt on MLW1
(position unreadable, but the manual wants none at MLW1B), and the museum
machine, with its 16 MHz crystal, has none, so it runs without wait states.
The TCU's WAIT2, WAIT4 and WAIT8 are not driven by any
logic. No extra wait for the Tube is drawn.

One point is open: the refresh signal that drives CWAIT also drives the TCU's
PER (peripheral cycle) input. Whether that lengthens a cycle that a refresh
delays was not worked out.

**The clock pause is wired in.** When the host and the 32016 select the Tube
together, IC184, IC180 and IC181 hold the crystal input low (sheet 1, part 5;
p92). There is no link to turn it off, where the co-processor has LK13.
Beebium does not build it for that board. High.

**Bus parts**: NS32201 TCU (IC32), two 74LS373 latches for A0 to A15 (IC8,
IC9), an 81LS95 buffer for A16 to A23 (IC3), two 74LS245 data
buffers between the processor bus and the memory (IC12, IC13), and twelve
81LS95s driving row, column and refresh addresses, one set to each megabyte.
The ROM, Tube and links sit directly on the processor bus.

## d. The FPU and MMU

- **FPU**: an NS32081, 10 MHz part, fitted (BOM 46), clocked from the same TCU
  output as the CPU (sheet 1). High. Its revision is not given. The CPU is in a
  socket (p102); the text suggests swapping the FPU, so it probably is too.
- **MMU**: the board is designed for an NS32082. IC16 is drawn with full
  wiring, and links ML1 and ML2 bridge it when absent (p99). None is on the
  BOM sheets we have, and the manual's section on it reads "Not yet available"
  (p102). On the loose board IC16 is an empty socket; on the
  museum machine the position is empty, with a label over it. High.

## e. Interrupts, the Tube and reset

- **Interrupts**: only the Tube's. There is no interrupt control unit (p95).
  PIRQ goes to INT and PNMI to NMI, as on the co-processor. High.
- **A new delay**: both are latched on the rising edge of CTTL by IC183 before
  the CPU sees them (p95), up to one clock. Whether the co-processor does this
  was not checked.
- **IC182**, a small PROM that holds interrupts off around some instructions,
  is for early MMUs and is bypassed by links CNM and CIR when not fitted (p95,
  p99). Ignore it.
- **NMI** also has an input from the MMU, through a gate of IC181. It is
  idle without one.
- **Reset**: BREAK resets the host, the Tube's PRST follows, and that resets
  the TCU, which resets the CPU and FPU (p92). As on the co-processor. High.
- **The TUBE switch** on the keyboard connects to PL3 or PL3A and holds the
  Tube's host reset low, so the 32016 stays in reset. High.

### Interrupt acknowledge cycles select the Tube

On the co-processor the Tube is selected only when the status line ST3 is
high, so the interrupt acknowledge and end-of-interrupt cycles, whose
addresses fall in the Tube's area, select nothing and read an undriven byte.
**On this board ST3 plays no part**: all six inputs of IC7 are address lines,
and its Y7 output runs straight to the Tube's chip select (sheet 1, part 2).
High.

Beebium's core makes the acknowledge cycle at FFFF00, for INT and NMI alike, and
the end-of-interrupt cycle of RETI at FFFE00 (`ns32k/Cpu.cpp`). A1 to A3 are
zero in both, so each one reads **Tube register 1's status**. For the emulation:

1. `Board::decode` must not test ST3 for this board, and the cycle must return
   the register 1 status byte in place of the undriven one.
2. Reading a status register changes nothing in the Tube, so no data is lost
   and software cannot see it directly.
3. **RETI may take a different time.** Beebium's core charges 16 of its 48
   clocks to a cascaded-vector path taken because the undriven byte reads FF.
   That path needs a byte from F0 to FF. Register 1's status reaches that range
   only with its P bit set, which holds the 32016 in reset. So on this board
   the path should never be taken, and RETI should be 16 clocks shorter,
   before counting wait states. Low to medium: the co-processor's own path is
   inferred, and this rests on it.
4. These cycles can also trigger the clock pause, as any other Tube access can.

## The configuration links

Eight links, S1 to S8, are read through IC30 (an 81LS95) onto AD0 to AD7; the
co-processor drives only two bits. Each has a pull-up, so an open link reads 1
and a fitted link 0. **A fitted link means the part is absent** (p99).

| Link | Bit | Fitted (0) means | As built |
|---|---|---|---|
| S1 | AD0 | No FPU | Open: the FPU is on the BOM (item 46). Inferred, high |
| S2 | AD1 | No MMU | By the manual's rule, fitted; on both boards, apparently open |
| S3 to S8 | AD2 to AD7 | Reserved | Not stated; apparently open on both boards. Medium |

The manual does not state a factory setting, and the visible BOM sheets do not
list the links. By the manual's rule the byte is FD. But neither
photograph shows a shunt on the S1 to S8 header, which would read FF, claiming an
MMU that is not there. With two boards alike, FF is the likelier byte as built.
Medium. It should not matter to Pandora: V2.00 never reads the links
(`ns32016-coprocessor-design.md`). The pairing of link and bit follows
the order drawn. The high byte of a word is undriven.

## f. Other differences

- **Host side**: the board's connector carries the usual Tube signals, eight
  data lines, A0 to A2, select, clock, read/write, reset and interrupt. The
  I/O processor buffers them through its IC13 and IC14 and selects the Tube at
  &FEE0-&FEFF (p54). To the 32016 it is an ordinary Tube, and the manual says
  the board can be tested on a Model B (p102).
- **Firmware**: BOM 7 and 8 are Pandora high 0201,763 and low 0201,764, the
  same numbers as the V2.00 pair Beebium ships (0201-763-02 and 0201-764-02).
  The manual's sample banner is V2.00, with an older form beside it (p104).
  High that V2.00 is right, though the BOM omits the issue.
- **Board-level I/O**: none beyond the Tube and the links.

## The machine around the board

This section describes the machine for a future ACW 443 preset; the preset
planned for 0.30.0 is a Model B+ with the board, not an ACW 443.

What an ACW 443 preset has to reproduce. "Parts list" is A4/0133,400/P, the
I/O processor board's, issue 3 of 28 July 1986 (p188). "Tried" means run in
Beebium on 25 December 2026, which shows what the emulation does, not a real
machine.

### ROMs

The parts list names a chip for every ROM socket but gives no versions. Those
come from two owners' accounts in a
[Stardot thread](https://stardot.org.uk/forums/viewtopic.php?t=10028): a former
owner's set, believed original, and the `*HELP` of another, working machine,
which had other ROMs in slots 7 and 3. MAME's `acw443` has the same set.

| Socket | Slots | Parts list | Version | Confidence in the version |
|---|---|---|---|---|
| IC71 | OS | ACW OS, 0201,272 | OS 2.10, 16 KB | High; both machines |
| IC68 | 10/11 | BASIC, 0201,628 | BASIC II | Medium; the former owner's was the B+'s 32 KB OS and BASIC ROM |
| IC62 | 8/9 | ADFS, 0201,274 | **ADFS 1.30** | High; both machines |
| IC57 | 6/7 | Terminal emulator, 0201,795 | ACW Terminal 2.0 | High; one machine, and the manual set has a guide to it |
| IC44 | 4/5 | ACW DFS, 2201,204 | DFS 2.25, a Workstation build | High; both machines |
| IC35 | 2/3 | DNFS, 0201,666 | DNFS 1.20 (NFS 3.60) | High; the number is that ROM's. Its 8271 DFS is idle here |

The sockets are high confidence. The working machine listed its ROMs in slots
10, 9, 7, 5 and 3. The manual's text puts BASIC in IC71 with the OS (p39, p44),
as on a B+; the parts list and both machines say otherwise. One other
machine's description, on
[Chris's Acorns](https://chrisacorns.computinghistory.org.uk/Computers/ACW.html),
gives OS 2.00.

**ADFS is 1.30, not the 1.40 that the co-processor needs.** Tried, with a
16,439-byte file saved from and loaded to the 32016's memory on a hard disc:

| Board | ADFS 1.30 | ADFS 1.40 |
|---|---|---|
| Workstation, 10 MHz | No loss | No loss |
| Workstation, 8 MHz | No loss | No loss |
| Co-processor, 6 MHz | The save had not finished after 20 emulated seconds | No loss |

So the faster board probably never needed the slower ROM. 1.30 also reads
floppies, which 1.40 cannot, and the manual's procedures use ADFS floppies.

OS 2.10, DFS 2.25 and the Terminal ROM are
[archived by the former owner](http://www.firths.org/bbc/rom_dumps/); their
SHA-1s, below, are those in MAME. They and DNFS 1.20 are not in `roms/`.

- OS 2.10: `dcd01d8f5f6e0cd92ae626ca52a3db71abf5d282`
- DFS 2.25: `bdfe44c79e18142d747436627e71a362a04cf746`
- Terminal 2.0: `6618ed9158776b4b8aa030957bd19ba77e4a993c`

Beebium's B+ insists on a ROM in slot 15, so BASIC has to stay there and not in
slot 10.

### Winchester

- **Controller**: Adaptec ACB-4000 behind Acorn's host adapter at
  &FC40-&FC43 (p107, p110, p117), which is what `acorn-scsi` models. High.
- **Capacity**: 20 MB formatted, 33 sectors of 256 bytes a track (p110). High.
- **Geometry**: 4 heads. The specification says 612 cylinders (p110), the
  formatting instructions **615**, for an NEC 5126 (p131). 615 is what the
  formatter was to be given, so prefer it: 81,180 sectors, 20,782,080 bytes.
  Medium; either figure could be an OCR error.
- **Other parameters** (p131): step rate code 2, reduced write current from
  cylinder 128, landing zone 49. Write precompensation is not given. Medium.

The `.dsc` would be, in hex, `00000008 00000000 00000100 01 0267 04 0080 0080 31
02`, with the second `0080`, write precompensation, copied from our other discs.
The 20 MB blank template has 592 cylinders, so it is not this drive. The files
on the 30 MB Panos disc take about 2 MB and would fit.

### Floppy

One 5.25-inch, double-sided, 80-track drive on the WD1770 (p107, p129; the
final assembly's parts list has one, p182). High. It holds 640 KB under ADFS,
as drive 4, and 400 KB under DFS, as drives 0 and 2 (p129). The "700Kbyte" of
the overview (p8) matches neither format; use 640 KB.

### Starting up

- ADFS is in the highest slot of the filing systems, so it is the one selected.
  With the Tube on, the machine stops at Pandora's `*` prompt; `*PANOS` is a
  command to type (p10). High. Tried, with OS 2.10: "Pandora 32000 V2.00
  4096 KB", "Acorn ADFS", `*`. The manual describes no automatic start of Panos.
- With the Tube off, tried: "Cambridge Workstation", "Acorn ADFS", BASIC's `>`.
- **Shadow mode is on from the start** (p36). High. Tried: OS 2.10 gives HIMEM
  &8000 in mode 7.
- **Memory**: 64 KB, as a B+: 32 KB, 12 KB paged and 20 KB shadow (p39). High.
- **Keyboard**: a separate unit with a numeric keypad, and a Tube switch on its
  back (p9, p158). High.
- **Mouse**: a dealer-fitted option, so not in a preset. It has three buttons,
  and its adapter is a board on the 1 MHz bus (p154), not the AMX's user port
  wiring. The manual does not give its registers.

### Panos

The manual names no version. Panos 1.40 is dated 1986 and the Workstation went
on sale in 1985, so the first machines must have had an earlier one; by the
manual's date, January 1987, 1.40 is likely. Medium. The machine on Chris's
Acorns has 1.4. Tried: our Panos 1.40 hard disc starts, runs a compiled program
and completes its installation check with OS 2.10 and ADFS 1.30, at both 10 and
8 MHz.

Not tried: DNFS 1.20 with the rest, and floppies on this set.

## Still unknown

1. Whether every board had S12 at B, 64 clocks.
2. That MLW1A was fitted on the 10 MHz boards, and how many boards ran at each
   speed.
3. The refresh hold time, and the effect of the TCU's PER input.
4. The RP1 and RP2 pull-up links.
5. The revisions of the CPU and FPU.

Photographs of more boards would help with 1 and 2, and sharper ones with 5. Loop timings from a working
machine would settle 3.

## Recommendation

**A different board: a separate extension.** More RAM alone would not make the
existing board behave like this one. The clock is 10 or 8 MHz against 6, every bus
cycle probably has a wait state at 10 MHz, RAM stops at 4 MB where the co-processor's
repeats to 8 MB, the devices answer only in the top megabyte, eight
configuration bits are driven where the other board drives two, the Tube
answers interrupt acknowledge cycles, and the clock pause cannot be disabled.
A `ram=4096` setting would describe a machine Acorn never made. The two
should still share almost all their code: the `ns32k/` core, the Tube,
interrupt and debugger layers and the Pandora image carry over unchanged. What
differs is a short list of board facts (the decoder, clock ratio, wait
states, refresh interval, configuration byte and acknowledge cycles), best
expressed as a second board description over the same code, not a copy. The
new extension's `ram` setting should offer 512 KB to 4 MB in 512 KB steps, 4 MB
by default, with the refresh interval and wait state as options until a real
board settles them.
