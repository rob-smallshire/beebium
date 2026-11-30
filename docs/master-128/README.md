# BBC Master 128 reference material

Reference material for the Master 128 variant (#189). The research and
decisions are in `docs/discussion/master-128-research.md`, the first round's
plan in `docs/plans/master-128-round-1.md`. The main PCB circuit diagram and
the MC146818 datasheet are in the gitignored `docs/manuals/` and
`docs/datasheets/` directories (the datasheet's transcript,
`docs/datasheets/MC146818.md`, is committed).

## Acorn Master ROM Cartridge schematic

`Acorn Master ROM Cartridge Schematic.tiff` is the schematic of Acorn's own
ROM cartridge for the Master's cartridge slots, with a PNG rendering beside it
for viewing. What it shows:

- Two 27128 sockets (IC1, IC2) and a 74HCT139 dual decoder (IC3) on the
  44-way edge connector PL1. Only A0-A13 and D0-D7 reach the sockets; the
  cartridge has no A14 or A15 of its own.
- Bank selection: one half of the decoder takes CS (the slot's chip select,
  edge pin A4) and ROMQA (ROMSEL bit 0, pin A16). With CS high, ROMQA 0
  enables IC2 and ROMQA 1 enables IC1, so IC2 is the slot's even bank (ROM 0
  or 2) and IC1 the odd one (ROM 1 or 3). A cartridge with one chip fitted
  answers on one bank only; a 16K cartridge that answers on both needs the
  chip select arranged otherwise.
- Read and write: the other half of the decoder is enabled by the slot's nOE
  (pin A2, pulled up by R1) and steered by R/W (pin A11). A read drives both
  chips' nOE; a write drives both chips' pin 27, the 27128's PGM pin. That is
  the "write-enable plumbed through" that lets a 27513 paged EPROM in the
  same socket take its page number from a write (stardot thread 13799), and
  it is why a RAM-test write from a ROM or the MOS would change a 27513
  cartridge's page.
- Power: +5V on A1/B1, 0V on A22/B22 (A20 unconnected), one decoupling
  capacitor.

The 27513's own datasheet is `docs/datasheets/Intel_27513.pdf`, with a
transcript beside it (`Intel_27513.md`): a 64K EPROM as four 16K pages, the
page chosen by a write cycle whose data bits select it, and a page latch that
clears to page 0 at power-up.

For Beebium: the built-in `acorn-rom-cartridge` extension provides these two
sockets, the lower answering on the slot's even bank and the upper on the odd
one, and the ROMs in them are those banks' `sideways_bank` entries; a paged 27513 cartridge would be a later provider that turns
a write into a page change (research document, section 1.6).

## The 6845's reset and the cartridge slots' CRTC RST line

From the Master 128 main PCB circuit diagram (Acorn drawing 0143,000/C, as
redrawn by Richard Webb in April 2024; in the gitignored `docs/manuals/`),
traced for #322:

- **The 6845 has its own reset net.** Its RST input (IC22, pin 2) is on the
  net CRTC RST, which sheet 2 takes from sheet 1. It isn't on the CPU's RST.
- **CRTC RST comes from PRST, the power-on reset,** through R67 (3K3), on
  sheet 1 beside the cartridge connector.
- **PRST is power-on only.** R52 (27K) and C21 (47uF) charge from +5V into
  IC19 (74LS14) and IC39 (74LS02) to give PRST. The CPU's RST (IC14, pin 40)
  is IC39 NORing that same power-on signal with the Break key's own RC network
  (R53, C22). So Break asserts RST and never PRST, and the 6845 is reset at
  power-on but not by Break.
- **The CRTC address multiplexer is on PRST too.** IC31 (CF30048) takes its
  NRST (pin 33) directly from PRST.
- **CRTC RST is brought out to the cartridge connector.** On SK3 the pin is
  labelled CRTC RST, between the 16 MHz clock and AN OUT. The same drawing
  shows nINFC, nINFD, AA14, AN OUT, A GND and SPEECH on the connector. SK4
  wasn't checked.
- **Because R67 is in series, a cartridge can drive the line.** It can pull
  CRTC RST low against PRST, which is high once power-on is over, and so
  reset the 6845 itself. A 6845's RESET is a level input: the counters are
  cleared while it is held low and start again when it is released (the 6845
  data sheets; not checked against a copy in this repo). That would let a
  cartridge restart or hold the display, presumably for video or genlock
  hardware. No cartridge that uses the line is known here.

For Beebium:
- **Break:** no hardware policy resets the 6845 at Break; only power-on does
  (#322, matching B2, B-Em, BeebEm, jsbeeb, beebjit and MAME). On the Master
  this is what the drawing shows; on the Model B and B+ it is the emulators'
  consensus, not yet measured. Nor does Break reset the Video ULA (IC42
  VIDPROC) or the SAA5050 (IC32): the drawing shows neither has a reset pin
  (`docs/reset-and-break.md`).
- **Cartridges:** `CartridgeSlot` (`extension/CartridgeSlot.hpp`) doesn't
  expose CRTC RST, or any connector signal other than the two banks. A
  cartridge that drives it would need two things: a slot method to assert and
  release the line, which the Master ORs with power-on; and a level-held reset
  in `Crtc6845`, whose `reset()` is a single event today.
