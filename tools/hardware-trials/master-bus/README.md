# Master 128 bus and paging trials: the self-running disc

This directory builds `master-bus-trials.ssd`, a bootable DFS disc that
measures a real BBC Master 128's bus speeds, register read-back, SHEILA
decode, shadow window and IRQ entry time. These are research section 5
items 1, 2, 3, 4, 6, 11 and 7's extra IRQ entry cycle (#303), in
`docs/discussion/master-128-research.md`. It is the hardware side of issue
#325, which also carries the tester's instructions.

The disc asks one Y/N question, runs for about three minutes, writes its
results back to the same disc and ends on a single summary screen. It never
writes the CMOS. Everything it changes, it puts back:
- ROMSEL and ACCCON, with interrupts off;
- a few bytes of HAZEL, main RAM and LYNNE;
- one byte at &BFFE-&BFFF of the first writable sideways RAM bank among 4-7.

It sets `*FX114,1` (non-shadow modes), which lasts until the next Break. A
second processor must not be active, because the programs would run on it.

## The tests

| Program | Results | What it measures |
|---|---|---|
| `MASTER.bas` | `R.INFO` | The checks, the question, the MOS (sum of &E000-&FBFF), ACCCON and ROMSEL at the start, the summary |
| `T1.bas` | `R.SPD` | The time of 256 reads of each of 27 addresses, against RAM, by User VIA timer 1: which wait for the 1 MHz clock |
| `T2.bas` | `R.RBK`, `D.ROM`, `D.ACC`, `D.D0`-`D.D3` | ROMSEL's 256 values and ACCCON's 128 (TST clear), each written through one mirror and read through another; then &FE00-&FE0F, &FE18-&FE3F and &FE80-&FEDF read twice each with screen memory filled with &5A, then &A5, in Mode 7 and Mode 0 |
| `T3.bas` | `R.SHD` | With Y set, for each of X and E: which RAM answers at &3000 for LDA, JMP (&3000) and STA in main RAM and at both ends of HAZEL, and for an LDA whose opcode is at &BFFF or &BFFE in sideways RAM with its operand in HAZEL |
| `T4.bas` | `R.IRQ`, `D.IRQ` | User VIA timer 1 interrupts a sled of NOPs or BIT zp; through the MOS to IRQ1V, the handler waits 2-9 cycles and reads the timer's low byte. The pad at which the value steps gives the entry time to the 2 MHz cycle (#303) |

T1 leaves out the Serial ULA (&FE10), because a read of it is a write. T2's
fill makes a stale-bus read return the fill byte, while a decoded register
doesn't. In T3, main RAM's &3000 holds the address of one routine and LYNNE's
holds another, so an LDA, a JMP (&3000) or an STA shows which RAM answered.
The trials leave out TST and the clock's RESET pin.

In T4, every other interrupt source is off for the run (both VIAs' IER, put
back after it), and the handler drops the interrupt's stack frame rather
than return into the sled. The read waits for the 1 MHz clock, so its value
steps every second pad cycle. The two sleds end the interrupted instruction
on opposite parities, so a one-cycle change in the entry time moves every
step by one pad. The path runs through the MOS's IRQ code, which is the
same length in MOS 3.20 and 3.50, as Beebium's runs of both show. A
difference against Beebium could also come from the VIA's interrupt timing
rather than the CPU's.

The other files:
- `COMMON.bas`: the shared procedures, appended to every program.
- `BOOT.txt`: the text of `!BOOT`.
- `build_disc.py`, `decode_results.py` and `selftest_beebium.py`.
- `master-bus-trials.ssd`: the built disc.

The sources are 7-bit ASCII BBC BASIC with inline assembler. The machine
code uses only NMOS 6502 instructions. It and its buffers lie below &3000,
because ACCCON X gives &3000-&7FFF to LYNNE (`PROCroom` checks this).

## Building

You need `uv` on the PATH. The scripts use only the Python standard library,
and call `uvx oaknut-basic` and `uvx oaknut-disc` (12.10.0 or later).

```
python3 tools/hardware-trials/master-bus/build_disc.py OUTPUT_DIRPATH
```

The built copy kept here must be the build of the sources beside it. After
changing a source, rebuild it into this directory, run the self-test on it,
and commit both together.

## Running it on Beebium

```
cd clients/beebium-python-client
uv run python ../../tools/hardware-trials/master-bus/selftest_beebium.py \
    ../../tools/hardware-trials/master-bus/master-bus-trials.ssd OUTPUT_DISC_FILEPATH \
    [master-128-mos-3-50]
python3 ../../tools/hardware-trials/master-bus/decode_results.py OUTPUT_DISC_FILEPATH
```

The self-test types `*DISC` and `CHAIN"MASTER"`, answers N and prints the
summary. Beebium's own summary is the model's prediction. It matches the
first real Master's (`results/`) except at &FE80-&FE9F, where that Master's
undriven 1 MHz reads sometimes set bit 6:

```
1. Bus speeds (vs Beebium)
 1MHz: FRED JIM FE00 FE08 FE18 FE1C FE28
 FE42 FE62 FE80 FE90
 All 27 as Beebium has them
2. Read-back and decode
 ROMSEL bits read as written &8F
 ACCCON bits read as written &BF of &BF
 FE00-0F MMDD  FE18-3F DDSSDSDDSS
 FE80-DF SSSSSSSSSSSSSSSSSSSSSSSS
 (by 4: S stale, D decoded, M mixed)
3. Shadow window (M main, L LYNNE)
 X0 E0: MMM MMMM MM
 X0 E1: MMM MMMM MM
 X1 E0: LLL LLLL LL
 X1 E1: LLL LLLL LL
4. IRQ entry timing
 Signature &1C04AB: as Beebium
```

The signature is a hash of T4's reads. T4 holds Beebium's signature for
each MOS it knows (3.20 and 3.50, by the sum of &E000-&FBFF).

In the shadow rows, the groups are:
- main RAM (LDA, JMP, STA);
- HAZEL (LDA at &C000, LDA at &DFFC, JMP (&3000) at &DFFD, STA at &C002);
- the opcode at &BFFF, then the opcode at &BFFE.

B-Em and BeebEm, where E acts for code in HAZEL even with Y set, would give
`MMM LLLL MM` for X0 E1; Beebium, B2, beebjit and jsbeeb have Y suppress E
(`Y_SUPPRESSES_E`), as a real Master does. On Beebium, ACCCON reads &08 (Y set) at the BASIC
prompt, which the MOS leaves there.

## Running it on a Master 128

The tester's instructions are in issue #325. In short:
- No coprocessor may be active.
- Use a writable disc in drive 0, and press Shift+Break. With ADFS configured,
  type `*DISC` and then `CHAIN"MASTER"`.
- Answer the one question.
- Photograph the summary, and send back the disc image.

Shift+Break after an error carries on from the test that failed, because the
finished tests' results are kept on the disc.

## Decoding a returned disc

```
python3 tools/hardware-trials/master-bus/decode_results.py DISC_FILEPATH [OUTPUT_DIRPATH]
```

This prints a report against Beebium's model:
- each address's time and speed;
- ROMSEL's and ACCCON's bits, and the mirrors;
- every decode read, with its classification;
- the shadow rows set against both models;
- T4's reads beside Beebium's, and the number of 2 MHz cycles by which a
  real Master's IRQ entry differs, if one shift explains them all.

It also writes `decode.csv` and `readback.csv`. Returned discs belong in
`results/`, byte-exact, beside their reports, as `../tube-probe/results/`
has them.

## Results

`results/README.md` has every run and what it found. Thank you to Bobblen,
whose Master gave the first results, on 2026-11-30:
- bus speeds as Beebium has them, with the 1770's registers at 1 MHz;
- ROMSEL bits 4-6 read 0, and neither the Video ULA nor the CRTC's address
  register is readable;
- with Y set, E has no effect on code in HAZEL;
- the IRQ reaches the CPU one 2 MHz cycle later than in Beebium, and entry
  takes seven cycles, not eight.
