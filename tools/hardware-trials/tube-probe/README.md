# Master 128 Tube probe trials: the self-running disc

This directory builds `tube-probe-trials.ssd`, a bootable DFS disc that
measures what a real BBC Master 128 reads from its Tube addresses with nothing
fitted, and whether MOS 3.20's Tube probe can be fooled. It is the hardware
side of issue #322.

Beebium read an empty Tube as the stale data bus, the byte the video system
last fetched. With TUBE configured, that let MOS 3.20 find a Tube that isn't
there and hang at Break. The disc finds out what a real Master does. Its first
results (in `results/`) showed that an empty external Tube reads &FF, which
Beebium now models (e8754ac4), while the empty internal socket reads the stale
bus as Beebium has it.

The disc never changes the CMOS settings. Tests 1 and 2 need no typing: the
tester answers one Y/N question and waits about two minutes. Test 3, the Break
test, is optional. It is offered only if the Master is already configured
TUBE, because with NOTUBE the MOS doesn't probe. It asks for Break twice, and
the tester may have to switch off and on if the machine hangs. The disc ends
on a single summary screen and writes its results back to the same disc.

## Files

| File | What it is |
|---|---|
| `TUBE.bas` | The program the disc starts: checks, the questions, the Break test, the summary |
| `T1.bas` | Test 1: what an empty Tube (and undecoded &FEC0) reads, 256 probe-like pairs per run |
| `T2.bas` | Test 2: MOS 3.20's probe, byte for byte, at 40 points through the frame |
| `COMMON.bas` | Shared procedures (results files, reading the CMOS, the questions, errors), appended to every program when the disc is built |
| `BOOT.txt` | The text of `!BOOT`, which chains `TUBE` |
| `build_disc.py` | Builds the disc |
| `decode_results.py` | Turns a returned disc into a report and `reads.csv` |
| `selftest_beebium.py` | Runs the whole disc on a Beebium Master 128, as a tester would |
| `tube-probe-trials.ssd` | The disc, built from these sources, ready to send to a tester |

The sources are 7-bit ASCII BBC BASIC with inline assembler. The machine code
uses only NMOS 6502 instructions.

## Building

You need `uv` on the PATH. The scripts use only the Python standard library,
and call `uvx oaknut-basic` and `uvx oaknut-disc` (12.10.0 or later).

```
python3 tools/hardware-trials/tube-probe/build_disc.py OUTPUT_DIRPATH
```

This writes `OUTPUT_DIRPATH/tube-probe-trials.ssd`. A built copy is kept here,
`tube-probe-trials.ssd`, so a tester can be sent it without building. It must
be the build of the sources beside it: after changing a source, rebuild it
into this directory, run the self-test on it, and commit both together.

The builder also checks one detail of `TUBE`. After Break, Beebium's external
Tube probe reads the bytes at &0E02 and &0E03, which are the start of `TUBE`
itself, so the first line's number and length must both be even (see
`check_first_line`).

## Running it on a Master 128 (instructions for the tester)

1. **Take out any second processor.** Nothing may be plugged into the Tube
   connector under the machine, and nothing may be fitted to the internal
   coprocessor socket. The disc refuses to run if a coprocessor is active.
2. Write the image to an 80-track single-sided disc, or load it in a Gotek or
   similar. **Leave it writable**: the results are saved to it.
3. Put it in drive 0 and press **Shift+Break**.
   - If your Master is configured for ADFS, or nothing happens, type `*DISC`,
     press RETURN, then type `CHAIN"TUBE"` and press RETURN.
   - If your Master is configured with BOOT, press Break alone instead of
     Shift+Break.
4. Answer the question (is anything fitted to the Tube?) with **N**. Tests 1
   and 2 then run by themselves for about two minutes. The screen fills with
   random text and patterns while they run.
5. If your Master is configured TUBE, the disc offers test 3, the Break test.
   Answer **Y** to run it or **N** to skip it. If it is configured NOTUBE, the
   disc skips test 3 itself. The test asks for **Shift+Break** (Break alone
   with BOOT configured), twice in all, for parts A and B.
   - If the screen stays black for 5 seconds, the Master has hung. **That is a
     result, not a fault.** Switch it off and on again. The disc records the
     hang when it next starts. If it is still black, switch off and on once
     more.
   - If the trials don't come back by themselves after the Break, type
     `*DISC` and `CHAIN"TUBE"`, as in step 3.
   - Test 3 needs TUBE to survive that power cycle. With a flat CMOS
     battery it may not: the disc then records part B as `not run, TUBE
     lost`. To run it anyway, check `*STATUS` after switching on, type
     `*CONFIGURE TUBE` if it has gone, then restart the disc.
6. The summary screen appears. **Photograph it, or send back the disc image.**
   Either one gives the answer; the image also holds every raw read.

If the trials stop part-way (Escape, an error, or a power cut), start the disc
again. It carries on from the first unfinished test. Nothing on the disc writes
the CMOS: it only reads bytes 5, 15 and 16 to record them and to see whether
TUBE is configured.

## What the disc writes

| File | Contents |
|---|---|
| `R.INFO` | MOS type, whether the probe at &E375 is MOS 3.20's, the Tube flag (OSBYTE &EA), CMOS bytes 5, 15 and 16 (read only) |
| `R.VAL` | Test 1's summary lines |
| `D.V0` ... `D.V7` | Test 1's raw reads, 512 bytes each: the 256 first reads, then the 256 second reads. The runs are Mode 7 then Mode 0; within each, internal then external Tube; within each, &FEE0 then &FEC0 |
| `R.PRB` | Test 2: one digit (0-8 passes) per step for each screen and Tube, plus the summary lines |
| `S.BRK` | The Break test's state while it runs: the part and part A's result. Deleted when the test finishes |
| `R.BRK` | The Break test's results and the OSBYTE &FD break type seen afterwards, or why it was skipped |

The text files have one `key=value` line each, with CR line endings. Lines
with the key `show` are what the summary screen prints.

## How the Break test tells a hang from a clean Break

Before asking for Shift+Break, the program does two things:
- it fills &0C00-&0D9E with runs of six characters (48 bytes) of &00, then
  six of &01, in phase A or phase B;
- it writes a marker at &70-&73.

A Break the machine survives keeps the marker. A hang needs a power cycle,
which loses it.

The fill was designed against Beebium as it was when the disc was built. Then
Beebium reset the 6845 at Break, so the first probe's two reads returned the
bytes at &0D12 and &0D42 (raster 2 or 3 of those characters, with the 6845
restarting from address 0). Phase A put &00 then &01 there, which passed the
probe, and the machine hung; phase B was the other half of the cycle.

On a real Master with TUBE configured, neither phase hung (fesh0r's run in
`results/`). The Master's circuit diagram shows why: the 6845's reset is on
the power-on reset alone, so Break leaves the frame running and the probe
doesn't sample that workspace. Beebium no longer resets the 6845 at Break on
any model, and now gives **A no hang, B no hang**, as the real Master did.

## Decoding a returned disc

```
python3 tools/hardware-trials/tube-probe/decode_results.py tube-probe-trials.ssd [OUTPUT_DIRPATH]
```

This prints each test's results and what they say about Beebium's model, and
writes `reads.csv` with every raw read from test 1.

The key readings:
- **An &FEE0 row that is one constant (say &FF) and never passes the probe:**
  that side's Tube select doesn't follow the video, and Beebium should return
  the constant for an empty socket.
- **Varied reads that pass the probe about a quarter of the time, as on the
  internal socket:** the probe can be fooled while a program runs; test 3 says
  whether it is at Break.

## Returned results (`results/`)

Keep the discs that come back from real machines in `results/`, one directory
per run, named by date and machine (for example `2026-12-01-master-issue-3/`),
as the analogue port trials do. Each directory holds the returned image
exactly as it came back, plus the decoder's report and `reads.csv`. These are
measurements: never rebuild or overwrite them.

## Checking the disc on Beebium

```
cd clients/beebium-python-client
uv run python ../../tools/hardware-trials/tube-probe/selftest_beebium.py \
    /path/to/tube-probe-trials.ssd /path/to/selftest-copy.ssd
python3 ../../tools/hardware-trials/tube-probe/decode_results.py /path/to/selftest-copy.ssd
```

The script drives the disc through Beebium's `master-128` preset:
- it types `*DISC` and `CHAIN"TUBE"`, because the preset's CMOS says ADFS;
- it answers N to "is anything fitted?" and Y to "run test 3?" (the preset's
  CMOS says TUBE);
- it presses Shift+Break when asked;
- when the machine hangs in the Tube host, it does what the screen tells a
  tester to do, a power-on reset;
- after each Break it types `*DISC` and `CHAIN"TUBE"` again, since ADFS
  doesn't boot the DFS disc.

It follows the program through zero page &8F (1 is a question, with &8E
saying which; 2 is waiting for Break; 4 is finished; 5 is stopped). These are
real measurements of Beebium's model, not made-up data. A run on Beebium with the empty external Tube reading &FF and the 6845 running
through Break gave:

```
Master 128 Tube probe trials: results
 MOS type 3, probe at &E375 as MOS 3.20
 CMOS 5=&CD 15=&2D 16=&82
1. Empty Tube reads (ok = probe passes)
 M7 int FEE0 ok=33 n=84 20:214 29:11
 M7 int FEC0 ok=59 n=89 4C:15 3E:13
 M7 ext FEE0 ok=0 n=1 FF:512
 M7 ext FEC0 ok=62 n=90 24:18 39:12
 M0 int FEE0 ok=54 n=228 DF:7 27:6
 M0 int FEC0 ok=73 n=221 4A:7 56:6
 M0 ext FEE0 ok=0 n=1 FF:512
 M0 ext FEC0 ok=71 n=215 E3:8 8F:7
2. MOS probe through the frame, of 320
 Mode 7: internal 82 external 0
 Mode 0: internal 78 external 0
3. Break, workspace set to pass probe
 A: no hang    B: no hang
Photograph this screen, or send back
the disc image. Thank you.
```

All three tests now match the real Masters.

With NOTUBE configured (`*CONFIGURE NOTUBE` before starting), test 3 reads
`skipped: NOTUBE configured`, and a tester who answers N reads
`skipped: not wanted`. If TUBE is lost in the power cycle after part A, part B
reads `not run, TUBE lost`.

The screens are random, so the counts in tests 1 and 2 differ from run to run;
the Break test's result doesn't.
