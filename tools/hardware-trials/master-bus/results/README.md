# Master bus trial results

The discs that came back from real Masters, each as it was returned, with the
decoder's `report.txt`, `decode.csv` and `readback.csv`. These are
measurements: never rebuild or overwrite them. A new run gets a new directory.

| Directory | Tester | MOS | Cartridge or 1 MHz bus | Summary against Beebium |
|---|---|---|---|---|
| `2026-11-30-master-bobblen` | Bobblen | 3.20 (sum &CCA24) | nothing fitted | tests 2, 3 and 4 differ |

## 2026-11-30, Bobblen's Master

The disc ran through all four tests. The summary screen, photographed by the
tester, matches the results on the disc; `screen.txt` transcribes it.

### 1. Bus speeds: as Beebium

All 27 rows are as Beebium has them. FRED and JIM (without IFJ), the CRTC,
the ACIA, the ADC, the 1770's registers (&FE28), both VIAs and the modem port
(&FE80, &FE90) are 1 MHz, at 1.88 extra 2 MHz cycles a read. So the 1770's
registers are 1 MHz, as the Reference Manual says. Everything else is 2 MHz:
the Video ULA, the 1770's latch (&FE24), &FE2C, ROMSEL, ACCCON, the ADLC,
&FEC0 and both Tubes.

### 2. Read-back and decode: four differences

- **ROMSEL bits 4-6 read 0**, whatever was written, through every mirror.
  Bits 0-3 and bit 7 read back as written. Beebium reads back all eight.
- **ACCCON** reads back all seven tested bits (TST excluded), as in Beebium.
- **The Video ULA (&FE20-&FE23) is not readable**: a read is the stale data
  bus. Beebium returns &FE there, as a Model B does.
- **The CRTC's address register (&FE00, &FE02, &FE04, &FE06) is not
  readable** either: the stale data bus. Beebium returns &00. The odd
  addresses read &00 in both.
- Everything else classifies as Beebium does: &FE24-&FE27 (the 1770 latch),
  &FE2C-&FE2F, &FE38-&FE3F (Econet INTOFF and INTON), &FEA0-&FEDF (the ADLC
  and &FEC0) are stale; the ADC is decoded at &FE18-&FE1F, eight bytes.
- **The modem port (&FE80-&FE9F) answers nothing**: the stale data bus, so no
  device is fitted there.

The summary marks a group of four M ("mixed") when its reads are neither all
stale nor all decoded. FE00-03 and FE04-07 are mixed because the CRTC's even
addresses are stale and its odd ones decoded. FE80-9F are mixed for another
reason, which is not decoding: some reads of undriven 1 MHz addresses
(there, and at &FE02 and &FE06) return the fill byte &A5 with bit 6 set
(&E5), depending on where the read falls against the 1 MHz clock. With
&5A, whose bit 6 is already set, every read is stale. Undriven 2 MHz
addresses never do this. It looks like bit 6 of the floating bus drifting
high during the longer 1 MHz cycle. Beebium does not model it.

The ACIA's status reads &13 and then &12 (receive register full and a framing
error, from the unconnected serial input), where Beebium reads &02. That
depends on what is plugged into the RS423 port, not on the Master.

### 3. Shadow window: Y suppresses E

```
X0 E0: MMM MMMM MM
X0 E1: MMM MMMM MM
X1 E0: LLL LLLL LL
X1 E1: LLL LLLL LL
```

With Y set, E has no effect on code in HAZEL, nor on an instruction
straddling &BFFF/&C000: every access goes to main RAM. B2, beebjit and jsbeeb
model this; Beebium, B-Em, BeebEm and MAME let E act (Beebium's X0 E1 row is
`MMM LLLL MM`). Beebium's `Y_SUPPRESSES_E` should be true.

### 4. IRQ entry: the interrupt is taken one cycle later, not entered more slowly

Signature &1C04AB, against Beebium's &197773. Every run took its interrupt
and every run repeated exactly, so the difference is real and deterministic.

Against Beebium's reads, the Master's are shifted by 2 cycles of padding in
every NOP sled, by 3 in the BIT sled with n = 20, and by 0 in the BIT sleds
with n = 21 and 22. No single shift explains that, so an eighth cycle of
entry (#303's claim) is ruled out: it would shift every row by one.

All 48 reads fit one model instead: **the interrupt reaches the CPU one
2 MHz cycle later than it does in Beebium**, and entry itself takes the same
seven cycles. Beebium's runs with n = 20 see the interrupt on the last cycle
on which it can still be taken at the end of the current instruction. One
cycle later, it misses that instruction and waits for the next: 2 cycles more
in a NOP sled and 3 in a BIT sled. The BIT sleds with n = 21 and 22 have one
and two cycles to spare, so one cycle later changes nothing. A delay of two
cycles would also move the n = 21 BIT row, which it does not.

The measurement cannot say whether the VIA raises IRQ later, or the 65SC12
samples it later, than Beebium has them. A Model B run of the same test would
tell those apart, as would re-running this disc on a Beebium with the change.
