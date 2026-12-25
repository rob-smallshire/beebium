# The Cambridge Workstation's circuit diagrams

The circuit diagrams, component layout and bill of materials of the "Large
32016 Second Processor", the 4 MB processor board of the Acorn Cambridge
Workstation (ACW 443). They come from the *ACW 443 Service Manual*, Acorn part
0420,001, Issue 1, January 1987, and are copyright Acorn Computers Limited.
`../acw-32016-board.md` is the analysis made from them.

## The sheets

| File | Drawing | Shows | PDF pages |
|---|---|---|---|
| `0118100-c-sheet-1.png` | 0118,100/C, sheet 1 of 2, A0 | The whole board but the memory array: Tube (IC1), FPU (IC2), MMU (IC16), CPU (IC31), TCU (IC32), configuration links (IC30), decoding (IC7, IC4, IC6, IC19), boot latch, clock, refresh, EPROMs (IC10, IC11), address drivers | 160 and 161 |
| `0118100-c-sheet-1-part-1.png` to `-part-6.png` | The same | Sheet 1 in six overlapping parts, for reading; 1 to 3 are the top row from the left, 4 to 6 the bottom row | |
| `0118100-c-sheet-2.png` | 0118,100/C, sheet 2 of 2, A0 | The memory array: 128 DRAMs, IC51 to IC178, in eight banks of sixteen, CAS 0 to CAS 7, low and high bytes | 162 and 163 |
| `0118100-c-layout.png` | No title block; silk screen "LARGE 32016 2ND PROCESSOR" | Component layout of the memory end of the board, each DRAM marked by hand with its bank and data bit, and a listing of the bank addresses | 164 |
| `io-processor-b-plus.png` | No drawing number; captioned "PCB circuit diagram" | The I/O processor board, which is the BBC Model B+ board: 6512A, video ULA, 6845, SAA5050, the PAL (IC36), shadow RAM, both disc controllers, Econet, sound, cassette and the Tube buffers, with a table of the ICs and their supply pins | 166 and 167 |

**The I/O processor sheet is in effect the Model B+ circuit diagram.** The
manual says the board is the one used in the B+ with a few parts left out, the
UHF modulator chief among them (PDF page 35), and the drawing still shows the
modulator, and the 8271 disc controller beside the 1770. It is therefore a
reference for the B+ as much as for the Workstation. It is not part of the
32016 board.

`originals/` holds each page's image exactly as it is in the PDF, and three
sheets of the bill of materials, A4/0118,100/BM (PDF pages 190 to 192).

## How they were made

The manual's scans are bilevel at 150 dots per inch, and each A0 sheet was
scanned as two halves. For each sheet:

1. The images were extracted without loss.
2. The halves were joined by moving the right one only, with no scaling or
   rotation: on sheet 1 it is 1201 pixels right and 18 down, on sheet 2 it is
   1239 right and level, and on the I/O processor sheet it is
   1184 right and 49 up. The offsets were found by matching the lines that
   cross the join and the pitch of the lettering and the memory columns.
3. Black specks of three pixels or fewer were removed. White holes were left.
4. The result was doubled in size (tripled for the six parts), smoothed, and
   made bilevel again. The enlargement adds no detail; it is for reading.

**A strip is missing at each join**, up to 14 pixels wide on sheet 1, about 8 on
sheet 2 and about 17 on the I/O processor sheet, hidden by the binding or the
edge of the scan. It is left white: nothing has been drawn in. On sheet 1 it takes the "N" of "THIRD ANGLE
PROJECTION" and the last digits of IC3's output labels (AA16 to AA23, which the
input labels give). The slanting black line there is the edge of the paper.
The slight tilt and stretch of the scans have not been corrected.

## What the manual does not include

- **Sheet 3 of 4 of the bill of materials** (items 81 to 120). Sheets 1, 2 and
  4 are there. The 74F-series parts on the diagram are not on those three, nor
  are any IC sockets, so they are probably on the missing sheet.
- **The rest of the component layout.** Page 164 has the memory array and the
  edge of the logic beside it; the CPU end of the board is absent.
- The right-hand margin of both circuit sheets, with part of the title block.

Both sheets of the circuit diagram are present and otherwise complete.
